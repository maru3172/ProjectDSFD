// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerState.h"
#include "MannequinAICharacter.h"
#include "Misc/AutomationTest.h"
#include "MultiplayTestGameMode.h"
#include "MultiplayTestPlayerController.h"
#include "NavigationSystem.h"
#include "PlayerCharacter.h"
#include "PlayerInteractionComponent.h"
#include "ProjectMultiplayerRescue.h"
#include "ProjectLoadingScreenSubsystem.h"
#include "ProjectProject01LevelTransitionTrigger.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectProject01VoiceChatSubsystem.h"
#include "UObject/UnrealType.h"

// 12-24 (user: "1층에서 지하 지하에서 1층맵으로 전환은? ... 결국 그게 중요할거 같은데"): the 1F <-> rescue basement link had no
// automated check (the rescue test turns BasementLinkAuto off on purpose). This test starts a real three-client match in the
// basement (MultiplayerRescueTest), puts both living survivors on the map's own BasementLinkAuto trigger, and checks that the
// whole server travels to 1F (MultiplayTest2) and lands the survivors on the PlayerStarts tagged F1_FromB1. Then it uses the 1F
// map's own stairs trigger back to the basement and checks the arrival on PlayerStarts tagged B1_From1F. The mannequin player
// must travel too. Nothing in the maps or game code is changed; only the survivors are moved onto the trigger volumes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectBasementTravelPIETest, "ProjectProject01.Editor.BasementRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace BasementTravel
{
	const TCHAR* BasementMap = TEXT("MultiplayerRescueTest");
	const TCHAR* FirstFloorMap = TEXT("MultiplayTest2");

	UWorld* ServerWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
			if (UWorld* World = Context.World(); World && World->WorldType == EWorldType::PIE && World->GetNetMode() != NM_Client) return World;
		return nullptr;
	}

	/** DestinationArrivalId is protected; read it through reflection like DestinationLevel. */
	FName ArrivalOf(const AProjectProject01LevelTransitionTrigger& Trigger)
	{
		const auto* Property = FindFProperty<FNameProperty>(Trigger.GetClass(), TEXT("DestinationArrivalId"));
		return Property ? Property->GetPropertyValue_InContainer(&Trigger) : NAME_None;
	}

	FString DestinationOf(const AProjectProject01LevelTransitionTrigger& Trigger)
	{
		const auto* Property = FindFProperty<FSoftObjectProperty>(Trigger.GetClass(), TEXT("DestinationLevel"));
		return Property ? Property->GetPropertyValue_InContainer(&Trigger).ToSoftObjectPath().ToString() : FString();
	}

	/** Living survivors on the server and the mannequin player's controller. */
	void Players(UWorld* World, TArray<APlayerCharacter*>& OutSurvivors, AMultiplayTestPlayerController*& OutMannequin)
	{
		OutSurvivors.Reset(); OutMannequin = nullptr;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			if (auto* PC = Cast<AMultiplayTestPlayerController>(It->Get()))
			{
				if (auto* Pawn = Cast<APlayerCharacter>(PC->GetPawn()); Pawn && !Pawn->IsGameOver()) OutSurvivors.Add(Pawn);
				if (PC->GetViewedMannequin()) OutMannequin = PC;
			}
	}

	/** Every client world shows the given map, its match is in progress and no loading screen is up. */
	int32 ReadyClients(const TCHAR* Map)
	{
		int32 Ready = 0;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() != NM_Client || !World->GetPackage()->GetName().Contains(Map)) continue;
			auto* PC = Cast<AMultiplayTestPlayerController>(World->GetFirstPlayerController());
			if (!PC || PC->GetMatchPhase() != EMultiplayTestMatchPhase::InProgress) continue;
			if (auto* Loading = World->GetGameInstance()->GetSubsystem<UProjectLoadingScreenSubsystem>(); Loading && Loading->IsLoading()) continue;
			if (!PC->GetPawn() && !PC->GetViewedMannequin()) continue;
			++Ready;
		}
		return Ready;
	}

	/** Distance (cm) from the survivor to the closest PlayerStart carrying the arrival tag; -1 if the map has none. */
	double ArrivalDistance(UWorld* World, const APlayerCharacter& Survivor, const FName Tag)
	{
		double Best = -1.0;
		for (TActorIterator<APlayerStart> It(World); It; ++It)
			if (It->PlayerStartTag == Tag)
			{
				const double Distance = FVector::Dist2D(It->GetActorLocation(), Survivor.GetActorLocation());
				Best = Best < 0.0 ? Distance : FMath::Min(Best, Distance);
			}
		return Best;
	}
}

bool FProjectBasementTravelPIETest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) { AddError(TEXT("Stop the current PIE session first")); return false; }
	auto* Voice = GetMutableDefault<UProjectProject01VoiceChatSubsystem>();
	const auto* VoiceProperty = FindFProperty<FBoolProperty>(Voice->GetClass(), TEXT("bEnableSurvivorProximityVoice"));
	if (!VoiceProperty) return false;
	const bool bOldVoice = VoiceProperty->GetPropertyValue_InContainer(Voice);
	VoiceProperty->SetPropertyValue_InContainer(Voice, false);
	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.EditorPlaySettings->SetPlayNetMode(PIE_Client);
	Request.EditorPlaySettings->SetPlayNumberOfClients(3);
	Request.EditorPlaySettings->SetServerPort(18381);
	Request.GlobalMapOverride = TEXT("/Game/MyProject/Level/MultiplayerRescueTest");
	Request.GameModeOverride = nullptr;
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();
	struct FState { int32 Step = 0; double At = 0.; double LegStartedAt = 0.; };
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 180.;
	const auto End = [Voice, VoiceProperty, bOldVoice]()
	{
		GEditor->RequestEndPlayMap();
		VoiceProperty->SetPropertyValue_InContainer(Voice, bOldVoice);
	};
	// One leg: find the map's own trigger to the other floor, check where it leads, and stand both living survivors on it.
	const auto Depart = [this](UWorld* World, const TCHAR* ToMap, const FName ExpectedArrival, const TCHAR* Leg) -> bool
	{
		AProjectProject01LevelTransitionTrigger* Trigger = nullptr;
		int32 Matching = 0;
		for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(World); It; ++It)
			if (BasementTravel::DestinationOf(**It).Contains(ToMap)) { Trigger = *It; ++Matching; }
		if (!Trigger) { AddError(FString::Printf(TEXT("%s: no trigger in %s leads to %s"), Leg, *World->GetPackage()->GetName(), ToMap)); return false; }
		TestEqual(FString::Printf(TEXT("%s: exactly one trigger leads to %s"), Leg, ToMap), Matching, 1);
		TestTrue(FString::Printf(TEXT("%s: the trigger lands travellers on %s (found %s)"), Leg, *ExpectedArrival.ToString(), *BasementTravel::ArrivalOf(*Trigger).ToString()), BasementTravel::ArrivalOf(*Trigger) == ExpectedArrival);
		TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
		BasementTravel::Players(World, Survivors, MannequinPC);
		TestEqual(FString::Printf(TEXT("%s: two living survivors before departure"), Leg), Survivors.Num(), 2);
		TestTrue(FString::Printf(TEXT("%s: the mannequin player is in the match before departure"), Leg), MannequinPC != nullptr);
		// Stand them inside the volume. Overlap is what starts travel in a real match (every living survivor must be on it).
		for (int32 Index = 0; Index < Survivors.Num(); ++Index)
			Survivors[Index]->TeleportTo(Trigger->GetActorLocation() + FVector(0., 40. * (Index == 0 ? -1. : 1.), 0.), Survivors[Index]->GetActorRotation());
		AddInfo(FString::Printf(TEXT("[BasementTravel] %s depart from %s via %s to %s (arrival %s), survivors=%d"), Leg,
			*World->GetPackage()->GetName(), *Trigger->GetName(), ToMap, *ExpectedArrival.ToString(), Survivors.Num()));
		return true;
	};
	// One arrival: all three clients show the new map in progress, and both survivors stand on a PlayerStart with the arrival tag.
	const auto Arrived = [this](const TCHAR* Map, const FName Arrival, const TCHAR* Leg, const double Seconds) -> bool
	{
		UWorld* World = BasementTravel::ServerWorld();
		if (!World || !World->GetPackage()->GetName().Contains(Map) || BasementTravel::ReadyClients(Map) < 3) return false;
		auto* Mode = World->GetAuthGameMode<AMultiplayTestGameMode>();
		if (!Mode || !Mode->IsAuthoritativeMatchInProgress()) return false;
		TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
		BasementTravel::Players(World, Survivors, MannequinPC);
		if (Survivors.Num() < 2 || !MannequinPC) return false;
		TestTrue(FString::Printf(TEXT("%s: the travel option carries arrival %s"), Leg, *Arrival.ToString()),
			Mode->OptionsString.Contains(FString::Printf(TEXT("ElevatorArrival=%s"), *Arrival.ToString())));
		for (APlayerCharacter* Survivor : Survivors)
		{
			const double Distance = BasementTravel::ArrivalDistance(World, *Survivor, Arrival);
			TestTrue(FString::Printf(TEXT("%s: %s arrives on a PlayerStart tagged %s (%.0f cm)"), Leg, *Survivor->GetName(), *Arrival.ToString(), Distance),
				Distance >= 0.0 && Distance < 300.0);
		}
		AddInfo(FString::Printf(TEXT("[BasementTravel] %s arrived in %s after %.1f s: clients=3 survivors=%d mannequinPlayer=%s"), Leg, Map, Seconds,
			Survivors.Num(), *GetNameSafe(MannequinPC->GetViewedMannequin())));
		return true;
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, End, Depart, Arrived]()
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Deadline)
		{
			AddError(FString::Printf(TEXT("Basement round trip timed out at step %d"), State->Step));
			End();
			return true;
		}
		UWorld* World = BasementTravel::ServerWorld();
		switch (State->Step)
		{
		case 0: // match running in the basement with two survivors and the mannequin player
		{
			if (!World || !World->GetPackage()->GetName().Contains(BasementTravel::BasementMap)) return false;
			auto* Mode = World->GetAuthGameMode<AMultiplayTestGameMode>();
			TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
			if (Mode && Mode->IsAuthoritativeMatchInProgress()) BasementTravel::Players(World, Survivors, MannequinPC);
			if (Survivors.Num() != 2 || !MannequinPC || BasementTravel::ReadyClients(BasementTravel::BasementMap) < 3) return false;
			State->At = Now; ++State->Step;
			return false;
		}
		case 1: // let the start settle, then B1 -> 1F through BasementLinkAuto
			if (Now - State->At < 4.) return false;
			if (!Depart(World, BasementTravel::FirstFloorMap, TEXT("F1_FromB1"), TEXT("B1->1F"))) { End(); return true; }
			State->LegStartedAt = Now; ++State->Step;
			return false;
		case 2:
			if (!Arrived(BasementTravel::FirstFloorMap, TEXT("F1_FromB1"), TEXT("B1->1F"), Now - State->LegStartedAt)) return false;
			State->At = Now; ++State->Step;
			return false;
		case 3: // 1F -> B1 through the 1F map's own stairs trigger
			if (Now - State->At < 4.) return false;
			if (!Depart(World, BasementTravel::BasementMap, TEXT("B1_From1F"), TEXT("1F->B1"))) { End(); return true; }
			State->LegStartedAt = Now; ++State->Step;
			return false;
		case 4:
			if (!Arrived(BasementTravel::BasementMap, TEXT("B1_From1F"), TEXT("1F->B1"), Now - State->LegStartedAt)) return false;
			End();
			return true;
		}
		return false;
	}));
	return true;
}
// 12-24 (user: "1층 -> 구출 -> 지하맵 탈출 및 1층 전환은? ... 1층 지하로 내려가는거지 일단 먼저가"): the whole trip in one match.
// Start on 1F (MultiplayTest2), take the 1F stairs down (arrival B1_From1F), catch one survivor in the basement and rescue them
// with one well-timed client F interaction (the failed and abandoned attempts stay in the MultiplayerRescue test), walk the
// rescued survivor up the ramp with BasementLinkAuto left ON while the rescuer waits on that link, and check that the whole
// match travels back to 1F (arrival F1_FromB1) with the rescued survivor alive and no longer held. The ramp walk side-steps a
// blocking pawn like the MultiplayerRescue test (12-24, 3-나). Game and map code are not changed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectBasementRescueTripPIETest, "ProjectProject01.Editor.BasementRescueTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectBasementRescueTripPIETest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) { AddError(TEXT("Stop the current PIE session first")); return false; }
	auto* Voice = GetMutableDefault<UProjectProject01VoiceChatSubsystem>();
	const auto* VoiceProperty = FindFProperty<FBoolProperty>(Voice->GetClass(), TEXT("bEnableSurvivorProximityVoice"));
	if (!VoiceProperty) return false;
	const bool bOldVoice = VoiceProperty->GetPropertyValue_InContainer(Voice);
	VoiceProperty->SetPropertyValue_InContainer(Voice, false);
	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.EditorPlaySettings->SetPlayNetMode(PIE_Client);
	Request.EditorPlaySettings->SetPlayNumberOfClients(3);
	Request.EditorPlaySettings->SetServerPort(18383);
	Request.GlobalMapOverride = TEXT("/Game/MyProject/Level/MultiplayTest2");
	Request.GameModeOverride = nullptr;
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();
	struct FState
	{
		int32 Step = 0;
		double At = 0., NextAt = 0., LegStartedAt = 0.;
		int32 CaptiveId = INDEX_NONE;
		TWeakObjectPtr<APlayerCharacter> Captive, Rescuer, LocalRescuer, WalkingClient;
		TWeakObjectPtr<AProjectMultiplayerRescueStation> Station;
		int32 RampWaypoint = 0, Detours = 0;
		double BestTargetDistance = 0., ProgressAt = 0., DetourUntil = 0.;
		FVector Detour = FVector::ZeroVector;
		bool bWalkDone = false;
		int32 Attempts = 0, AlarmsSeen = 0;
	};
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 240.;
	const auto End = [Voice, VoiceProperty, bOldVoice]()
	{
		GEditor->RequestEndPlayMap();
		VoiceProperty->SetPropertyValue_InContainer(Voice, bOldVoice);
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, End]()
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Deadline)
		{
			AddError(FString::Printf(TEXT("Basement rescue trip timed out at step %d (ramp waypoint %d, detours %d)"), State->Step, State->RampWaypoint, State->Detours));
			End();
			return true;
		}
		if (Now < State->NextAt) return false;
		UWorld* World = BasementTravel::ServerWorld();
		const auto PressF = [&]()
		{
			if (auto* Player = State->LocalRescuer.Get())
				if (auto* Interaction = Player->FindComponentByClass<UPlayerInteractionComponent>()) Interaction->TryInteract();
		};
		const auto ClientPawnOf = [](const int32 PlayerId) -> APlayerCharacter*
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* ClientWorld = Context.World();
				if (!ClientWorld || ClientWorld->WorldType != EWorldType::PIE || ClientWorld->GetNetMode() != NM_Client) continue;
				auto* PC = ClientWorld->GetFirstPlayerController();
				auto* Pawn = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
				if (Pawn && Pawn->GetPlayerState() && Pawn->GetPlayerState()->GetPlayerId() == PlayerId) return Pawn;
			}
			return nullptr;
		};
		const auto FindLink = [](UWorld* InWorld) -> AProjectProject01LevelTransitionTrigger*
		{
			for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(InWorld); It; ++It)
				if (It->ActorHasTag(TEXT("BasementLinkAuto"))) return *It;
			return nullptr;
		};
		switch (State->Step)
		{
		case 0: // a match on 1F with two survivors and the mannequin player
		{
			if (!World || !World->GetPackage()->GetName().Contains(BasementTravel::FirstFloorMap)) return false;
			auto* Mode = World->GetAuthGameMode<AMultiplayTestGameMode>();
			TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
			if (Mode && Mode->IsAuthoritativeMatchInProgress()) BasementTravel::Players(World, Survivors, MannequinPC);
			if (Survivors.Num() != 2 || !MannequinPC || BasementTravel::ReadyClients(BasementTravel::FirstFloorMap) < 3) return false;
			State->At = Now; ++State->Step;
			return false;
		}
		case 1: // 1F -> B1 by the 1F map's own stairs trigger
		{
			if (Now - State->At < 4.) return false;
			AProjectProject01LevelTransitionTrigger* Stairs = nullptr;
			for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(World); It; ++It)
				if (BasementTravel::DestinationOf(**It).Contains(BasementTravel::BasementMap)) Stairs = *It;
			if (!Stairs) { AddError(TEXT("1F has no trigger down to the rescue basement")); End(); return true; }
			TestTrue(TEXT("1F stairs land travellers on B1_From1F"), BasementTravel::ArrivalOf(*Stairs) == FName(TEXT("B1_From1F")));
			TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
			BasementTravel::Players(World, Survivors, MannequinPC);
			for (int32 Index = 0; Index < Survivors.Num(); ++Index)
				Survivors[Index]->TeleportTo(Stairs->GetActorLocation() + FVector(0., 40. * (Index == 0 ? -1. : 1.), 0.), Survivors[Index]->GetActorRotation());
			AddInfo(FString::Printf(TEXT("[BasementTrip] 1F->B1 depart via %s, survivors=%d"), *Stairs->GetName(), Survivors.Num()));
			State->LegStartedAt = Now; ++State->Step;
			return false;
		}
		case 2: // arrival in the basement, then one survivor is caught
		{
			if (!World || !World->GetPackage()->GetName().Contains(BasementTravel::BasementMap) || BasementTravel::ReadyClients(BasementTravel::BasementMap) < 3) return false;
			auto* Mode = World->GetAuthGameMode<AMultiplayTestGameMode>();
			TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
			if (Mode && Mode->IsAuthoritativeMatchInProgress()) BasementTravel::Players(World, Survivors, MannequinPC);
			TActorIterator<AProjectMultiplayerRescueStation> Station(World);
			if (Survivors.Num() != 2 || !MannequinPC || !Station || !MannequinPC->GetViewedMannequin()) return false;
			if (State->At < State->LegStartedAt) // first tick in the basement: check the arrival once
			{
				for (APlayerCharacter* Survivor : Survivors)
				{
					const double Distance = BasementTravel::ArrivalDistance(World, *Survivor, TEXT("B1_From1F"));
					TestTrue(FString::Printf(TEXT("1F->B1: %s arrives on a PlayerStart tagged B1_From1F (%.0f cm)"), *Survivor->GetName(), Distance), Distance >= 0.0 && Distance < 300.0);
				}
				AddInfo(FString::Printf(TEXT("[BasementTrip] 1F->B1 arrived after %.1f s: clients=3 survivors=%d"), Now - State->LegStartedAt, Survivors.Num()));
				State->At = Now;
				return false;
			}
			if (Now - State->At < 4.) return false; // let the arrival settle before the catch
			Mode->ToggleMannequinCatchDamage(MannequinPC);
			State->Station = *Station;
			State->Captive = Survivors[0];
			State->Rescuer = Survivors[1];
			State->CaptiveId = Survivors[0]->GetPlayerState() ? Survivors[0]->GetPlayerState()->GetPlayerId() : INDEX_NONE;
			Survivors[0]->SetRemainingDeathCountForGameMode(0);
			Survivors[0]->HandleMannequinCatch(MannequinPC->GetViewedMannequin());
			TestTrue(TEXT("B1: the caught survivor is held for rescue, not dead"), Survivors[0]->IsAwaitingMultiplayerRescue() && !Survivors[0]->IsGameOver());
			Survivors[1]->TeleportTo(Station->GetActorLocation() + FVector(-185, 0, -34), FRotator::ZeroRotator);
			++State->Step;
			return false;
		}
		case 3: // the captive is in the cell; the rescuer's client faces the panel
		{
			if (!State->Station.IsValid() || !State->Station->GetDetainedSurvivor()) return false;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* ClientWorld = Context.World();
				if (!ClientWorld || ClientWorld->WorldType != EWorldType::PIE || ClientWorld->GetNetMode() != NM_Client) continue;
				auto* PC = ClientWorld->GetFirstPlayerController();
				auto* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
				TActorIterator<AProjectMultiplayerRescueStation> Station(ClientWorld);
				if (!Player || !Station || !Station->GetDetainedSurvivor() || !Station->CanInteract_Implementation(Player)
					|| FVector::Dist2D(Player->GetActorLocation(), Station->GetActorLocation()) > 235.f) continue;
				FVector Eye; FRotator View;
				PC->GetPlayerViewPoint(Eye, View);
				PC->SetControlRotation((Station->GetActorLocation() - Eye).Rotation());
				State->LocalRescuer = Player;
				State->NextAt = Now + .35;
				++State->Step;
				break;
			}
			return false;
		}
		case 4: // start the attempt
			PressF();
			++State->Attempts;
			++State->Step;
			return false;
		case 5: // finish it on time (the same timing as the MultiplayerRescue test's successful attempt)
			if (State->Station.IsValid() && State->Station->IsAttemptInProgress() && State->Station->GetAttemptAge() >= .95)
			{
				PressF();
				++State->Step;
			}
			return false;
		case 6: // released, alive, can walk; the rescuer goes to wait on the 1F link at the ramp top
		{
			if (State->Station.IsValid() && State->Station->GetDetainedSurvivor() && !State->Station->IsAttemptInProgress()
				&& State->Station->GetAlarmCount() > State->AlarmsSeen)
			{
				State->AlarmsSeen = State->Station->GetAlarmCount();
				AddInfo(FString::Printf(TEXT("[BasementTrip] rescue attempt %d was mistimed (alarm %d); trying again"), State->Attempts, State->AlarmsSeen));
				if (State->Attempts >= 3) { AddError(TEXT("Three rescue attempts in a row were mistimed")); End(); return true; }
				State->NextAt = Now + 1.;
				State->Step = 4;
				return false;
			}
			APlayerCharacter* Walker = ClientPawnOf(State->CaptiveId);
			if (!State->Station.IsValid() || !State->Captive.IsValid() || State->Station->GetDetainedSurvivor() || State->Captive->IsAwaitingMultiplayerRescue() || !Walker) return false;
			auto* PC = Cast<AMultiplayTestPlayerController>(Walker->GetController());
			if (!PC || PC->GetViewTarget() != Walker || PC->IsMoveInputIgnored()) return false;
			TestFalse(TEXT("B1: the rescue does not kill the captive"), State->Captive->IsGameOver());
			TestTrue(TEXT("B1: the rescued survivor can walk again"), State->Captive->GetCharacterMovement()->MovementMode == MOVE_Walking);
			AProjectProject01LevelTransitionTrigger* Link = FindLink(World);
			if (!Link) { AddError(TEXT("B1 has no BasementLinkAuto trigger")); End(); return true; }
			TestTrue(TEXT("B1: the link at the ramp top leads to 1F"), BasementTravel::DestinationOf(*Link).Contains(BasementTravel::FirstFloorMap));
			if (State->Rescuer.IsValid()) State->Rescuer->TeleportTo(Link->GetActorLocation(), State->Rescuer->GetActorRotation());
			AddInfo(FString::Printf(TEXT("[BasementTrip] rescued on attempt %d; rescuer waits on %s at %s"), State->Attempts, *Link->GetName(), *Link->GetActorLocation().ToCompactString()));
			State->WalkingClient = Walker;
			State->LegStartedAt = State->ProgressAt = Now;
			State->BestTargetDistance = TNumericLimits<double>::Max();
			++State->Step;
			return false;
		}
		case 7: // the rescued survivor walks up the ramp; travel to 1F starts once both living survivors are on the link
		{
			if (World && World->GetPackage()->GetName().Contains(BasementTravel::FirstFloorMap)) { ++State->Step; return false; }
			if (!State->Captive.IsValid() || !State->WalkingClient.IsValid()) return false; // seamless travel in progress
			const FVector Route[] = {
				FVector(3840,585,-344), FVector(3510,585,-344), FVector(3260,565,-344),
				FVector(2725,550,-151), FVector(2050,550,96), FVector(1850,550,96)
			};
			if (State->RampWaypoint >= UE_ARRAY_COUNT(Route))
			{
				// End of the scripted route. A real player keeps walking into the link; do the same toward its centre.
				if (!State->bWalkDone) { State->bWalkDone = true; AddInfo(FString::Printf(TEXT("[BasementTrip] ramp walked in %.1f s, heading into the link"), Now - State->LegStartedAt)); }
				if (AProjectProject01LevelTransitionTrigger* Link = FindLink(World))
					State->WalkingClient->AddMovementInput((Link->GetActorLocation() - State->WalkingClient->GetActorLocation()).GetSafeNormal2D());
				return false;
			}
			const FVector Target = Route[State->RampWaypoint];
			const double TargetDistance = FVector::Dist2D(Target, State->Captive->GetActorLocation());
			if (TargetDistance <= 40.)
			{
				++State->RampWaypoint;
				State->ProgressAt = Now;
				State->BestTargetDistance = TNumericLimits<double>::Max();
				return false;
			}
			if (TargetDistance < State->BestTargetDistance - 20.) { State->BestTargetDistance = TargetDistance; State->ProgressAt = Now; }
			if (State->DetourUntil == 0. && Now - State->ProgressAt > 1.5)
			{
				const FVector Here = State->Captive->GetActorLocation();
				const FVector Ahead = (Target - Here).GetSafeNormal2D();
				const FVector Side(-Ahead.Y, Ahead.X, 0.);
				const APawn* Blocker = nullptr; double BlockerDistance = 150.;
				for (TActorIterator<APawn> It(World); It; ++It)
				{
					const double Distance = FVector::Dist2D(It->GetActorLocation(), Here);
					if (*It == State->Captive.Get() || Distance >= BlockerDistance || FMath::Abs(It->GetActorLocation().Z - Here.Z) > 150.) continue;
					BlockerDistance = Distance; Blocker = *It;
				}
				const double AwaySign = Blocker && FVector::DotProduct(Side, Here - Blocker->GetActorLocation()) < 0. ? -1. : 1.;
				UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
				for (const double Sign : {AwaySign, -AwaySign})
				{
					FNavLocation Spot;
					if (!Nav || !Nav->ProjectPointToNavigation(Here + Side * (150. * Sign) + Ahead * 100., Spot, FVector(50., 50., 150.))) continue;
					State->Detour = Spot.Location; State->DetourUntil = Now + 2.; ++State->Detours;
					AddInfo(FString::Printf(TEXT("[BasementTrip] detour #%d at waypoint %d around %s"), State->Detours, State->RampWaypoint, Blocker ? *Blocker->GetName() : TEXT("none")));
					break;
				}
				State->ProgressAt = Now;
			}
			const bool bDetour = State->DetourUntil > 0. && Now < State->DetourUntil && FVector::Dist2D(State->Detour, State->Captive->GetActorLocation()) > 40.;
			if (!bDetour && State->DetourUntil > 0.) { State->DetourUntil = 0.; State->BestTargetDistance = TargetDistance; State->ProgressAt = Now; }
			const FVector Goal = bDetour ? State->Detour : Target;
			State->WalkingClient->AddMovementInput((Goal - State->WalkingClient->GetActorLocation()).GetSafeNormal2D());
			return false;
		}
		case 8: // back on 1F: everyone arrived on F1_FromB1, the rescued survivor is alive and no longer held
		{
			if (!World || !World->GetPackage()->GetName().Contains(BasementTravel::FirstFloorMap) || BasementTravel::ReadyClients(BasementTravel::FirstFloorMap) < 3) return false;
			auto* Mode = World->GetAuthGameMode<AMultiplayTestGameMode>();
			TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC = nullptr;
			if (Mode && Mode->IsAuthoritativeMatchInProgress()) BasementTravel::Players(World, Survivors, MannequinPC);
			if (Survivors.Num() < 2 || !MannequinPC) return false;
			APlayerCharacter* Rescued = nullptr;
			for (APlayerCharacter* Survivor : Survivors)
			{
				if (Survivor->GetPlayerState() && Survivor->GetPlayerState()->GetPlayerId() == State->CaptiveId) Rescued = Survivor;
				const double Distance = BasementTravel::ArrivalDistance(World, *Survivor, TEXT("F1_FromB1"));
				TestTrue(FString::Printf(TEXT("B1->1F: %s arrives on a PlayerStart tagged F1_FromB1 (%.0f cm)"), *Survivor->GetName(), Distance), Distance >= 0.0 && Distance < 300.0);
			}
			TestTrue(TEXT("B1->1F: the rescued survivor reaches 1F alive and no longer held"),
				Rescued && !Rescued->IsGameOver() && !Rescued->IsAwaitingMultiplayerRescue());
			AddInfo(FString::Printf(TEXT("[BasementTrip] B1->1F arrived %.1f s after the rescue: clients=3 survivors=%d detours=%d mannequinPlayer=%s"),
				Now - State->LegStartedAt, Survivors.Num(), State->Detours, *GetNameSafe(MannequinPC->GetViewedMannequin())));
			End();
			return true;
		}
		}
		return false;
	}));
	return true;
}
#endif
