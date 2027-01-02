#pragma once

#include "ProjectCaseProps.h"
#include "Widgets/SCompoundWidget.h"

/** One burnt sheet around whatever is put inside: the ground of small windows such as the mailbox and the confirm dialog. */
class SProjectCaseSheet final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseSheet) : _Padding(FMargin(24)), _Seed(1), _Depth(7.f) {} SLATE_ARGUMENT(FMargin, Padding) SLATE_ARGUMENT(int32, Seed) SLATE_ARGUMENT(float, Depth) SLATE_DEFAULT_SLOT(FArguments, Content) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { Seed = Args._Seed; Depth = Args._Depth; ChildSlot.Padding(Args._Padding)[Args._Content.Widget]; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D::ZeroVector, FVector2D(G.GetLocalSize()), 1.f, FLinearColor(.030f, .030f, .030f, 1), Style.GetColorAndOpacityTint(), Seed, Depth);
		return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 1, Style, bEnabled);
	}
private: int32 Seed = 1; float Depth = 7.f;
};
