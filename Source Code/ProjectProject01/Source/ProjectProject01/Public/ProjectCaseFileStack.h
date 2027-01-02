#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

DECLARE_DELEGATE_OneParam(FOnProjectCaseFilePicked, int32);

/**
 * Case files lying on each other in a fixed order, only their index tabs showing. Picking a tab lifts that file out of the pile to the
 * front and the page changes with it; the file that was open goes back to its place. The move is short, never swallows a click, and is
 * skipped when menu motion is turned off.
 */
class PROJECTPROJECT01_API SProjectCaseFileStack final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseFileStack) : _Selected(0), _Motion(true), _Seed(1907), _ContentPadding(FMargin(30, 22, 30, 24)) {}
		SLATE_ARGUMENT(TArray<FText>, Files)
		SLATE_ATTRIBUTE(int32, Selected)
		SLATE_ATTRIBUTE(bool, Motion)
		SLATE_ARGUMENT(int32, Seed)
		SLATE_ARGUMENT(FMargin, ContentPadding)
		SLATE_EVENT(FOnProjectCaseFilePicked, OnPicked)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
	virtual void Tick(const FGeometry& G, double Time, float Delta) override;

	/** 0 when the picked file is still in the pile, 1 when it lies in front. */
	float Lift() const;
	int32 Front() const { return Shown; }
	/** The file after (+1) or before (-1) the open one, in the fixed order; stays at the ends. */
	void Flip(int32 Step);

	static constexpr float LiftSeconds = .26f;
	static constexpr float TabHeight = 42.f;

private:
	float TabLeft(int32 Index, float Width) const;
	float TabWidth(float Width) const;

	TArray<FText> Files;
	TAttribute<int32> Selected;
	TAttribute<bool> Motion;
	FOnProjectCaseFilePicked OnPicked;
	TSharedPtr<SWidget> Page;
	int32 Shown = 0, Previous = INDEX_NONE, Seed = 1907;
	float Elapsed = LiftSeconds;
};
