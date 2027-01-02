#include "ProjectCaseFloorPlan.h"

#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

class SProjectCaseFloorPlan final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseFloorPlan) {} SLATE_END_ARGS()
	void Construct(const FArguments&) { SetVisibility(EVisibility::HitTestInvisible); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(400, 290); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const FVector2D Size(G.GetLocalSize());
		if (Size.X < 160 || Size.Y < 120) return Layer;
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D(4, 12), Size - FVector2D(10, 24), 1.f, FLinearColor(.045f, .045f, .046f, 1), Tint, 2207, 15.f, -1.6f);
		const FVector2D At(38, 62), Plan = Size - FVector2D(78, 118);
		ProjectCaseProps::PaintFloorPlan(Out, G, Layer + 1, At, Plan, 1.f, FLinearColor(.27f, .27f, .275f, .9f) * Tint, 23);
		const FSlateFontInfo Small = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13);
		FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(200, 20), FSlateLayoutTransform(FVector2D(38, 36))), FString(TEXT("서관 층 안내도")), Small, ESlateDrawEffect::None, FLinearColor(.58f, .58f, .58f) * Tint);
		FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(120, 20), FSlateLayoutTransform(FVector2D(38, Size.Y - 48))), FString(TEXT("1F")), ProjectDFSDUI::Mono(13), ESlateDrawEffect::None, FLinearColor(.58f, .58f, .58f) * Tint);
		ProjectCaseProps::PaintTapeStrip(Out, G, Layer + 2, FVector2D(44, 16), FVector2D(92, 26), -34.f, Tint);
		ProjectCaseProps::PaintTapeStrip(Out, G, Layer + 2, FVector2D(Size.X - 46, 18), FVector2D(92, 26), 31.f, Tint);
		return Layer + 3;
	}
};

TSharedRef<SWidget> UProjectCaseFloorPlan::RebuildWidget() { return SNew(SProjectCaseFloorPlan); }
