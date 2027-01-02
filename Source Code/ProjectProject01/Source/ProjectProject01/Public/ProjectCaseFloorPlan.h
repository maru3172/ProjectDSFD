#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "ProjectCaseFloorPlan.generated.h"

/** The store's floor plan, half burnt and taped into the file. A picture only: it never takes input and says nothing a player needs. */
UCLASS()
class PROJECTPROJECT01_API UProjectCaseFloorPlan final : public UWidget
{
	GENERATED_BODY()
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
