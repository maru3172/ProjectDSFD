// File: Source/ProjectProject01/Public/ProjectEngineDefaultMannequinController.h
// Target: ProjectDFSDEditor / ProjectDFSD Development Win64
// 2026-12-23 comparison baseline: a mannequin controller built only from engine parts, so the chain chase (TwoStage) can be compared
// with the engine's own behaviour instead of the project's older mannequin AI (which freezes when seen, freezes beyond 15 m and
// switches chase/roam by 5 m / 10 m / 15 m rings). Used by the comparison simulation as Chase.Engine; no game map uses it.
//  - Sees with the engine AIPerception sight sense at its BaseGame.ini defaults (30 m, lose at 35 m, 90 degree half angle).
//    The only setting changed: neutrals are detected, because this project has no team setup and the player is neutral.
//  - Chases a seen player with the engine MoveToActor (navmesh path, A*); after losing sight, walks to where it last saw them.
//  - Otherwise roams: engine random reachable point within 20 m, MoveToLocation, a short pause, repeat.
//  - No freezing when seen, no distance rings, no shared information between mannequins.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "ProjectEngineDefaultMannequinController.generated.h"

class UAIPerceptionComponent;
class UAISenseConfig_Sight;

UCLASS()
class PROJECTPROJECT01_API AProjectEngineDefaultMannequinController : public AAIController
{
	GENERATED_BODY()

public:
	AProjectEngineDefaultMannequinController();
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	UPROPERTY(VisibleAnywhere, Category = "AI")
	TObjectPtr<UAISenseConfig_Sight> Sight;

	/** Roam radius around the mannequin for the engine random reachable point. */
	UPROPERTY(EditAnywhere, Category = "AI", meta = (Units = "cm"))
	float RoamRadius = 2000.0f;

	/** Pause after reaching a roam point. */
	UPROPERTY(EditAnywhere, Category = "AI", meta = (Units = "s"))
	float RoamPause = 1.0f;

private:
	TWeakObjectPtr<AActor> ChaseTarget;
	double NextRoamAt = 0.0;
};
