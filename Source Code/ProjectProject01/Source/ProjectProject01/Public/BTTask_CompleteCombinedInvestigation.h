#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BTTask_CompleteCombinedInvestigation.generated.h"

UCLASS()
class PROJECTPROJECT01_API UBTTask_CompleteCombinedInvestigation : public UBTTaskNode
{
	GENERATED_BODY()

public:
	// Behavior Tree 에디터에 표시할 태스크 이름을 설정한다.
	UBTTask_CompleteCombinedInvestigation();
	
protected:
	// 현재 조사 위치를 처리한 것으로 기록하고 활성 목적지를 지운다.
	virtual EBTNodeResult::Type ExecuteTask(
		UBehaviorTreeComponent& OwnerComp, 
		uint8* NodeMemory);
};