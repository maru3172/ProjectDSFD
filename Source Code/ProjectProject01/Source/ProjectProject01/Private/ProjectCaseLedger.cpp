#include "ProjectCaseLedger.h"

#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

class SProjectCasePrinterPaper final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCasePrinterPaper) {} SLATE_DEFAULT_SLOT(FArguments, Content) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { ChildSlot.Padding(FMargin(46, 14, 46, 16))[Args._Content.Widget]; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const FVector2D Size(G.GetLocalSize());
		const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D::ZeroVector, Size, 1.f, FLinearColor(.026f, .026f, .027f, 1), Tint, 8803, 7.f);
		auto Box = [&](const FVector2D& At, const FVector2D& Extent, const FLinearColor& Colour) { FSlateDrawElement::MakeBox(Out, Layer + 1, G.ToPaintGeometry(Extent, FSlateLayoutTransform(At)), White, ESlateDrawEffect::None, Colour * Tint); };
		// Tear-off strips with their holes, and the dotted line between strip and paper.
		for (double Y = 20; Y < Size.Y - 18; Y += 22) for (const double X : {17.0, Size.X - 24.0}) { Box(FVector2D(X - 1, Y - 1), FVector2D(9, 9), FLinearColor(.075f, .075f, .075f)); Box(FVector2D(X, Y), FVector2D(7, 7), FLinearColor(.004f, .004f, .004f)); }
		for (double Y = 14; Y < Size.Y - 12; Y += 7) for (const double X : {37.0, Size.X - 38.0}) Box(FVector2D(X, Y), FVector2D(1, 3), FLinearColor(.17f, .17f, .17f));
		return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 2, Style, bEnabled);
	}
};

TArray<TArray<FString>> UProjectCaseLedger::Parse(const FString& Lines)
{
	TArray<TArray<FString>> Rows;
	TArray<FString> Each; Lines.ParseIntoArrayLines(Each);
	for (const FString& Line : Each)
	{
		TArray<FString>& Row = Rows.AddDefaulted_GetRef();
		Line.ParseIntoArray(Row, TEXT("|"), false);
		for (FString& Cell : Row) Cell.TrimStartAndEndInline();
	}
	return Rows;
}

void UProjectCaseLedger::SetLines(const FString& Lines)
{
	if (Source.Equals(Lines, ESearchCase::CaseSensitive)) return;
	Source = Lines;
	Fill();
}

TSharedRef<SWidget> UProjectCaseLedger::RebuildWidget()
{
	SAssignNew(Host, SBox);
	Fill();
	return Host.ToSharedRef();
}

void UProjectCaseLedger::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Host.Reset();
}

void UProjectCaseLedger::Fill()
{
	if (!Host) return;
	const TArray<TArray<FString>> Rows = Parse(Source);
	// Figures and short words take the room they need and are never cut; only the name columns share, and give up, the rest.
	const TSharedRef<SGridPanel> Table = SNew(SGridPanel);
	int32 Columns = 1;
	for (const TArray<FString>& Row : Rows) Columns = FMath::Max(Columns, Row.Num());
	if (Rows.Num()) for (int32 Index = 0; Index < Rows[0].Num(); ++Index) if (Rows[0][Index].Contains(TEXT("이름"))) Table->SetColumnFill(Index, 1.f);
	for (int32 Line = 0; Line < Rows.Num(); ++Line) for (int32 Index = 0; Index < Rows[Line].Num(); ++Index)
	{
		const bool bHead = Line == 0;
		const FText Words = FText::FromString(Rows[Line][Index]);
		// Every other line sits on a pale band, so the eye stays on its line across a wide table. A single sentence spans the page.
		Table->AddSlot(Index, Line).ColumnSpan(Rows[Line].Num() == 1 ? Columns : 1)
			[SNew(SBorder).Padding(FMargin(8, bHead ? 5 : 7)).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).BorderBackgroundColor(!bHead && Line % 2 ? FLinearColor(.052f, .052f, .054f, 1) : FLinearColor::Transparent)
				[SNew(STextBlock).Text(Words).ToolTipText(Words).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Font(bHead ? FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14) : ProjectDFSDUI::Mono(17)).ColorAndOpacity(bHead ? ProjectDFSDUI::Muted() : ProjectDFSDUI::Text())]];
	}
	Host->SetContent(SNew(SProjectCasePrinterPaper)[SNew(SScrollBox) + SScrollBox::Slot()[Table]]);
}
