#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "ProjectCaseKeyTable.generated.h"

/**
 * The manual's control table: what to press as key caps, what it does beside them. It reads the same lines the plain text uses
 * ("KEY : action | KEY : action"), so rebound keys and pad buttons show up here without a second list.
 */
UCLASS()
class PROJECTPROJECT01_API UProjectCaseKeyTable final : public UWidget
{
	GENERATED_BODY()
public:
	struct FEntry { TArray<FString> Keys; FString Action; TArray<FString> Notes; };
	static TArray<FEntry> Parse(const FString& Lines);
	void SetKeys(const FString& Lines);
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	void Fill();
	FString Source;
	TSharedPtr<class SBox> Host;
};
