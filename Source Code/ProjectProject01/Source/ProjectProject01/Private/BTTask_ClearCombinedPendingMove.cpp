#include "BTTask_ClearCombinedPendingMove.h"

#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"

UBTTask_ClearCombinedPendingMove::UBTTask_ClearCombinedPendingMove()
{
	NodeName = TEXT("Clear Combined Pending Move");
	BlackboardKey.AddVectorFilter(
		this, GET_MEMBER_NAME_CHECKED(UBTTask_ClearCombinedPendingMove, BlackboardKey));
}

EBTNodeResult::Type UBTTask_ClearCombinedPendingMove::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	// 현재 마네킹의 고정 이동 목표가 들어 있는 Blackboard 다.
	UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
	
	// BT 에서 이 테스크가 지우도록 지정한 Vector 키다.
	const FName PendingLocationKey = GetSelectedBlackboardKey();
	
	if (!IsValid(Blackboard) || PendingLocationKey.IsNone())
	{
		return EBTNodeResult::Failed;
	}
	
	Blackboard->ClearValue(PendingLocationKey);
	
	return EBTNodeResult::Succeeded;
}