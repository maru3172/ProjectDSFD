#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "MannequinAICharacter.h"
#include "NavigationSystem.h"
#include "Misc/AutomationTest.h"
#include "MultiplayTestPlayerController.h"
#include "PlayerCharacter.h"
#include "PlayerInteractionComponent.h"
#include "ProjectMultiplayerRescue.h"
#include "ProjectProject01LevelTransitionTrigger.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectProject01VoiceChatSubsystem.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectMultiplayerRescuePIETest, "ProjectProject01.Editor.MultiplayerRescue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectMultiplayerRescuePIETest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) return false;
	auto* Voice = GetMutableDefault<UProjectProject01VoiceChatSubsystem>();
	const auto* VoiceProperty = FindFProperty<FBoolProperty>(Voice->GetClass(), TEXT("bEnableSurvivorProximityVoice"));
	if (!VoiceProperty) return false;
	const bool bOldVoice = VoiceProperty->GetPropertyValue_InContainer(Voice);
	VoiceProperty->SetPropertyValue_InContainer(Voice, false);
	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.EditorPlaySettings->SetPlayNetMode(PIE_Client);
	Request.EditorPlaySettings->SetPlayNumberOfClients(3);
	Request.EditorPlaySettings->SetServerPort(18379);
	Request.GlobalMapOverride = TEXT("/Game/MyProject/Level/MultiplayerRescueTest");
	Request.GameModeOverride = nullptr;
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();
	struct FState
	{
		int32 Step = 0;
		double NextAt = 0.;
		double DetainedAt = 0.;
		bool bSawLocalFall = false;
		int32 RampWaypoint = 0;
		double WalkStartedAt = 0., WalkLoggedAt = 0., WaypointStartedAt = 0.;
		// 12-24 (item 3, 나): detour walk state. Best distance to the current waypoint, when it last improved, the side-step point.
		double BestTargetDistance = 0., ProgressAt = 0., DetourUntil = 0.;
		FVector Detour = FVector::ZeroVector;
		int32 Detours = 0;
		FVector CaptiveLocation = FVector::ZeroVector;
		TWeakObjectPtr<AProjectMultiplayerRescueStation> Station;
		TWeakObjectPtr<AProjectMultiplayerRescueStation> LocalStation;
		TWeakObjectPtr<APlayerCharacter> Captive, Rescuer, LocalRescuer, LocalCaptive;
		TWeakObjectPtr<APlayerCharacter> WalkingClient;
		TWeakObjectPtr<AMannequinAICharacter> Catcher;
	};
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 80.;
	// 12-23: step 8 sometimes ran out of the 80 s budget (2 of 14 runs, also without lag). Log the walk so the cause can be seen.
	const auto WalkSnapshot = [](const FState& S, const TCHAR* Why) -> FString
	{
		const APlayerCharacter* Server = S.Captive.Get(); const APlayerCharacter* Client = S.WalkingClient.Get();
		FString Near;
		if (Server)
			for (TActorIterator<APawn> It(Server->GetWorld()); It; ++It)
				if (*It != Server && FVector::Dist(It->GetActorLocation(), Server->GetActorLocation()) < 200.f)
					Near += FString::Printf(TEXT("%s@%.0f "), *It->GetName(), FVector::Dist(It->GetActorLocation(), Server->GetActorLocation()));
		return FString::Printf(TEXT("[RescueWalk] %s Waypoint=%d WalkS=%.1f WaypointS=%.1f Server=%s Client=%s ServerSpeed=%.0f ClientSpeed=%.0f ServerMode=%d Near=%s"),
			Why, S.RampWaypoint, FPlatformTime::Seconds() - S.WalkStartedAt, FPlatformTime::Seconds() - S.WaypointStartedAt,
			Server ? *Server->GetActorLocation().ToCompactString() : TEXT("none"), Client ? *Client->GetActorLocation().ToCompactString() : TEXT("none"),
			Server ? Server->GetVelocity().Size2D() : -1.f, Client ? Client->GetVelocity().Size2D() : -1.f,
			Server && Server->GetCharacterMovement() ? int32(Server->GetCharacterMovement()->MovementMode.GetValue()) : -1, Near.IsEmpty() ? TEXT("-") : *Near.TrimEnd());
	};
	const auto End = [Voice, VoiceProperty, bOldVoice]()
	{
		GEditor->RequestEndPlayMap();
		VoiceProperty->SetPropertyValue_InContainer(Voice, bOldVoice);
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, End, WalkSnapshot]()
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Deadline)
		{
			if (State->Step == 8 && State->WalkStartedAt > 0.) AddInfo(WalkSnapshot(*State, TEXT("Timeout")));
			AddError(FString::Printf(TEXT("Three-client rescue timed out at step %d"), State->Step));
			End();
			return true;
		}
		if (Now < State->NextAt) return false;
		const auto PressF = [&]()
		{
			if (auto* Player = State->LocalRescuer.Get())
				if (auto* Interaction = Player->FindComponentByClass<UPlayerInteractionComponent>()) Interaction->TryInteract();
		};
		const auto FindCaptiveClient = [&]() -> APlayerCharacter*
		{
			const auto* ServerState = State->Captive.IsValid() ? State->Captive->GetPlayerState() : nullptr;
			if (!ServerState) return nullptr;
			for (const auto& Context : GEngine->GetWorldContexts())
			{
				auto* World = Context.World();
				if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() != NM_Client) continue;
				auto* PC = World->GetFirstPlayerController();
				auto* Pawn = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
				const auto* PlayerState = Pawn ? Pawn->GetPlayerState() : nullptr;
				if (PlayerState && PlayerState->GetPlayerId() == ServerState->GetPlayerId()) return Pawn;
			}
			return nullptr;
		};
		switch (State->Step)
		{
		case 0:
			for (const auto& Context : GEngine->GetWorldContexts())
			{
				auto* World = Context.World();
				if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() != NM_DedicatedServer) continue;
				auto* Mode = World->GetAuthGameMode<AProjectMultiplayerRescueGameMode>();
				if (!Mode || !Mode->IsAuthoritativeMatchInProgress()) continue;
				TArray<APlayerCharacter*> Survivors;
				AMultiplayTestPlayerController* Mannequin = nullptr;
				for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
					if (auto* PC = Cast<AMultiplayTestPlayerController>(It->Get()))
					{
						if (auto* Player = Cast<APlayerCharacter>(PC->GetPawn())) Survivors.Add(Player);
						if (PC->GetViewedMannequin()) Mannequin = PC;
					}
				TActorIterator<AProjectMultiplayerRescueStation> Station(World);
				if (Survivors.Num() != 2 || !Mannequin || !Station) continue;
				Mode->ToggleMannequinCatchDamage(Mannequin);
				State->Station = *Station;
				State->Captive = Survivors[0];
				State->Rescuer = Survivors[1];
				State->Catcher = Mannequin->GetViewedMannequin();
				const FVector CaughtAt = Survivors[0]->GetActorLocation();
				Survivors[0]->SetRemainingDeathCountForGameMode(0);
				Survivors[0]->HandleMannequinCatch(State->Catcher.Get());
				State->DetainedAt = World->GetTimeSeconds();
				TestTrue(TEXT("The capture starts on the original spot without ending the survivor's life"),
					Survivors[0]->IsAwaitingMultiplayerRescue() && !Survivors[0]->IsGameOver()
					&& !Station->GetDetainedSurvivor() && Survivors[0]->GetActorLocation().Equals(CaughtAt, 1.f));
				TestFalse(TEXT("The captive cannot use their own rescue panel"), Station->CanInteract_Implementation(Survivors[0]));
				TestFalse(TEXT("A distant or fabricated camera cannot request rescue"),
					Station->TryInteractFromView(Survivors[1], Station->GetActorLocation() - FVector(200,0,0), FVector::ForwardVector));
				Survivors[1]->TeleportTo(Station->GetActorLocation() + FVector(-185,0,-34), FRotator::ZeroRotator);
				++State->Step;
				break;
			}
			break;
		case 1:
		{
			auto* OwnPawn = FindCaptiveClient();
			auto* CaptivePC = OwnPawn ? Cast<AMultiplayTestPlayerController>(OwnPawn->GetController()) : nullptr;
			if (!CaptivePC || !State->Station.IsValid()) break;
			if (CaptivePC->GetViewTarget() == OwnPawn && OwnPawn->GetLocalDeathPresentationRemaining(CaptivePC) > .25f)
				State->bSawLocalFall = true;
			if (!State->Station->GetDetainedSurvivor() || !CaptivePC->IsFreeSpectatingTarget(CaptivePC->GetViewTarget())
				|| CaptivePC->GetViewTarget() == OwnPawn) break;
			TestTrue(TEXT("The captive plays a fall on their own camera before spectating"), State->bSawLocalFall);
			TestTrue(TEXT("The captive actually watches their teammate with movement blocked"),
				CaptivePC->IsMoveInputIgnored() && Cast<APlayerCharacter>(CaptivePC->GetViewTarget()));
			State->WalkingClient = OwnPawn;
			State->CaptiveLocation = State->Captive->GetActorLocation();
			for (const auto& Context : GEngine->GetWorldContexts())
			{
				auto* World = Context.World();
				if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() != NM_Client) continue;
				auto* PC = World->GetFirstPlayerController();
				auto* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
				TActorIterator<AProjectMultiplayerRescueStation> Station(World);
				if (!Player || !Station || !Station->GetDetainedSurvivor() || !Station->CanInteract_Implementation(Player)
					|| !Station->GetDetainedSurvivor()->IsAwaitingMultiplayerRescue()
					|| FVector::Dist2D(Player->GetActorLocation(), Station->GetActorLocation()) > 235.f) continue;
				FVector Eye; FRotator View;
				PC->GetPlayerViewPoint(Eye, View);
				PC->SetControlRotation((Station->GetActorLocation() - Eye).Rotation());
				State->LocalRescuer = Player;
				State->LocalCaptive = Station->GetDetainedSurvivor();
				State->LocalStation = *Station;
				State->NextAt = Now + .35;
				++State->Step;
				break;
			}
			break;
		}
		case 2:
			PressF();
			State->NextAt = Now + .28;
			++State->Step;
			break;
		case 3:
			if (State->Station.IsValid() && State->Station->IsAttemptInProgress())
			{
				PressF();
				State->NextAt = Now + .28;
				++State->Step;
			}
			break;
		case 4:
			if (State->Station.IsValid() && !State->Station->IsAttemptInProgress() && State->Station->GetAlarmCount() == 1)
			{
				TestTrue(TEXT("A mistimed attempt alarms and leaves the captive in place"),
					State->Captive.IsValid() && State->Station->GetDetainedSurvivor() == State->Captive.Get());
				auto* PC = Cast<AMultiplayTestPlayerController>(State->WalkingClient->GetController());
				TestTrue(TEXT("A failed rescue leaves the captive watching the teammate"),
					PC && PC->GetViewTarget() != State->WalkingClient.Get() && PC->IsFreeSpectatingTarget(PC->GetViewTarget()));
				PressF();
				++State->Step;
			}
			break;
		case 5:
			if (State->Station.IsValid() && State->Station->GetWorld()->GetTimeSeconds() >= State->DetainedAt + 21.)
			{
				if (!TestTrue(TEXT("An abandoned attempt alarms without eliminating the captive, even after 20 seconds"),
					State->Station->GetAlarmCount() == 2 && !State->Station->IsAttemptInProgress()
					&& State->Captive.IsValid() && !State->Captive->IsGameOver()
					&& State->Station->GetDetainedSurvivor() == State->Captive.Get()))
				{
					End();
					return true;
				}
				PressF();
				++State->Step;
			}
			break;
		case 6:
			if (State->Station.IsValid() && State->Station->IsAttemptInProgress() && State->Station->GetAttemptAge() >= .95)
			{
				PressF();
				++State->Step;
			}
			break;
		case 7:
			if (State->Station.IsValid() && State->Captive.IsValid() && !State->Station->GetDetainedSurvivor()
				&& !State->Captive->IsAwaitingMultiplayerRescue() && State->LocalCaptive.IsValid()
				&& !State->LocalCaptive->IsAwaitingMultiplayerRescue() && State->LocalStation.IsValid()
				&& State->LocalStation->IsGateOpen() && State->WalkingClient.IsValid())
			{
				auto* PC = Cast<AMultiplayTestPlayerController>(State->WalkingClient->GetController());
				if (!PC || PC->GetViewTarget() != State->WalkingClient.Get() || PC->IsMoveInputIgnored() || PC->IsLookInputIgnored()) break;
				TestFalse(TEXT("Rescue returns the client to their own camera with no lingering death blackout"),
					State->WalkingClient->HasLocalDeathBlackout(PC));
				TestFalse(TEXT("Client F interaction rescues the captive without a death"), State->Captive->IsGameOver());
				TestTrue(TEXT("The rescuer's client still sees the same survivor on B1 after release"),
					!State->LocalCaptive->IsHidden() && !State->LocalCaptive->IsGameOver()
					&& State->LocalCaptive->GetActorLocation().Z < 0.f);
				TestTrue(TEXT("The rescued survivor can walk again"),
					State->Captive->GetCharacterMovement()->MovementMode == MOVE_Walking);
				TestTrue(TEXT("Rescue opens the gate and releases the captive in place"),
					State->Station->IsGateOpen() && FVector::Dist2D(State->CaptiveLocation, State->Captive->GetActorLocation()) < 4.f);
				TestTrue(TEXT("Both survivors remain on B1 after release"),
					State->Captive->GetActorLocation().Z < 0.f && State->Rescuer->GetActorLocation().Z < 0.f);
				++State->Step;
			}
			break;
		case 8:
			if (State->Captive.IsValid() && State->Rescuer.IsValid() && State->Station.IsValid())
			{
				if (!State->WalkingClient.IsValid()) break;
				// The ramp top now also holds the two-way 1F <-> B1 link (BasementLinkAuto, 2026-11-15) that travels to the 1F
				// match map. This step checks the physical walk up the ramp inside this map, so the link stays out of it.
				if (State->RampWaypoint == 0)
					for (const auto& Context : GEngine->GetWorldContexts())
						if (UWorld* PieWorld = Context.World(); PieWorld && PieWorld->WorldType == EWorldType::PIE)
							for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(PieWorld); It; ++It)
								if (It->ActorHasTag(TEXT("BasementLinkAuto"))) It->SetActorEnableCollision(false);
				const FVector Route[] = {
					FVector(3840,585,-344), FVector(3510,585,-344), FVector(3260,565,-344),
					FVector(2725,550,-151), FVector(2050,550,96), FVector(1850,550,96)
				};
				const FVector Target = Route[State->RampWaypoint];
				if (State->WalkStartedAt == 0.)
				{
					State->WalkStartedAt = State->WaypointStartedAt = State->WalkLoggedAt = State->ProgressAt = Now;
					State->BestTargetDistance = TNumericLimits<double>::Max();
				}
				if (Now - State->WalkLoggedAt >= 5.) { State->WalkLoggedAt = Now; AddInfo(WalkSnapshot(*State, TEXT("Progress"))); }
				const double TargetDistance = FVector::Dist2D(Target, State->Captive->GetActorLocation());
				if (TargetDistance > 40.)
				{
					// 12-24 (item 3, user choice 나): in 16 runs step 8 timed out 3 times, each time with a map mannequin standing on the
					// ramp route and blocking the walk with its body (68-69 cm from the rescued survivor, 0 cm/s for 55 s). A player
					// would step around it, so the walking client does too: when the survivor has not got 20 cm closer to the waypoint
					// for 1.5 s, it side-steps 1.5 m away from the nearest pawn within 1.5 m (and 1 m forward) to a NavMesh point, for
					// at most 2 s, then heads for the waypoint again. Map mannequins are left as they are.
					if (TargetDistance < State->BestTargetDistance - 20.) { State->BestTargetDistance = TargetDistance; State->ProgressAt = Now; }
					if (State->DetourUntil == 0. && Now - State->ProgressAt > 1.5)
					{
						UWorld* ServerWorld = State->Captive->GetWorld();
						const FVector Here = State->Captive->GetActorLocation();
						const FVector Ahead = (Target - Here).GetSafeNormal2D();
						const FVector Side(-Ahead.Y, Ahead.X, 0.);
						const APawn* Blocker = nullptr;
						double BlockerDistance = 150.;
						for (TActorIterator<APawn> It(ServerWorld); It; ++It)
						{
							const double Distance = FVector::Dist2D(It->GetActorLocation(), Here);
							if (*It == State->Captive.Get() || Distance >= BlockerDistance || FMath::Abs(It->GetActorLocation().Z - Here.Z) > 150.) continue;
							BlockerDistance = Distance;
							Blocker = *It;
						}
						// Step to the side away from the blocker first; if that side is off the NavMesh, try the other side.
						const double AwaySign = Blocker && FVector::DotProduct(Side, Here - Blocker->GetActorLocation()) < 0. ? -1. : 1.;
						UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(ServerWorld);
						for (const double Sign : {AwaySign, -AwaySign})
						{
							FNavLocation Spot;
							if (!Nav || !Nav->ProjectPointToNavigation(Here + Side * (150. * Sign) + Ahead * 100., Spot, FVector(50., 50., 150.))) continue;
							State->Detour = Spot.Location;
							State->DetourUntil = Now + 2.;
							++State->Detours;
							AddInfo(WalkSnapshot(*State, *FString::Printf(TEXT("Detour#%d Side=%+.0f Blocker=%s@%.0f"), State->Detours, Sign,
								Blocker ? *Blocker->GetName() : TEXT("none"), Blocker ? BlockerDistance : -1.)));
							break;
						}
						State->ProgressAt = Now; // if this did not help, try again after another 1.5 s
					}
					const bool bDetour = State->DetourUntil > 0. && Now < State->DetourUntil
						&& FVector::Dist2D(State->Detour, State->Captive->GetActorLocation()) > 40.;
					if (!bDetour && State->DetourUntil > 0.)
					{
						// Detour over: measure progress again from here (the side-step moved the survivor away from the waypoint).
						State->DetourUntil = 0.;
						State->BestTargetDistance = TargetDistance;
						State->ProgressAt = Now;
					}
					const FVector Goal = bDetour ? State->Detour : Target;
					State->WalkingClient->AddMovementInput((Goal - State->WalkingClient->GetActorLocation()).GetSafeNormal2D());
					break;
				}
				TestTrue(TEXT("The rescued survivor stays at the physical height of the ramp"),
					FMath::Abs(State->Captive->GetActorLocation().Z - Target.Z) < 62.f);
				AddInfo(WalkSnapshot(*State, TEXT("Reached")));
				State->WaypointStartedAt = State->ProgressAt = Now;
				State->BestTargetDistance = TNumericLimits<double>::Max();
				if (++State->RampWaypoint < UE_ARRAY_COUNT(Route)) break;
				TestTrue(TEXT("Only the survivor who walks up the ramp returns to 1F"),
					State->Captive->GetActorLocation().Z > 0.f && State->Rescuer->GetActorLocation().Z < 0.f);
				State->Captive->HandleMannequinCatch(State->Catcher.Get());
				TestTrue(TEXT("A second catch after rescue is a permanent death"),
					State->Captive->IsGameOver() && !State->Captive->IsAwaitingMultiplayerRescue() && !State->Station->GetDetainedSurvivor());
				TestEqual(TEXT("Only failed rescue attempts raise alarms"), State->Station->GetAlarmCount(), 2);
				End();
				return true;
			}
			break;
		}
		return false;
	}));
	return true;
}
#endif
