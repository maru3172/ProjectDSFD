// File: Source/ProjectProject01/Private/ProjectEngineDefaultMannequinController.cpp
// Target: ProjectDFSDEditor / ProjectDFSD Development Win64
// Engine-parts-only mannequin controller for the comparison simulation (Chase.Engine), see the header for what it does and does not do.
#include "ProjectEngineDefaultMannequinController.h"

#include "Engine/World.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "PlayerCharacter.h"

AProjectEngineDefaultMannequinController::AProjectEngineDefaultMannequinController()
{
	PrimaryActorTick.bCanEverTick = true;
	UAIPerceptionComponent* SightPerception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("Perception"));
	SetPerceptionComponent(*SightPerception);
	// Sight radius, lose radius and angle come from the engine's BaseGame.ini defaults (30 m, 35 m, 90 degrees).
	Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
	// The only change: this project sets no teams, so the player is neutral and the default (enemies only) would never see it.
	Sight->DetectionByAffiliation.bDetectNeutrals = true;
	SightPerception->ConfigureSense(*Sight);
	SightPerception->SetDominantSense(Sight->GetSenseImplementation());
}

void AProjectEngineDefaultMannequinController::BeginPlay()
{
	Super::BeginPlay();
	if (UAIPerceptionComponent* SightPerception = GetPerceptionComponent())
		SightPerception->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &AProjectEngineDefaultMannequinController::HandleTargetPerceptionUpdated);
}

void AProjectEngineDefaultMannequinController::HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!Cast<APlayerCharacter>(Actor)) return;
	if (Stimulus.WasSuccessfullySensed())
	{
		// Seen: follow the player along the engine navmesh path (MoveToActor keeps re-pathing to the moving goal).
		ChaseTarget = Actor;
		MoveToActor(Actor, 50.0f);
	}
	else if (ChaseTarget.Get() == Actor)
	{
		// Lost: walk to where it was last seen, then roam again.
		ChaseTarget.Reset();
		MoveToLocation(Stimulus.StimulusLocation, 50.0f);
	}
}

void AProjectEngineDefaultMannequinController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	if (const UWorld* World = GetWorld()) NextRoamAt = World->GetTimeSeconds() + RoamPause;
}

void AProjectEngineDefaultMannequinController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APawn* Body = GetPawn();
	UWorld* World = GetWorld();
	if (!Body || !World || GetMoveStatus() != EPathFollowingStatus::Idle) return;
	// Still seeing the player but the move ended (reached it, or the path broke): follow again.
	if (AActor* Target = ChaseTarget.Get())
	{
		MoveToActor(Target, 50.0f);
		return;
	}
	if (World->GetTimeSeconds() < NextRoamAt) return;
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	FNavLocation Point;
	if (Navigation && Navigation->GetRandomReachablePointInRadius(Body->GetActorLocation(), RoamRadius, Point))
		MoveToLocation(Point.Location);
	NextRoamAt = World->GetTimeSeconds() + RoamPause;
}
