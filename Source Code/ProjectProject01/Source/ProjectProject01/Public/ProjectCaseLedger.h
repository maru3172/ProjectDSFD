#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "ProjectCaseLedger.generated.h"

/** A list printed on continuous paper: sprocket holes down both sides, pale bands, columns in line. Lines are "a | b | c", the first one is the head. */
UCLASS()
class PROJECTPROJECT01_API UProjectCaseLedger final : public UWidget
{
	GENERATED_BODY()
public:
	void SetLines(const FString& Lines);
	static TArray<TArray<FString>> Parse(const FString& Lines);
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	void Fill();
	FString Source;
	TSharedPtr<class SBox> Host;
};
