#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectProject01Tutorial.h"
#include "ProjectProject01LevelTransitionTrigger.h"
#include "ProjectProject01GameInstance.h"
#include "ProjectProject01LoginWidget.h"
#include "ProjectProject01SaveSubsystem.h"
#include "ProjectProject01FrontendGameMode.h"
#include "ProjectProject01VoiceChatSubsystem.h"
#include "PlayerFeedbackWidgets.h"
#include "UObject/UObjectIterator.h"
#include "ProjectLoadingScreenSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraActor.h"
#include "PlayerCharacter.h"
#include "MannequinAICharacter.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UObject/UnrealType.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/SceneCapture2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "ProjectEditorTestWorlds.h"
#include "FireShutterActor.h"
#include "MultiplayTestGameMode.h"
#include "GameFramework/PlayerState.h"
#include "Engine/NetConnection.h"
#include "Engine/ActorChannel.h"
#include "MultiplayTestPlayerController.h"

namespace ProjectPlayTests
{
	bool SaveSpectatorView(APlayerController* PC,const FString& Name)
	{
		// A null-RHI run has no render target resource. Never dereference it even if
		// this helper is invoked outside the automation feature filter.
		if (!FApp::CanEverRender() || !IsValid(PC) || !IsValid(PC->GetWorld()) || !IsValid(PC->PlayerCameraManager)) return false;
		auto* Capture=PC->GetWorld()->SpawnActor<ASceneCapture2D>();
		if (!IsValid(Capture)) return false;
		ON_SCOPE_EXIT { Capture->Destroy(); };
		auto* Component=Capture->GetCaptureComponent2D();
		if (!IsValid(Component)) return false;
		auto* Texture=NewObject<UTextureRenderTarget2D>(Capture);Texture->InitAutoFormat(960,540);
		Component->TextureTarget=Texture;Component->CaptureSource=ESceneCaptureSource::SCS_FinalColorLDR;
		Component->HiddenActors=PC->HiddenActors;
		Component->bCaptureEveryFrame=false;Component->bCaptureOnMovement=false;
		Component->FOVAngle=PC->PlayerCameraManager->GetFOVAngle();
		Capture->SetActorLocationAndRotation(PC->PlayerCameraManager->GetCameraLocation(),PC->PlayerCameraManager->GetCameraRotation());
		Component->CaptureScene();TArray<FColor> Pixels;
		auto* Resource=Texture->GameThread_GetRenderTargetResource();
		const bool bRead=Resource && Resource->ReadPixels(Pixels) && Pixels.Num()==960*540;
		TArray64<uint8> PNG;if(bRead)FImageUtils::PNGCompressImageArray(960,540,Pixels,PNG);
		const FString Directory=FPaths::ProjectSavedDir()/TEXT("SpectatorCameraQA");
		IFileManager::Get().MakeDirectory(*Directory,true);
		const bool bSaved=bRead && FFileHelper::SaveArrayToFile(PNG,*(Directory/(Name+TEXT(".png"))));
		return bSaved;
	}
	void EndSession(FAutomationTestBase* Test,TFunction<void()> Cleanup={})
	{
		GEditor->RequestEndPlayMap();
		const double Deadline=FPlatformTime::Seconds()+15;
		Test->AddCommand(new FFunctionLatentCommand([Test,Deadline,Cleanup]()
		{
			if (!GEditor->IsPlaySessionInProgress()) { if (Cleanup) Cleanup(); return true; }
			if (FPlatformTime::Seconds()<Deadline) return false;
			Test->AddError(TEXT("PIE did not shut down after the test")); if (Cleanup) Cleanup(); return true;
		}));
		// Worlds a map override loaded finish their teardown on the following frames; collect them here, so a later
		// test's own garbage collection never meets a half torn-down world.
		auto Frames=MakeShared<int32>(0);
		Test->AddCommand(new FFunctionLatentCommand([Frames]{if(++*Frames<4)return false;ProjectEditorTestWorlds::ReleaseLeftoverWorlds();return true;}));
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectTutorialEditorPracticeTest,"ProjectProject01.Editor.TutorialPractice",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
void FProjectTutorialEditorPracticeTest::GetTests(TArray<FString>& Names,TArray<FString>& Commands) const
{
	Names.Add(TEXT("Survivor")); Commands.Add(TEXT("Survivor"));
	Names.Add(TEXT("Mannequin")); Commands.Add(TEXT("Mannequin"));
	Names.Add(TEXT("FreeSurvivor")); Commands.Add(TEXT("FreeSurvivor"));
	Names.Add(TEXT("FreeMannequin")); Commands.Add(TEXT("FreeMannequin"));
}
bool FProjectTutorialEditorPracticeTest::RunTest(const FString& Role)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) { AddError(TEXT("Stop the current PIE session first")); return false; }
	const auto* Defaults=GetDefault<ULevelEditorPlaySettings>();
	int32 Clients=0; EPlayNetMode NetMode; bool OneProcess=false;
	Defaults->GetPlayNumberOfClients(Clients); Defaults->GetPlayNetMode(NetMode); Defaults->GetRunUnderOneProcess(OneProcess);
	const FString PreviousURL=GEditor->UserEditedPlayWorldURL;
	const TWeakObjectPtr<UWorld> EditorWorld=GEditor->GetEditorWorldContext().World();
	const bool bFree=Role.StartsWith(TEXT("Free")),bMannequin=Role.EndsWith(TEXT("Mannequin"));
	TestTrue(TEXT("Role-specific menu starts offline practice"),UProjectProject01TutorialEditorLibrary::StartPractice(bMannequin,bFree));
	GEditor->StartQueuedPlaySessionRequest();
	const double Deadline=FPlatformTime::Seconds()+45;
	struct FReplayState { int32 Stage=0; FName Intro; TWeakObjectPtr<UWorld> Previous; };
	const auto Replay=MakeShared<FReplayState>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,bMannequin,bFree,Clients,NetMode,OneProcess,PreviousURL,EditorWorld,Deadline,Replay]()
	{
		for (const auto& Context:GEngine->GetWorldContexts())
		{
			auto* World=Context.World(); if (!World || World->WorldType!=EWorldType::PIE) continue;
			auto* Mode=World->GetAuthGameMode<AProjectProject01TutorialGameMode>();
			if (!Mode || (!bFree && !Mode->GetCurrentStep())) continue;
			auto* PC=Cast<AMultiplayTestPlayerController>(World->GetFirstPlayerController());
			if (!PC || (bMannequin ? !PC->GetViewedMannequin() : !PC->GetPawn())) continue;
			if (bFree && !UGameplayStatics::IsGamePaused(World)) continue;
			if (Replay->Stage>0)
			{
				if (World==Replay->Previous.Get()) continue;
				TestEqual(TEXT("Replays preserve the selected role"),Mode->IsMannequinTutorial(),bMannequin);
				TestTrue(TEXT("Replayed instructions still require explicit confirmation"),Mode->IsAwaitingRead());
				if (Replay->Stage==1)
				{
					TestTrue(TEXT("Practical replay skips repeated controls and starts at escape/capture"),Mode->GetCurrentStep()->Condition==(bMannequin ? EProjectTutorialCondition::Capture : EProjectTutorialCondition::Trigger));
					Replay->Stage=2; Replay->Previous=World; Mode->RestartTutorial(false); return false;
				}
				TestTrue(TEXT("Full replay restores the initial role explanation"),Mode->GetCurrentStep()->Id==Replay->Intro);
				ProjectPlayTests::EndSession(this); return true;
			}
			TestEqual(TEXT("Practice is standalone, never a dedicated/client session"),World->GetNetMode(),NM_Standalone);
			TestEqual(TEXT("Chosen editor role reaches the actual tutorial GameMode"),Mode->IsMannequinTutorial(),bMannequin);
			if (!bFree) TestTrue(TEXT("Central role instructions wait for acknowledgement"),Mode->IsAwaitingRead());
			int32 CurrentClients=0; EPlayNetMode CurrentMode; bool CurrentProcess=false;
			const auto* Current=GetDefault<ULevelEditorPlaySettings>();
			Current->GetPlayNumberOfClients(CurrentClients); Current->GetPlayNetMode(CurrentMode); Current->GetRunUnderOneProcess(CurrentProcess);
			TestTrue(TEXT("Normal multiplayer PIE preferences are unchanged"),Clients==CurrentClients && NetMode==CurrentMode && OneProcess==CurrentProcess);
			TestEqual(TEXT("One-shot role URL is restored"),GEditor->UserEditedPlayWorldURL,PreviousURL);
			TestTrue(TEXT("The edited map remains open and is not replaced"),GEditor->GetEditorWorldContext().World()==EditorWorld.Get());
			if (bFree)
			{
				TestTrue(TEXT("Free practice waits in its separate settings, not tutorial instructions"),Mode->IsFreePractice() && Mode->IsPracticeMenuOpen() && !Mode->GetCurrentStep());
				Mode->ShowPracticeMenu(false);TestFalse(TEXT("Closing the practice panel resumes PIE"),UGameplayStatics::IsGamePaused(World));
				ProjectPlayTests::EndSession(this);return true;
			}
			Replay->Intro=Mode->GetCurrentStep()->Id; Replay->Stage=1; Replay->Previous=World;
			Mode->RestartTutorial(true); return false;
		}
		if (FPlatformTime::Seconds()<Deadline) return false;
		AddError(TEXT("Offline tutorial did not initialize the selected editor role")); ProjectPlayTests::EndSession(this); return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectThreeClientTravelTest,"ProjectProject01.Editor.ThreeClientTravel",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter|EAutomationTestFlags::NonNullRHI)
bool FProjectThreeClientTravelTest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) { AddError(TEXT("Stop the current PIE session first")); return false; }
	// This is a local transport/camera test, not an EOS account/voice test. Disable
	// external voice in transient defaults only; restore after every PIE instance ends.
	auto* VoiceDefaults=GetMutableDefault<UProjectProject01VoiceChatSubsystem>();
	auto* VoiceEnabled=FindFProperty<FBoolProperty>(VoiceDefaults->GetClass(),TEXT("bEnableSurvivorProximityVoice"));
	const bool PreviousVoice=VoiceEnabled->GetPropertyValue_InContainer(VoiceDefaults);
	VoiceEnabled->SetPropertyValue_InContainer(VoiceDefaults,false);
	const TFunction<void()> Cleanup=[VoiceDefaults,VoiceEnabled,PreviousVoice]() { VoiceEnabled->SetPropertyValue_InContainer(VoiceDefaults,PreviousVoice); };
	// These two editable intermediate-floor maps intentionally use level-transition
	// volumes instead of a final-match Escape box. Keep the known map diagnostic
	// explicit; do not suppress any travel/network/assertion errors.
	AddExpectedMessage(TEXT("No multiplayer escape TriggerBox is tagged ProjectProject01Escape"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,2);
	auto Request=UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.EditorPlaySettings->SetPlayNetMode(PIE_Client); Request.EditorPlaySettings->SetPlayNumberOfClients(3);
	Request.EditorPlaySettings->SetServerPort(18377);
	Request.GlobalMapOverride=TEXT("/Game/MyProject/Level/MultiplayTest");
	Request.GameModeOverride=AMultiplayTestGameMode::StaticClass();
	GEditor->RequestPlaySession(Request); GEditor->StartQueuedPlaySessionRequest();
	const double Deadline=FPlatformTime::Seconds()+90;
	struct FState { int32 Stage=0; double At=0; bool bCameraRendered=false; TWeakObjectPtr<UWorld> Source; TWeakObjectPtr<APlayerCharacter> Live; TWeakObjectPtr<AMannequinAICharacter> Attacker; };
	const auto State=MakeShared<FState>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,State,Deadline,Cleanup]()
	{
		if (FPlatformTime::Seconds()>Deadline)
		{ AddError(FString::Printf(TEXT("Three-client travel timed out at stage %d"),State->Stage)); ProjectPlayTests::EndSession(this,Cleanup); return true; }
		if(State->Stage>=3)
		{
			int32 Effects=0;bool ObserverSeen=false;
			for(const auto& Context:GEngine->GetWorldContexts())
			{
				auto* World=Context.World();if(!World || World->WorldType!=EWorldType::PIE || World->GetNetMode()!=NM_Client)continue;
				auto* PC=Cast<AMultiplayTestPlayerController>(World->GetFirstPlayerController());if(!PC)continue;
				bool HasEffect=false;
				if(State->Stage==3)
				{for(TObjectIterator<UProjectProject01DamageFeedbackWidget> It;It;++It)if(It->GetOwningPlayer()==PC && It->IsInViewport())HasEffect=true;}
				else
				{for(TObjectIterator<UProjectProject01DeathFeedbackWidget> It;It;++It)if(It->GetOwningPlayer()==PC && It->IsInViewport())HasEffect=true;}
				if(HasEffect)
				{
					++Effects;if(PC->IsFreeSpectatingTarget(PC->GetViewTarget()))
					{ObserverSeen=true;TestTrue(TEXT("Observed target is retained through its fatal camera sequence"),PC->GetViewTarget()!=nullptr);}
				}
			}
			if(Effects<2 || !ObserverSeen)return false;
			if(State->Stage==3)
			{
				AddInfo(TEXT("Authoritative network damage VFX reached both the living owner and the existing dead observer."));
				auto* Live=State->Live.Get();if(!Live || !State->Attacker.IsValid()){AddError(TEXT("Presentation fixture lost the authoritative target"));ProjectPlayTests::EndSession(this,Cleanup);return true;}
				Live->SetRemainingDeathCountForGameMode(0);Live->HandleMannequinCatch(State->Attacker.Get());State->Stage=4;return false;
			}
			AddInfo(TEXT("Authoritative network death fade reached both owner and observer before match results."));
			ProjectPlayTests::EndSession(this,Cleanup);return true;
		}
		if (State->Stage==0)
		{
			for (const auto& Context:GEngine->GetWorldContexts())
			{
				auto* World=Context.World(); if (!World || World->WorldType!=EWorldType::PIE || World->GetNetMode()==NM_Client) continue;
				auto* Mode=World->GetAuthGameMode<AMultiplayTestGameMode>();
				if (!Mode || !Mode->IsAuthoritativeMatchInProgress()) continue;
				TArray<APlayerCharacter*> Survivors; AMultiplayTestPlayerController* MannequinPC=nullptr;
				for (FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
					if (auto* PC=Cast<AMultiplayTestPlayerController>(It->Get()))
					{
						if (auto* Pawn=Cast<APlayerCharacter>(PC->GetPawn())) Survivors.Add(Pawn);
						if (PC->GetViewedMannequin()) MannequinPC=PC;
					}
				if (Survivors.Num()!=2 || !MannequinPC) continue;
				Mode->ToggleMannequinCatchDamage(MannequinPC);
				State->Source=World; State->Live=Survivors[0];
				Survivors[1]->SetRemainingDeathCountForGameMode(0);
				Survivors[1]->HandleMannequinCatch(MannequinPC->GetViewedMannequin());
				State->Stage=1; State->At=FPlatformTime::Seconds(); break;
			}
			return false;
		}
		if (State->Stage==1)
		{
			// Allow the real death handoff to finish before requesting survivor-only travel.
			if (FPlatformTime::Seconds()-State->At<4) return false;
			auto* World=State->Source.Get(); auto* Live=State->Live.Get();
			if (!World || !Live) { AddError(TEXT("Source survivor was lost before departure")); ProjectPlayTests::EndSession(this,Cleanup); return true; }
			FActorSpawnParameters Spawn; Spawn.bDeferConstruction=true;
			auto* Trigger=World->SpawnActor<AProjectProject01LevelTransitionTrigger>(AProjectProject01LevelTransitionTrigger::StaticClass(),FTransform(FVector(100000,100000,100000)),Spawn);
			auto* Property=FindFProperty<FSoftObjectProperty>(Trigger->GetClass(),TEXT("DestinationLevel"));
			Property->SetPropertyValue_InContainer(Trigger,FSoftObjectPtr(FSoftObjectPath(TEXT("/Game/MyProject/Level/MultiplayTest1.MultiplayTest1"))));
			Trigger->FinishSpawning(FTransform(FVector(100000,100000,100000)));
			TestTrue(TEXT("Only the living survivor triggers departure"),Trigger->RequestTransition(Live));
			State->Stage=2; State->At=FPlatformTime::Seconds(); return false;
		}
		int32 Ready=0,Observers=0,Mannequins=0;
		for (const auto& Context:GEngine->GetWorldContexts())
		{
			auto* World=Context.World();
			if (!World || World->WorldType!=EWorldType::PIE || World->GetNetMode()!=NM_Client || !World->GetPackage()->GetName().Contains(TEXT("MultiplayTest1"))) continue;
			auto* PC=Cast<AMultiplayTestPlayerController>(World->GetFirstPlayerController());
			if (!PC || PC->GetMatchPhase()!=EMultiplayTestMatchPhase::InProgress) continue;
			if(auto* Loading=World->GetGameInstance()->GetSubsystem<UProjectLoadingScreenSubsystem>();Loading && Loading->IsLoading())continue;
			if (PC->GetSurvivorState()==EMultiplayTestSurvivorState::Eliminated)
			{
				auto* Target=Cast<APlayerCharacter>(PC->GetViewTarget());
				if (Target && !Target->IsGameOver() && !Target->IsHidden())
				{
					const FVector ObserverOffset=PC->PlayerCameraManager->GetCameraLocation()-Target->GetActorLocation();
					FMinimalViewInfo TargetCamera;Target->CalcCamera(0,TargetCamera);
					TestTrue(TEXT("Network spectator shares target first-person position, not a rear mount"),PC->PlayerCameraManager->GetCameraLocation().Equals(TargetCamera.Location,1.f));
					for(const auto& OtherContext:GEngine->GetWorldContexts())
					{
						auto* OtherWorld=OtherContext.World();if(!OtherWorld || OtherWorld->WorldType!=EWorldType::PIE || OtherWorld->GetNetMode()!=NM_Client)continue;
						auto* OwnerPC=OtherWorld->GetFirstPlayerController();APawn* OwnerPawn=OwnerPC?OwnerPC->GetPawn().Get():nullptr;
						if(!OwnerPawn || OwnerPawn->GetFName()!=Target->GetFName() || !OwnerPC->PlayerCameraManager)continue;
						AddInfo(FString::Printf(TEXT("Camera alignment: observer=%s owner=%s observerFOV=%.1f ownerFOV=%.1f"),*ObserverOffset.ToString(),
							*(OwnerPC->PlayerCameraManager->GetCameraLocation()-OwnerPawn->GetActorLocation()).ToString(),PC->PlayerCameraManager->GetFOVAngle(),OwnerPC->PlayerCameraManager->GetFOVAngle()));
					}
					const auto Body=Target->GetActorTransform();PC->SetControlRotation(FRotator(10,123,0));PC->PlayerCameraManager->UpdateCamera(.016f);
					TestTrue(TEXT("Network dead observer freely rotates view after travel"),PC->PlayerCameraManager->GetCameraRotation().Equals(FRotator(10,123,0),.1f));
					TestTrue(TEXT("Network observer cannot move or turn the target"),PC->IsMoveInputIgnored() && Target->GetActorTransform().Equals(Body));
					if(!State->bCameraRendered)
					{
						FVector Mount=FVector::ZeroVector;
						for(const int32 YawOffset:{0,90,180})
						{
							PC->SetControlRotation(FRotator(0,Target->GetActorRotation().Yaw+YawOffset,0));PC->PlayerCameraManager->UpdateCamera(.016f);
							if(YawOffset==0)Mount=PC->PlayerCameraManager->GetCameraLocation();
							else TestTrue(TEXT("Actual survivor BP does not move spectator mount when looking back/sideways"),PC->PlayerCameraManager->GetCameraLocation().Equals(Mount,.1f));
							TestTrue(TEXT("Actual network spectator view renders without hiding the target"),ProjectPlayTests::SaveSpectatorView(PC,FString::Printf(TEXT("BodyMount_%d"),YawOffset)));
						}
						State->bCameraRendered=true;
					}
					++Ready;++Observers;
				}
			}
			else if (PC->GetViewedMannequin() && PC->GetViewTarget()==PC->GetViewedMannequin()) { ++Ready; ++Mannequins; }
			else if (PC->GetPawn() && PC->GetViewTarget()==PC->GetPawn()) ++Ready;
		}
		if (Ready!=3) return false;
		TestEqual(TEXT("Dead survivor remains an observer after real network travel"),Observers,1);
		TestEqual(TEXT("Mannequin travels without operating a trigger"),Mannequins,1);
		AddInfo(TEXT("Three actual PIE clients passed initial and travel loading gates: survivor, dead free-look observer and mannequin."));
		for(const auto& Context:GEngine->GetWorldContexts())
		{
			auto* World=Context.World();if(!World || World->WorldType!=EWorldType::PIE || World->GetNetMode()==NM_Client || !World->GetMapName().Contains(TEXT("MultiplayTest1")))continue;
			APlayerCharacter* Live=nullptr;AMannequinAICharacter* Attacker=nullptr;
			for(TActorIterator<APlayerCharacter> It(World);It;++It)if(!It->IsGameOver())Live=*It;
			for(TActorIterator<AMannequinAICharacter> It(World);It;++It){Attacker=*It;break;}
			if(Live && Attacker)
			{State->Live=Live;State->Attacker=Attacker;State->Stage=3;State->At=FPlatformTime::Seconds();Live->SetRemainingDeathCountForGameMode(1);Live->HandleMannequinCatch(Attacker);return false;}
		}
		AddError(TEXT("No authoritative survivor available for network presentation validation"));ProjectPlayTests::EndSession(this,Cleanup);return true;
	}));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectSingleTitleReturnTest,"ProjectProject01.Editor.SinglePlayerTitleReturnLoading",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FProjectSingleTitleReturnTest::RunTest(const FString&)
{
	if(!GEditor || GEditor->IsPlaySessionInProgress()){AddError(TEXT("Stop the current PIE session first"));return false;}
	auto Request=UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.GlobalMapOverride=TEXT("/Game/MyProject/Level/LevelTest01");Request.GameModeOverride=nullptr;
	GEditor->RequestPlaySession(Request);GEditor->StartQueuedPlaySessionRequest();
	enum class EStage { Start, Save, Restore, Title };
	const double Deadline = FPlatformTime::Seconds() + 90;
	auto Stage = MakeShared<EStage>(EStage::Start);
	auto TestSave = MakeShared<TWeakObjectPtr<UProjectProject01SaveSubsystem>>();
	auto SavedWorld = MakeShared<TWeakObjectPtr<UWorld>>();
	auto ShutterSeed = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Deadline, Stage, TestSave, SavedWorld, ShutterSeed]()
	{
		constexpr int32 Slot = 1;
		const FName Probe(TEXT("AutomationCheckpointProbe"));
		auto End = [this, TestSave]()
		{
			if (auto* Save = TestSave->Get(); Save && !Save->bSaveInProgress && !Save->PendingLoad)
				TestTrue(TEXT("Remove isolated checkpoint fixture"), Save->DeleteSaveSlot(Slot));
			ProjectPlayTests::EndSession(this);
			return true;
		};
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Single-player checkpoint/title flow stalled at stage %d"), static_cast<int32>(*Stage)));
			return End();
		}
		for(const auto& Context:GEngine->GetWorldContexts())
		{
			auto* World=Context.World();if(!World || World->WorldType!=EWorldType::PIE || !World->HasBegunPlay())continue;
			auto* Loading=World->GetGameInstance()->GetSubsystem<UProjectLoadingScreenSubsystem>();
			auto* Save = World->GetGameInstance()->GetSubsystem<UProjectProject01SaveSubsystem>();
			if (!Loading || !Save) continue;
			const bool bSingleMap = World->GetMapName().Contains(TEXT("LevelTest01"));
			if (*Stage == EStage::Start && bSingleMap && World->GetTimeSeconds() > 1 && !Loading->IsLoading())
			{
				auto* PC = World->GetFirstPlayerController();
				auto* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
				if (!Player) continue;
				if (auto* Menu = CreateWidget<UProjectProject01SessionMenuWidget>(PC))
				{
					Menu->ConfigureForSession(false);
					Menu->AddToViewport(500);
					TestTrue(TEXT("Photo mode uses the paused single-player world"), UGameplayStatics::SetGamePaused(World, true));
					AActor* OriginalView = PC->GetViewTarget();
					if (auto* Enter = Menu->FindFunction(TEXT("HandlePhotoModeClicked"))) Menu->ProcessEvent(Enter, nullptr);
					TestTrue(TEXT("Photo mode selects a separate camera"), PC->GetViewTarget() != OriginalView &&
						IsValid(Cast<ACameraActor>(PC->GetViewTarget())));
					if (auto* Exit = Menu->FindFunction(TEXT("HandlePhotoExitClicked"))) Menu->ProcessEvent(Exit, nullptr);
					TestTrue(TEXT("Returning from photo mode restores view without resuming play"),
						PC->GetViewTarget() == OriginalView && UGameplayStatics::IsGamePaused(World));
					Menu->CloseMenu();
					TestFalse(TEXT("Leaving the single-player menu resumes play"), UGameplayStatics::IsGamePaused(World));
				}
				else AddError(TEXT("Could not create the single-player menu for photo verification"));
				Save->TestSlotNamespace = FGuid::NewGuid().ToString(EGuidFormats::Digits);
				*TestSave = Save;
				*SavedWorld = World;
				if (!TestTrue(TEXT("Start a new single-player game in an isolated slot"), Save->StartNewGameInSlot(Slot))) return End();
				*ShutterSeed = Save->GetSinglePlayerShutterSeed(World);
				TestTrue(TEXT("New game assigns a shutter seed"), *ShutterSeed > 0);
				TestEqual(TEXT("The seed stays stable within the session"), Save->GetSinglePlayerShutterSeed(World), *ShutterSeed);
				Save->SetProgressValue(Probe, 1);
				if (!TestTrue(TEXT("Request checkpoint write"), Save->SaveCheckpointToSlot(Player, Slot, Probe))) return End();
				*Stage = EStage::Save;
				return false;
			}
			if (*Stage == EStage::Save && !Save->bSaveInProgress)
			{
				if (!TestEqual(TEXT("Checkpoint exists on disk"), Save->GetSaveSlotInfo(Slot).CheckpointId, Probe)) return End();
				Save->SetProgressValue(Probe, 0);
				if (!TestTrue(TEXT("Request checkpoint load"), Save->LoadCheckpointFromSlot(Slot))) return End();
				TestEqual(TEXT("The saved seed is available before checkpoint restoration"), Save->GetSinglePlayerShutterSeed(World), *ShutterSeed);
				*Stage = EStage::Restore;
				return false;
			}
			if (*Stage == EStage::Restore && bSingleMap && World != SavedWorld->Get() && !Save->PendingLoad)
			{
				TestEqual(TEXT("Reloaded world applies saved progress"), Save->GetProgressValue(Probe), 1);
				TestEqual(TEXT("Continue preserves the original shutter seed"), Save->GetSinglePlayerShutterSeed(World), *ShutterSeed);
				if (!TestTrue(TEXT("Start a second game in the isolated slot"), Save->StartNewGameInSlot(Slot))) return End();
				TestTrue(TEXT("Starting again changes the shutter seed"), Save->GetSinglePlayerShutterSeed(World) != *ShutterSeed);
				Loading->BeginLoading(false);
				*Stage = EStage::Title;
				UGameplayStatics::OpenLevel(World, FName(TEXT("/Game/MyProject/Level/TitleLevel")), true);
				return false;
			}
			if (*Stage == EStage::Title && World->GetMapName().Contains(TEXT("TitleLevel")) && World->GetTimeSeconds() > .5)
			{
				TestFalse(TEXT("Title return never waits for a gameplay-camera ready notification"),Loading->IsLoading());
				TestNotNull(TEXT("Actual title controller is active after return"),Cast<AProjectProject01TitlePlayerController>(World->GetFirstPlayerController()));
				return End();
			}
		}
		return false;
	}));
	return true;
}
// 2026-12-23 network-quality check: fire shutter state replication under the process's -PktLag / -PktLoss. A PIE server and three
// clients play MultiplayTest. Only shutters the server finds net-relevant to a client are expected to be current on it (default
// NetDriver relevancy, shutters keep the 150 m cull distance), so every comparison is per relevant client:
//  1. at match start, every relevant shutter shows the server's layout state and direction;
//  2. the server lowers and raises working shutters; the test times when each relevant client's copy shows the new direction;
//  3. a client is moved next to a shutter it could not see and whose state it has wrong; the test times the catch-up.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectShutterReplicationTest,"ProjectProject01.Editor.ShutterReplication",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FProjectShutterReplicationTest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) { AddError(TEXT("Stop the current PIE session first")); return false; }
	auto* VoiceDefaults=GetMutableDefault<UProjectProject01VoiceChatSubsystem>();
	auto* VoiceEnabled=FindFProperty<FBoolProperty>(VoiceDefaults->GetClass(),TEXT("bEnableSurvivorProximityVoice"));
	const bool PreviousVoice=VoiceEnabled->GetPropertyValue_InContainer(VoiceDefaults);
	VoiceEnabled->SetPropertyValue_InContainer(VoiceDefaults,false);
	const TFunction<void()> Cleanup=[VoiceDefaults,VoiceEnabled,PreviousVoice]() { VoiceEnabled->SetPropertyValue_InContainer(VoiceDefaults,PreviousVoice); };
	// Same known map diagnostic as ThreeClientTravel (one map here); nothing else is suppressed.
	AddExpectedMessage(TEXT("No multiplayer escape TriggerBox is tagged ProjectProject01Escape"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0);
	auto Request=UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.EditorPlaySettings->SetPlayNetMode(PIE_Client); Request.EditorPlaySettings->SetPlayNumberOfClients(3);
	Request.EditorPlaySettings->SetServerPort(18379);
	Request.GlobalMapOverride=TEXT("/Game/MyProject/Level/MultiplayTest");
	Request.GameModeOverride=AMultiplayTestGameMode::StaticClass();
	GEditor->RequestPlaySession(Request); GEditor->StartQueuedPlaySessionRequest();
	struct FPair { TWeakObjectPtr<AFireShutterActor> Server, Copy; TWeakObjectPtr<APlayerController> Viewer; int32 Client=0; };
	struct FState
	{
		int32 Stage=0, Toggles=0, Missing=0, Late=0, CatchUps=0, CatchUpMissing=0, CatchUpNotRelevant=0;
		double At=0, MatchSeenAt=0;
		TArray<TWeakObjectPtr<AFireShutterActor>> Working;
		TArray<FPair> Watch;   // relevant clients of the shutter being toggled, or the moved client
		TArray<double> Seen;
		TSet<FString> UsedCatchUp;
	};
	const auto State=MakeShared<FState>();
	const double Deadline=FPlatformTime::Seconds()+170;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,State,Deadline,Cleanup]()
	{
		FState& S=State.Get();
		if (FPlatformTime::Seconds()>Deadline)
		{ AddError(FString::Printf(TEXT("Shutter replication timed out at stage %d"),S.Stage)); ProjectPlayTests::EndSession(this,Cleanup); return true; }
		UWorld* Server=nullptr; TArray<UWorld*> Clients;
		for (const auto& Context:GEngine->GetWorldContexts())
		{
			auto* World=Context.World(); if (!World || World->WorldType!=EWorldType::PIE) continue;
			if (World->GetNetMode()==NM_Client) Clients.Add(World); else Server=World;
		}
		auto* Mode=Server ? Server->GetAuthGameMode<AMultiplayTestGameMode>() : nullptr;
		if (!Mode || Clients.Num()<3) return false;
		// Server-side controller of each client world, matched by player id.
		TArray<APlayerController*> Viewers;
		for (UWorld* Client:Clients)
		{
			APlayerController* Local=Client->GetFirstPlayerController(); APlayerController* Match=nullptr;
			if (Local && Local->PlayerState)
				for (FConstPlayerControllerIterator It=Server->GetPlayerControllerIterator();It;++It)
					if (It->Get() && It->Get()->PlayerState && It->Get()->PlayerState->GetPlayerId()==Local->PlayerState->GetPlayerId()) Match=It->Get();
			Viewers.Add(Match);
		}
		if (Viewers.Contains(nullptr)) return false;
		const auto CopyOf=[](UWorld* World,const AFireShutterActor& Original)->AFireShutterActor*
		{
			for (TActorIterator<AFireShutterActor> It(World);It;++It)
				if (FVector::DistSquared(It->GetActorLocation(),Original.GetActorLocation())<25.0) return *It;
			return nullptr;
		};
		// Relevant as the NetDriver decides it: the client has the shutter's level visible, and the shutter is relevant from the
		// server-side player view point (FNetViewer), not from the view target. 12-23 diagnostics: the mannequin player's view point
		// was 161-173 m from shutters whose viewed mannequin body was 137-150 m away, so those shutters were (rightly) not sent.
		const auto LevelVisible=[](const AFireShutterActor& Shutter,const APlayerController& Viewer)
		{ return Viewer.NetConnection && Viewer.NetConnection->ClientHasInitializedLevel(Shutter.GetLevel()); };
		const auto Relevant=[&LevelVisible](const AFireShutterActor& Shutter,const APlayerController& Viewer)
		{
			const AActor* Target=Viewer.GetViewTarget() ? Viewer.GetViewTarget() : Viewer.GetPawn();
			FVector ViewPoint; FRotator ViewRotation; Viewer.GetPlayerViewPoint(ViewPoint,ViewRotation);
			return Target && LevelVisible(Shutter,Viewer) && Shutter.IsNetRelevantFor(&Viewer,Target,ViewPoint);
		};
		const auto Same=[](const AFireShutterActor* Copy,const AFireShutterActor& Original)
		{ return Copy && Copy->GetLayoutState()==Original.GetLayoutState() && Copy->IsHeadingDown()==Original.IsHeadingDown(); };
		// Relevant pairs that differ / relevant pairs / pairs not relevant / of those, how many differ.
		const auto Audit=[&]()
		{
			int32 Bad=0,Rel=0,Far=0,FarBad=0;
			for (TActorIterator<AFireShutterActor> It(Server);It;++It)
				for (int32 C=0;C<Clients.Num();++C)
				{
					const bool bSame=Same(CopyOf(Clients[C],**It),**It);
					if (Relevant(**It,*Viewers[C])) { ++Rel; Bad+=!bSame; } else { ++Far; FarBad+=!bSame; }
				}
			return FIntVector4(Bad,Rel,Far,FarBad);
		};
		// 12-24 (fix: shutters are also relevant to the mannequin player by its viewed body): shutters whose level the mannequin
		// player's client has loaded, within the cull distance of its viewed body but beyond it from its view point, and how many of
		// them differ on that client. The rule does not use IsNetRelevantFor, so the same count runs on builds with and without the fix.
		const auto BodyOnlyAudit=[&]()
		{
			int32 Pairs=0,Bad=0,Mannequins=0;
			for (int32 C=0;C<Clients.Num();++C)
			{
				const auto* Role=Cast<AMultiplayTestPlayerController>(Viewers[C]);
				const AActor* Body=Role ? Role->GetViewedMannequin() : nullptr;
				if (!Body) continue;
				++Mannequins;
				FVector ViewPoint; FRotator ViewRotation; Viewers[C]->GetPlayerViewPoint(ViewPoint,ViewRotation);
				for (TActorIterator<AFireShutterActor> It(Server);It;++It)
				{
					const double Cull=It->GetNetCullDistanceSquared();
					if (!LevelVisible(**It,*Viewers[C]) || FVector::DistSquared(Body->GetActorLocation(),It->GetActorLocation())>Cull
						|| FVector::DistSquared(ViewPoint,It->GetActorLocation())<=Cull) continue;
					++Pairs; Bad+=!Same(CopyOf(Clients[C],**It),**It);
				}
			}
			return FIntVector(Pairs,Bad,Mannequins);
		};
		// Diagnostics for relevant pairs that differ (12-23: 8 or 14 such pairs in three of eight runs, also without lag).
		const auto ListMismatches=[&](const TCHAR* When)
		{
			int32 Listed=0;
			for (TActorIterator<AFireShutterActor> It(Server);It && Listed<20;++It)
				for (int32 C=0;C<Clients.Num() && Listed<20;++C)
				{
					const AFireShutterActor* Copy=CopyOf(Clients[C],**It);
					if (!Relevant(**It,*Viewers[C]) || Same(Copy,**It)) continue; // listed: relevant by distance and level, still differs
					int32 Stacked=0; for (TActorIterator<AFireShutterActor> O(Server);O;++O) Stacked+=FVector::DistSquared(O->GetActorLocation(),It->GetActorLocation())<25.0;
					const AActor* Target=Viewers[C]->GetViewTarget();
					const auto* Role=Cast<AMultiplayTestPlayerController>(Viewers[C]);
					const bool bChannel=Viewers[C]->NetConnection && Viewers[C]->NetConnection->FindActorChannelRef(*It)!=nullptr;
					// The NetDriver's viewer location is the server-side player view point, not the view target's location.
					FVector ViewPoint; FRotator ViewRotation; Viewers[C]->GetPlayerViewPoint(ViewPoint,ViewRotation);
					const bool bRelevantFromViewPoint=It->IsNetRelevantFor(Viewers[C],Target ? Target : Viewers[C],ViewPoint);
					AddInfo(FString::Printf(TEXT("[ShutterRepl] %s Mismatch Shutter=%s Client=%d Role=%s Channel=%d ViewPointM=%.0f RelevantFromViewPoint=%d Server=%d/%d Copy=%s %d/%d SameSpot=%d Dormancy=%d DistanceM=%.0f"),When,*It->GetName(),C+1,
						Role && Role->GetViewedMannequin() ? TEXT("Mannequin") : TEXT("Survivor"),int32(bChannel),FVector::Dist(ViewPoint,It->GetActorLocation())/100.0,int32(bRelevantFromViewPoint),
						int32(It->GetLayoutState()),int32(It->IsHeadingDown()),Copy ? *Copy->GetName() : TEXT("none"),Copy ? int32(Copy->GetLayoutState()) : -1,Copy ? int32(Copy->IsHeadingDown()) : -1,
						Stacked,int32(It->NetDormancy),Target ? FVector::Dist(Target->GetActorLocation(),It->GetActorLocation())/100.0 : -1.0));
					++Listed;
				}
		};
		const double Now=FPlatformTime::Seconds();
		switch (S.Stage)
		{
		case 0:
		{
			if (!Mode->IsAuthoritativeMatchInProgress()) return false;
			if (S.MatchSeenAt==0) { S.MatchSeenAt=Now; return false; }
			if (Now-S.MatchSeenAt<4.0) return false; // let the initial layout and motion reach every client
			const FIntVector4 A=Audit();
			AddInfo(FString::Printf(TEXT("[ShutterRepl] Initial RelevantMismatches=%d RelevantPairs=%d FarPairs=%d FarMismatches=%d"),A.X,A.Y,A.Z,A.W));
			TestEqual(TEXT("Every client shows the server's layout and direction for every shutter relevant to it"),A.X,0);
			if (A.X>0) ListMismatches(TEXT("Initial"));
			{ const FIntVector B=BodyOnlyAudit(); AddInfo(FString::Printf(TEXT("[ShutterRepl] BodyOnly When=Initial MannequinClients=%d Pairs=%d Mismatches=%d"),B.Z,B.X,B.Y)); }
			for (TActorIterator<AFireShutterActor> It(Server);It && S.Working.Num()<6;++It)
			{
				if (It->GetLayoutState()!=EProjectShutterLayoutState::Operable) continue;
				int32 Rel=0; for (APlayerController* V:Viewers) Rel+=Relevant(**It,*V);
				if (Rel>0) S.Working.Add(*It);
			}
			AddInfo(FString::Printf(TEXT("[ShutterRepl] WorkingShuttersRelevantToSomeClient=%d"),S.Working.Num()));
			if (!TestTrue(TEXT("At least three working shutters are relevant to a client"),S.Working.Num()>=3)) { ProjectPlayTests::EndSession(this,Cleanup); return true; }
			S.Stage=1;
			return false;
		}
		case 1: // toggle the next working shutter and watch its relevant clients
		{
			if (S.At>0 && Now-S.At<1.5) return false;
			if (S.Toggles>=S.Working.Num()*2) { S.Stage=3; S.At=0; return false; }
			AFireShutterActor* Shutter=S.Working[S.Toggles%S.Working.Num()].Get();
			if (!Shutter || !Shutter->ToggleByServer()) { AddError(TEXT("A working shutter refused the server toggle")); ProjectPlayTests::EndSession(this,Cleanup); return true; }
			S.Watch.Reset();
			for (int32 C=0;C<Clients.Num();++C)
				if (Relevant(*Shutter,*Viewers[C])) S.Watch.Add({Shutter,CopyOf(Clients[C],*Shutter),Viewers[C],C});
			S.Seen.Init(-1.0,S.Watch.Num()); S.At=Now; S.Stage=2;
			return false;
		}
		case 2:
		{
			bool bAll=true;
			for (int32 W=0;W<S.Watch.Num();++W)
			{
				const FPair& P=S.Watch[W];
				if (S.Seen[W]<0 && P.Server.IsValid() && Same(P.Copy.Get(),*P.Server)) S.Seen[W]=(Now-S.At)*1000.0;
				bAll&=S.Seen[W]>=0;
			}
			if (!bAll && Now-S.At<5.0) return false;
			FString Times;
			for (int32 W=0;W<S.Watch.Num();++W) { Times+=FString::Printf(TEXT(" C%d=%.1f"),S.Watch[W].Client+1,S.Seen[W]); if (S.Seen[W]<0) ++S.Missing; else if (S.Seen[W]>1000.0) ++S.Late; }
			const FPair* First=S.Watch.IsEmpty() ? nullptr : &S.Watch[0];
			AddInfo(FString::Printf(TEXT("[ShutterRepl] Toggle=%d Shutter=%s Dir=%s RelevantClients=%d Ms:%s"),S.Toggles,
				First && First->Server.IsValid() ? *First->Server->GetName() : TEXT("?"),First && First->Server.IsValid() && First->Server->IsHeadingDown() ? TEXT("Down") : TEXT("Up"),
				S.Watch.Num(),*Times));
			++S.Toggles; S.At=Now; S.Stage=1;
			return false;
		}
		case 3: // move a client next to a shutter it could not see and has wrong, and time the catch-up
		{
			if (S.At>0) return false;
			if (S.CatchUps>=3) { S.Stage=5; S.At=Now; return false; }
			for (TActorIterator<AFireShutterActor> It(Server);It && S.At==0;++It)
				for (int32 C=0;C<Clients.Num() && S.At==0;++C)
				{
					APawn* Pawn=Viewers[C]->GetPawn();
					AFireShutterActor* Copy=CopyOf(Clients[C],**It);
					const FString Key=FString::Printf(TEXT("%s/%d"),*It->GetName(),C);
					if (!Pawn || !Copy || S.UsedCatchUp.Contains(Key) || Relevant(**It,*Viewers[C]) || Same(Copy,**It)) continue;
					const FVector Near=It->GetActorLocation()+It->GetActorForwardVector().GetSafeNormal2D()*300.0+FVector(0,0,100);
					if (!Pawn->TeleportTo(Near,Pawn->GetActorRotation(),false,true)) continue;
					S.UsedCatchUp.Add(Key); S.Watch.Reset(); S.Watch.Add({*It,Copy,Viewers[C],C}); S.Seen.Init(-1.0,1); S.At=Now; S.Stage=4;
				}
			if (S.At==0) { AddInfo(FString::Printf(TEXT("[ShutterRepl] CatchUpCandidates=none after %d"),S.CatchUps)); S.Stage=5; S.At=Now; }
			return false;
		}
		case 4:
		{
			const FPair& P=S.Watch[0];
			if (S.Seen[0]<0 && P.Server.IsValid() && Same(P.Copy.Get(),*P.Server)) S.Seen[0]=(Now-S.At)*1000.0;
			if (S.Seen[0]<0 && Now-S.At<8.0) return false;
			// A move that did not make the shutter relevant (12-23 probe: one of three) is not a replication miss; count it apart.
			const int32 bRelevantNow=P.Server.IsValid() && P.Viewer.IsValid() ? int32(Relevant(*P.Server,*P.Viewer)) : -1;
			if (S.Seen[0]<0) { if (bRelevantNow==1) ++S.CatchUpMissing; else ++S.CatchUpNotRelevant; }
			AddInfo(FString::Printf(TEXT("[ShutterRepl] CatchUp=%d Shutter=%s Client=%d RelevantAfterMove=%d Ms=%.1f"),S.CatchUps,
				P.Server.IsValid() ? *P.Server->GetName() : TEXT("?"),P.Client+1,bRelevantNow,S.Seen[0]));
			++S.CatchUps; S.At=0; S.Stage=3;
			return false;
		}
		default:
		{
			if (Now-S.At<3.0) return false;
			const FIntVector4 A=Audit();
			AddInfo(FString::Printf(TEXT("[ShutterRepl] Done Toggles=%d NotSeenIn5s=%d Over1s=%d CatchUps=%d CatchUpNotSeenIn8s=%d MoveNotRelevant=%d FinalRelevantMismatches=%d RelevantPairs=%d FarPairs=%d FarMismatches=%d"),
				S.Toggles,S.Missing,S.Late,S.CatchUps,S.CatchUpMissing,S.CatchUpNotRelevant,A.X,A.Y,A.Z,A.W));
			TestEqual(TEXT("Every relevant client saw every server toggle within 5 s"),S.Missing,0);
			TestEqual(TEXT("A client brought within relevance of a shutter caught up within 8 s"),S.CatchUpMissing,0);
			TestEqual(TEXT("Every client ends with the server's state for every shutter relevant to it"),A.X,0);
			if (A.X>0) ListMismatches(TEXT("Final"));
			{ const FIntVector B=BodyOnlyAudit(); AddInfo(FString::Printf(TEXT("[ShutterRepl] BodyOnly When=Final MannequinClients=%d Pairs=%d Mismatches=%d"),B.Z,B.X,B.Y)); }
			ProjectPlayTests::EndSession(this,Cleanup);
			return true;
		}
		}
	}));
	return true;
}
#endif
