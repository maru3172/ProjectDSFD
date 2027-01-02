#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "ProjectCaseReport.generated.h"

/** What a closing report says. The stamp names the outcome in words; colour and the crossed-out line only support it. */
struct FProjectCaseReportData
{
	FString Headline, Summary, Stamp;
	bool bGood = false, bStruck = false;
	TArray<FString> Columns;
	TArray<TArray<FString>> Rows;
	bool operator==(const FProjectCaseReportData& Other) const
	{
		return Headline == Other.Headline && Summary == Other.Summary && Stamp == Other.Stamp && bGood == Other.bGood && bStruck == Other.bStruck && Columns == Other.Columns && Rows == Other.Rows;
	}
};

namespace ProjectCaseReport
{
	/** "2분 08초", "45초", or a dash when it never happened. */
	PROJECTPROJECT01_API FString Clock(double Seconds);
}

/** The report at the end of a match: outcome and stamp first, the record below as a ruled table on a burnt sheet. */
UCLASS()
class PROJECTPROJECT01_API UProjectCaseReport final : public UWidget
{
	GENERATED_BODY()
public:
	void SetReport(const FProjectCaseReportData& InData);
	const FProjectCaseReportData& GetReport() const { return Data; }
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	void Fill();
	FProjectCaseReportData Data;
	TSharedPtr<class SBox> Host;
};
