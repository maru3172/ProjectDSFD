// File: Source/ProjectProject01/Private/ProjectSingleFloorTransitionTest.cpp
// Target: ProjectDFSD Development Win64
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HelperRearGuardCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "MannequinAICharacter.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MultiplayTestGameMode.h"
#include "NavigationSystem.h"
#include "PlayerCharacter.h"
#include "ProjectProject01LevelTransitionTrigger.h"
#include "UObject/UnrealType.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectSingleFloorTransitionTest, "ProjectProject01.SinglePlayer.FloorTransition",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

void FProjectSingleFloorTransitionTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ProjectSingleFloorTransition")))
	{
		Names.Add(TEXT("TransientTrigger"));
		Parameters.Add(TEXT("TransientTrigger"));
	}
}

bool FProjectSingleFloorTransitionTest::RunTest(const FString&)
{
	struct FState
	{
		TWeakObjectPtr<UWorld> Source;
		double TravelStarted = 0;
	};
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 90.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline]()
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Single-floor fixture expired after travel started=%d"), State->TravelStarted > 0.0));
			return true;
		}
		UWorld* World = GEngine ? GEngine->GetCurrentPlayWorld() : nullptr;
		if (!World || !World->HasBegunPlay() || World->GetNetMode() != NM_Standalone ||
			World->GetAuthGameMode<AMultiplayTestGameMode>()) return false;
		APlayerController* PC = World->GetFirstPlayerController();
		APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!Player) return false;
		const FString Map = World->GetMapName();
		if (State->TravelStarted > 0.0 &&
			(World == State->Source.Get() || !Map.EndsWith(TEXT("LevelTest02")) || PC->IsMoveInputIgnored() || PC->IsLookInputIgnored()))
		{
			return false;
		}
		if (State->TravelStarted == 0.0 && !Map.EndsWith(TEXT("LevelTest01"))) return false;

		int32 Total = 0, Controlled = 0, Running = 0, Partners = 0;
		for (TActorIterator<AMannequinAICharacter> It(World); It; ++It)
		{
			++Total;
			if (const auto* AI = Cast<AAIController>(It->GetController()))
			{
				++Controlled;
				if (const auto* Brain = AI->GetBrainComponent(); Brain && Brain->IsRunning()) ++Running;
			}
		}
		for (TActorIterator<AHelperRearGuardCharacter> It(World); It; ++It) if (It->GetController()) ++Partners;
		if (World->GetTimeSeconds() < 2.0 || Controlled == 0 ||
			UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(World)) return false;

		AddInfo(FString::Printf(TEXT("[SingleFloorTransition] Map=%s Standalone=1 PlayerZ=%.1f Total=%d Controlled=%d Running=%d Partners=%d"),
			*Map, Player->GetActorLocation().Z, Total, Controlled, Running, Partners));
		if (State->TravelStarted > 0.0)
		{
			AddInfo(FString::Printf(TEXT("[SingleFloorTransition] Request to player-and-AI ready %.3fms"),
				(FPlatformTime::Seconds() - State->TravelStarted) * 1000.0));
			return true;
		}
		auto* Destination = FindFProperty<FSoftObjectProperty>(AProjectProject01LevelTransitionTrigger::StaticClass(), TEXT("DestinationLevel"));
		if (!TestNotNull(TEXT("Transition destination property"), Destination)) return true;
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags |= RF_Transient;
		Spawn.bDeferConstruction = true;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector Location = Player->GetActorLocation() + FVector(0, 0, 1000);
		auto* Trigger = World->SpawnActor<AProjectProject01LevelTransitionTrigger>(Location, FRotator::ZeroRotator, Spawn);
		if (!TestNotNull(TEXT("Transient single-player floor trigger"), Trigger)) return true;
		Destination->SetPropertyValue_InContainer(Trigger, FSoftObjectPtr(FSoftObjectPath(TEXT("/Game/MyProject/Level/LevelTest02.LevelTest02"))));
		Trigger->FinishSpawning(FTransform(FRotator::ZeroRotator, Location));
		State->Source = World;
		State->TravelStarted = FPlatformTime::Seconds();
		if (!TestTrue(TEXT("Real standalone transition accepts the local survivor"), Trigger->RequestTransition(Player))) return true;
		return false;
	}));
	return true;
}
#endif
