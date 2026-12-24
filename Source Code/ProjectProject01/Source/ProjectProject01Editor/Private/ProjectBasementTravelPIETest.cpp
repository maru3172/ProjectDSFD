// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "MannequinAICharacter.h"
#include "Misc/AutomationTest.h"
#include "MultiplayTestGameMode.h"
#include "MultiplayTestPlayerController.h"
#include "PlayerCharacter.h"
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
#endif
