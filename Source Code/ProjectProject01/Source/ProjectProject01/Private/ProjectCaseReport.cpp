#include "ProjectCaseReport.h"

#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

FString ProjectCaseReport::Clock(const double Seconds)
{
	if (Seconds <= 0) return TEXT("—");
	const int32 Whole = FMath::RoundToInt32(Seconds);
	return Whole < 60 ? FString::Printf(TEXT("%d초"), Whole) : FString::Printf(TEXT("%d분 %02d초"), Whole / 60, Whole % 60);
}

void UProjectCaseReport::SetReport(const FProjectCaseReportData& InData)
{
	if (Data == InData) return; // Results are refreshed while the server confirms them; the same report is not built again.
	Data = InData;
	Fill();
}

TSharedRef<SWidget> UProjectCaseReport::RebuildWidget()
{
	SAssignNew(Host, SBox).WidthOverride(900);
	Fill();
	return Host.ToSharedRef();
}

void UProjectCaseReport::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Host.Reset();
}

void UProjectCaseReport::Fill()
{
	if (!Host) return;
	const auto Words = [](const FString& Text, const TCHAR* Face, const int32 Size, const FLinearColor& Colour)
	{ return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle(Face, Size)).ColorAndOpacity(Colour).AutoWrapText(true); };
	const auto Rule = [](const float Shade) { return SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).BorderBackgroundColor(FLinearColor(Shade, Shade, Shade, .8f))]; };

	const TSharedRef<SVerticalBox> Table = SNew(SVerticalBox);
	// Names and roles need less room than the record itself.
	const TArray<float> Widths = Data.Columns.Num() == 4 ? TArray<float>{.24f, .14f, .16f, .46f} : TArray<float>{.30f, .70f};
	auto AddRow = [&](const TArray<FString>& Cells, const bool bHead)
	{
		const TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Index = 0; Index < Cells.Num() && Widths.IsValidIndex(Index); ++Index)
			Line->AddSlot().FillWidth(Widths[Index]).Padding(0, bHead ? 4 : 9, 14, bHead ? 4 : 9)
				[Words(Cells[Index], !bHead && Index == 0 ? TEXT("Bold") : TEXT("Regular"), bHead ? 14 : 19, bHead ? ProjectDFSDUI::Muted() : ProjectDFSDUI::Text())];
		Table->AddSlot().AutoHeight()[Line];
		Table->AddSlot().AutoHeight()[Rule(bHead ? .22f : .09f)];
	};
	if (!Data.Rows.IsEmpty())
	{
		AddRow(Data.Columns, true);
		for (const TArray<FString>& Row : Data.Rows) AddRow(Row, false);
	}

	Host->SetContent(ProjectCaseProps::Sheet(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(NSLOCTEXT("CaseReport", "Form", "사건 종결 보고서")).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14)).ColorAndOpacity(ProjectDFSDUI::Muted())]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Text(NSLOCTEXT("CaseReport", "Number", "서식 7-01")).Font(ProjectDFSDUI::Mono(13)).ColorAndOpacity(ProjectDFSDUI::Muted())]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 12)[Rule(.22f)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(Data.Headline, TEXT("Bold"), 36, ProjectDFSDUI::Text())]
				+ SVerticalBox::Slot().AutoHeight().Padding(2, 8, 0, 0)[SNew(SBox).Visibility(Data.Summary.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)[Words(Data.Summary, TEXT("Regular"), 20, ProjectDFSDUI::Text())]]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(20, 4, 6, 4)
				[ProjectCaseProps::Stamp(FText::FromString(Data.Stamp), 38, Data.bGood ? ProjectCaseProps::StampPale() : ProjectCaseProps::StampRed(), -7.f, Data.bStruck)]]
		+ SVerticalBox::Slot().AutoHeight()[Table], FMargin(50, 34, 50, 38), 701, 12.f));
}
