#include "ProjectCaseHud.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SNullWidget.h"

class SProjectCasePanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCasePanel) : _Kind(EProjectCasePanel::Tape), _Padding(FMargin(16, 9)) {}
		SLATE_ARGUMENT(EProjectCasePanel, Kind) SLATE_ARGUMENT(FString, Heading) SLATE_ARGUMENT(FString, FormNumber) SLATE_ARGUMENT(FMargin, Padding) SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args)
	{
		Kind = Args._Kind;
		Heading = Args._Heading.IsEmpty() ? FString(TEXT("시설 운영 매뉴얼  ·  6장 비상시 행동 요령")) : Args._Heading;
		FormNumber = Args._FormNumber.IsEmpty() ? FString(TEXT("서식 6-01")) : Args._FormNumber;
		FMargin Inner = Args._Padding;
		if (Kind == EProjectCasePanel::Cassette) Inner.Left += 52;
		if (Kind == EProjectCasePanel::Checklist) Inner.Left += 8;
		if (Kind == EProjectCasePanel::Pass) Inner.Left += 20;
		ChildSlot.Padding(Inner)[Args._Content.Widget];
		// A room card carries the role choice, so only the card itself lets the pointer through.
		SetVisibility(Kind == EProjectCasePanel::Pass || Kind == EProjectCasePanel::Manual ? EVisibility::SelfHitTestInvisible : EVisibility::HitTestInvisible);
	}
	void SetState(const UProjectCasePanel::EState InState) { if (State != InState) { State = InState; Invalidate(EInvalidateWidgetReason::Paint); } }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const FVector2D Size(G.GetLocalSize());
		const float W = float(Size.X), H = float(Size.Y);
		const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
		auto Line = [&](const TArray<FVector2D>& Points, const FLinearColor& Colour, const float Width) { FSlateDrawElement::MakeLines(Out, Layer + 1, G.ToPaintGeometry(), Points, ESlateDrawEffect::None, Colour * Tint, true, Width); };
		auto Fill = [&](const FVector2D& At, const FVector2D& Extent, const FLinearColor& Colour) { FSlateDrawElement::MakeBox(Out, Layer + 1, G.ToPaintGeometry(Extent, FSlateLayoutTransform(At)), White, ESlateDrawEffect::None, Colour * Tint); };

		if (Kind == EProjectCasePanel::Checklist)
		{
			ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D::ZeroVector, Size, 1.f, FLinearColor(.017f, .016f, .016f, .90f), Tint, 411, 6.f);
			ProjectCaseProps::PaintClip(Out, G, Layer + 1, FVector2D(W - 30, -9), .8f, 5.f, Tint);
			if (State == UProjectCasePanel::EState::Live)
			{
				Line({{5, 5}, {W - 5, 5}, {W - 5, H - 5}, {5, H - 5}, {5, 5}}, ProjectCaseProps::StampRed(), 3.f);
				Fill(FVector2D(5, 5), FVector2D(6, H - 10), ProjectCaseProps::StampRed());
			}
			return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 3, Style, bEnabled);
		}
		if (Kind == EProjectCasePanel::Pass)
		{
			const bool bReady = State == UProjectCasePanel::EState::Live;
			FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), White, ESlateDrawEffect::None, FLinearColor(.058f, .058f, .058f, 1) * Tint);
			// Clocked in: holes down the left edge, the top right corner cut off.
			for (float Y = 5; Y < H - 6; Y += 9) Fill(FVector2D(7, Y), FVector2D(6, 4), FLinearColor(.006f, .006f, .006f));
			const TArray<FVector2D> Card{{0, 0}, {W - 9, 0}, {W, 9}, {W, H}, {0, H}, {0, 0}};
			Line(Card, bReady ? ProjectCaseProps::StampPale() : FLinearColor(.19f, .19f, .19f), bReady ? 2.5f : 1.f);
			if (bReady) Fill(FVector2D(0, 0), FVector2D(4, H), ProjectCaseProps::StampPale());
			return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 2, Style, bEnabled);
		}
		if (Kind == EProjectCasePanel::Notice || Kind == EProjectCasePanel::Manual)
		{
			ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D(8, 7), Size, 1.f, FLinearColor(.017f, .017f, .017f, 1), Tint, 655, 13.f, .6f);
			ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D::ZeroVector, Size, 1.f, FLinearColor(.030f, .030f, .030f, 1), Tint, 612, 12.f);
			ProjectCaseProps::PaintDust(Out, G, Layer + 1, FVector2D(16, 16), Size - FVector2D(32, 32), 1.f, Tint, 613);
			const FSlateFontInfo Small = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14);
			const FLinearColor Ink = FLinearColor(.58f, .58f, .58f) * Tint;
			FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(420, 22), FSlateLayoutTransform(FVector2D(62, 30))), Heading, Small, ESlateDrawEffect::None, Ink);
			FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(90, 22), FSlateLayoutTransform(FVector2D(W - 138, 31))), FormNumber, ProjectDFSDUI::Mono(13), ESlateDrawEffect::None, Ink);
			Line({{60, 54}, {W - 60, 54}}, FLinearColor(.20f, .20f, .20f, .8f), 1.f);
			ProjectCaseProps::PaintTapeStrip(Out, G, Layer + 2, FVector2D(26, 14), FVector2D(118, 30), -36.f, Tint);
			ProjectCaseProps::PaintTapeStrip(Out, G, Layer + 2, FVector2D(W - 26, 14), FVector2D(118, 30), 34.f, Tint);
			return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 3, Style, bEnabled);
		}
		// Label tape with one cut end.
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), White, ESlateDrawEffect::None, FLinearColor(.008f, .008f, .009f, .88f) * Tint);
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2D(W, FMath::Min(4.f, H * .12f)), FSlateLayoutTransform()), White, ESlateDrawEffect::None, FLinearColor(.13f, .13f, .135f, .35f) * Tint);
		const TArray<FVector2D> Frame{{0, 0}, {W, 0}, {W, H}, {0, H}, {0, 0}};
		if (Kind == EProjectCasePanel::Tape || State == UProjectCasePanel::EState::Idle) Line(Frame, FLinearColor(.26f, .26f, .265f, .7f), 1.f);
		if (Kind == EProjectCasePanel::Tape) { Fill(FVector2D(0, 0), FVector2D(4, H), ProjectCaseProps::StampRed()); return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 2, Style, bEnabled); }

		const bool bLive = State == UProjectCasePanel::EState::Live;
		const FLinearColor Ink = bLive ? FLinearColor(.92f, .92f, .90f, 1) : FLinearColor(.44f, .44f, .44f, 1);
		if (bLive) Line(Frame, ProjectCaseProps::StampPale(), 3.f);
		if (State == UProjectCasePanel::EState::Waiting)
			for (float X = 0; X < W; X += 16) { Line({{X, 0}, {FMath::Min(W, X + 9), 0}}, ProjectCaseProps::StampRed(), 2.f); Line({{X, H}, {FMath::Min(W, X + 9), H}}, ProjectCaseProps::StampRed(), 2.f); }
		// A cassette: shell, window, two reels. It does not turn; the frame and the words carry the state.
		const FVector2D At(14, FMath::Min(14.0, H * .5 - 13));
		auto Shape = [&](const double X0, const double Y0, const double X1, const double Y1, const float Width) { Line({At + FVector2D(X0, Y0), At + FVector2D(X1, Y0), At + FVector2D(X1, Y1), At + FVector2D(X0, Y1), At + FVector2D(X0, Y0)}, Ink, Width); };
		Shape(0, 0, 40, 26, bLive ? 2.f : 1.4f); Shape(8, 6, 32, 16, 1.f); Line({At + FVector2D(9, 26), At + FVector2D(12, 20), At + FVector2D(28, 20), At + FVector2D(31, 26)}, Ink, 1.f);
		for (const double X : {13.5, 26.5})
		{
			TArray<FVector2D> Reel;
			for (int32 Step = 0; Step <= 10; ++Step) Reel.Add(At + FVector2D(X + FMath::Cos(Step * PI / 5) * 3.2, 11 + FMath::Sin(Step * PI / 5) * 3.2));
			Line(Reel, Ink, bLive ? 2.f : 1.2f);
		}
		if (bLive) Fill(FVector2D(W - 12, 6), FVector2D(6, 6), ProjectCaseProps::StampPale());
		return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 2, Style, bEnabled);
	}
private:
	EProjectCasePanel Kind = EProjectCasePanel::Tape;
	FString Heading, FormNumber;
	UProjectCasePanel::EState State = UProjectCasePanel::EState::Idle;
};

void UProjectCasePanel::SetState(const EState InState)
{
	State = InState;
	if (Box) Box->SetState(State);
}

TSharedRef<SWidget> UProjectCasePanel::RebuildWidget()
{
	SAssignNew(Box, SProjectCasePanel).Kind(Kind).Heading(Heading).FormNumber(FormNumber).Padding(Padding)[GetContent() ? GetContent()->TakeWidget() : SNullWidget::NullWidget];
	Box->SetState(State);
	return Box.ToSharedRef();
}

void UProjectCasePanel::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Box.Reset();
}

class SProjectCaseViewfinder final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseViewfinder) {} SLATE_END_ARGS()
	void Construct(const FArguments&) { SetVisibility(EVisibility::HitTestInvisible); SetCanTick(false); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(64, 64); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
	{
		const FLinearColor Ink = FLinearColor(.80f, .80f, .80f, .30f) * Style.GetColorAndOpacityTint();
		const float W = float(G.GetLocalSize().X), H = float(G.GetLocalSize().Y), Edge = 18, Arm = 30;
		for (const float X : {Edge, W - Edge}) for (const float Y : {Edge, H - Edge})
			FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), TArray<FVector2D>{{X + (X < W * .5f ? Arm : -Arm), Y}, {X, Y}, {X, Y + (Y < H * .5f ? Arm : -Arm)}}, ESlateDrawEffect::None, Ink, true, 1.5f);
		if (!FSlateApplication::IsInitialized()) return Layer;
		const FSlateFontInfo Font = ProjectDFSDUI::Mono(13);
		const FString Words = TEXT("REC");
		const FVector2D Size = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font);
		const FVector2D At(W - Edge - 16 - Size.X, Edge + 10);
		FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(Size, FSlateLayoutTransform(At)), Words, Font, ESlateDrawEffect::None, Ink.CopyWithNewOpacity(Ink.A * 1.6f));
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2D(7, 7), FSlateLayoutTransform(At + FVector2D(-14, Size.Y * .5 - 3.5))), FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, ProjectCaseProps::StampRed().CopyWithNewOpacity(Ink.A * 1.8f));
		return Layer;
	}
};

TSharedRef<SWidget> UProjectCaseViewfinder::RebuildWidget()
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
	return SNew(SProjectCaseViewfinder);
}
