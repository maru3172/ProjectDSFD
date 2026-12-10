#include "BTTask_CompleteCombinedInvestigation.h"

#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"

namespace
{
	// 현재 조사 이동에 사용 중인 목적지 키다.
	const FName ActiveInvestigationKey(TEXT("InvestigateLocation"));
	
	// 마지막으로 처리한 조사 목적지를 저장하는 키다.
	const FName CompletedInvestigationKey(TEXT("HandledInvestigationLocation"));
}

UBTTask_CompleteCombinedInvestigation::UBTTask_CompleteCombinedInvestigation()
{
	NodeName = TEXT("Complete Combined Investigation");
}

EBTNodeResult::Type UBTTask_CompleteCombinedInvestigation::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	// 활성 조사 목표와 처리 기록을 담은 현재 마네킹 Blackboard 이다.
	UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
	
	if (!IsValid(Blackboard) || !Blackboard->IsVectorValueSet(ActiveInvestigationKey))
	{
		return EBTNodeResult::Failed;
	}
	
	Blackboard->SetValueAsVector(CompletedInvestigationKey, Blackboard->GetValueAsVector(ActiveInvestigationKey));
	Blackboard->ClearValue(ActiveInvestigationKey);
	
	return EBTNodeResult::Succeeded;
}
