#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/Tasks/BTTask_BlackboardBase.h"
#include "BTTask_ClearCombinedPendingMove.generated.h"

UCLASS()
class PROJECTPROJECT01_API UBTTask_ClearCombinedPendingMove : public UBTTask_BlackboardBase
{
	GENERATED_BODY()
	
public:
	// 에디터에 표시할 이름과 선택 가능한 Blackboard 키 타입을 설정한다.
	UBTTask_ClearCombinedPendingMove();
	
protected:
	// 도착했거나 이동에 실패한 고정 이동 목표를 비운다.
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};