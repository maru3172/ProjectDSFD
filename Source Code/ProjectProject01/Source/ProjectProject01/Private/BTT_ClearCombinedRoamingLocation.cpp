// Fill out your copyright notice in the Description page of Project Settings.


#include "BTT_ClearCombinedRoamingLocation.h"

#include "BehaviorTree/BlackboardComponent.h"

UBTTask_ClearCombinedRoamingLocation::UBTTask_ClearCombinedRoamingLocation()
{
	NodeName = TEXT("Complete Roaming Task");
}

EBTNodeResult::Type UBTTask_ClearCombinedRoamingLocation::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
	if (!IsValid(Blackboard))
	{
		return EBTNodeResult::Failed;
	}

	// 배회 종료를 위해 RoamingLocation 을 지운다.
	Blackboard->ClearValue(TEXT("RoamingLocation"));

	return EBTNodeResult::Succeeded;
}
