#include "ProjectCaseFileStack.h"

#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace ProjectCaseFileStackDetail
{
	const FButtonStyle& TabStyle()
	{
		// The tab itself is painted by the pile; the button only takes the click and plays the usual sound.
		static const FButtonStyle Style = []
		{
			FButtonStyle S = ProjectDFSDUI::ButtonStyle();
			S.SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource()).SetPressed(FSlateNoResource()).SetDisabled(FSlateNoResource())
				.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
			return S;
		}();
		return Style;
	}
}

void SProjectCaseFileStack::Construct(const FArguments& Args)
{
	Files = Args._Files; Selected = Args._Selected; Motion = Args._Motion; Seed = Args._Seed; OnPicked = Args._OnPicked;
	Shown = FMath::Clamp(Selected.Get(), 0, FMath::Max(0, Files.Num() - 1));
	const TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < Files.Num(); ++Index)
	{
		Tabs->AddSlot().FillWidth(1)
		[
			SNew(SButton).ButtonStyle(&ProjectCaseFileStackDetail::TabStyle()).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.ToolTipText(FText::Format(NSLOCTEXT("CaseFileStack", "Tab", "{0}번째 파일 · Page Up과 Page Down으로 넘길 수 있습니다"), Index + 1))
			.OnClicked_Lambda([this, Index] { OnPicked.ExecuteIfBound(Index); return FReply::Handled(); })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)
				[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%02d"), Index + 1))).Font(ProjectDFSDUI::Mono(12))
					.ColorAndOpacity_Lambda([this, Index] { return FSlateColor(Index == Shown ? ProjectDFSDUI::RiskText() : ProjectDFSDUI::Muted()); })]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(STextBlock).Text(Files[Index]).Font_Lambda([this, Index] { return FCoreStyle::GetDefaultFontStyle(Index == Shown ? TEXT("Bold") : TEXT("Regular"), 16); })
					.ColorAndOpacity(ProjectDFSDUI::Text())]
			]
		];
	}
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(TabHeight)[Tabs]]
		// While a file rises its content sits lower; what would hang below the paper is cut off.
		+ SVerticalBox::Slot().FillHeight(1)[SNew(SBox).Clipping(EWidgetClipping::ClipToBounds)[SAssignNew(Page, SBox).Padding(Args._ContentPadding)[Args._Content.Widget]]]
	];
}

float SProjectCaseFileStack::TabWidth(const float Width) const { return Files.Num() ? Width / Files.Num() : Width; }
float SProjectCaseFileStack::TabLeft(const int32 Index, const float Width) const { return TabWidth(Width) * Index; }

float SProjectCaseFileStack::Lift() const
{
	const float T = FMath::Clamp(Elapsed / LiftSeconds, 0.f, 1.f);
	return 1.f - FMath::Cube(1.f - T);
}

void SProjectCaseFileStack::Flip(const int32 Step)
{
	const int32 Next = FMath::Clamp(Selected.Get() + Step, 0, FMath::Max(0, Files.Num() - 1));
	if (Next != Selected.Get()) OnPicked.ExecuteIfBound(Next);
}

void SProjectCaseFileStack::Tick(const FGeometry& G, const double Time, const float Delta)
{
	SCompoundWidget::Tick(G, Time, Delta);
	const int32 Wanted = FMath::Clamp(Selected.Get(), 0, FMath::Max(0, Files.Num() - 1));
	if (Wanted != Shown)
	{
		// Another pick during the move simply starts from that file; nothing waits for the animation.
		Previous = Shown; Shown = Wanted;
		Elapsed = Motion.Get() ? 0.f : LiftSeconds;
	}
	else if (Elapsed < LiftSeconds) Elapsed = FMath::Min(LiftSeconds, Elapsed + FMath::Clamp(Delta, 0.f, .05f));
	const float Lifted = Lift();
	const float Travel = FMath::Min(float(G.GetLocalSize().Y) * .16f, 96.f);
	if (Page)
	{
		Page->SetRenderTransform(Lifted >= 1.f ? TOptional<FSlateRenderTransform>() : TOptional<FSlateRenderTransform>(FSlateRenderTransform(FVector2D(0, (1.f - Lifted) * Travel))));
		Page->SetRenderOpacity(FMath::Lerp(.25f, 1.f, Lifted));
	}
}

int32 SProjectCaseFileStack::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, const bool bEnabled) const
{
	const FLinearColor Tint = Style.GetColorAndOpacityTint();
	const float W = float(G.GetLocalSize().X), H = float(G.GetLocalSize().Y), Each = TabWidth(W);
	const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FLinearColor Front(.030f, .030f, .030f, 1), Edge(.15f, .15f, .15f, .65f);
	const float Lifted = Lift(), Travel = FMath::Min(H * .16f, 96.f);

	// One file: its tab standing out of the pile and, when it lies in front, its sheet.
	auto Tab = [&](const int32 Index, const float Down, const FLinearColor& Paper, const FLinearColor& Rim, const int32 At)
	{
		const float X = TabLeft(Index, W) + 2, Right = X + Each - 4, Top = Down, Bottom = TabHeight + 8, Slant = 11;
		FSlateDrawElement::MakeBox(Out, At, G.ToPaintGeometry(FVector2D(FMath::Max(1.f, Right - X - Slant), Bottom - Top), FSlateLayoutTransform(FVector2D(X, Top))), White, ESlateDrawEffect::None, Paper * Tint);
		FSlateDrawElement::MakeLines(Out, At, G.ToPaintGeometry(), TArray<FVector2D>{{X, Bottom}, {X, Top}, {Right - Slant, Top}, {Right, Top + 20}, {Right, Bottom}}, ESlateDrawEffect::None, Rim * Tint, true, 1.f);
	};

	// The pile behind: later files lie deeper, so their tabs sit lower and darker. The order never changes.
	for (int32 Index = Files.Num() - 1; Index >= 0; --Index)
	{
		if (Index == Shown) continue;
		const int32 Depth = FMath::Abs(Index - Shown);
		const float Shade = FMath::Max(.0125f, .0215f - .0016f * Depth);
		Tab(Index, 11.f + FMath::Min(4, Depth), FLinearColor(Shade, Shade, Shade, 1), Edge.CopyWithNewOpacity(.45f), Layer);
	}
	for (int32 Sheet = 2; Sheet >= 1; --Sheet)
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer + 1, FVector2D(4.f * Sheet, TabHeight + 3.f * Sheet), FVector2D(W - 2.f * Sheet, H - TabHeight - 2.f * Sheet), 1.f,
			FLinearColor(.0205f - .003f * Sheet, .0205f - .003f * Sheet, .0205f - .003f * Sheet, 1), Tint, Seed + 40 * Sheet, 10.f, Sheet == 2 ? .35f : -.22f);
	// The file that was open stays underneath until the new one covers it.
	if (Lifted < 1.f && Files.IsValidIndex(Previous))
	{
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer + 2, FVector2D(0, TabHeight), FVector2D(W, H - TabHeight), 1.f, FLinearColor(.024f, .024f, .024f, 1), Tint, Seed + Previous * 7, 9.f);
	}
	const float Y = TabHeight + (1.f - Lifted) * Travel;
	if (Files.IsValidIndex(Shown)) Tab(Shown, (1.f - Lifted) * 11.f, Front, ProjectCaseProps::StampRed().CopyWithNewOpacity(.95f), Layer + 3);
	ProjectCaseProps::PaintBurntSheet(Out, G, Layer + 4, FVector2D(0, Y), FVector2D(W, FMath::Max(40.f, H - Y)), 1.f, Front, Tint, Seed + Shown * 7, 9.f);
	if (Files.IsValidIndex(Shown))
	{
		// The open file's tab and sheet are one piece of paper.
		FSlateDrawElement::MakeBox(Out, Layer + 5, G.ToPaintGeometry(FVector2D(FMath::Max(1.f, Each - 16), 26), FSlateLayoutTransform(FVector2D(TabLeft(Shown, W) + 3, TabHeight - 12))), White, ESlateDrawEffect::None, Front.CopyWithNewOpacity(Lifted) * Tint);
		FSlateDrawElement::MakeBox(Out, Layer + 5, G.ToPaintGeometry(FVector2D(FMath::Max(1.f, Each - 40), 3), FSlateLayoutTransform(FVector2D(TabLeft(Shown, W) + 14, TabHeight - 7))), White, ESlateDrawEffect::None, ProjectCaseProps::StampRed() * Tint);
	}
	ProjectDFSDUI::PaintTape(Out, G, Layer + 5, FVector2D(14, Y + 14), FVector2D(W - 28, FMath::Max(1.f, H - Y - 28)), 1.f, Tint, Seed + Shown * 7, .8f);
	ProjectCaseProps::PaintDust(Out, G, Layer + 5, FVector2D(12, Y + 12), FVector2D(W - 24, FMath::Max(1.f, H - Y - 24)), 1.f, Tint, Seed + Shown * 7);
	// Clipped on the side: every index tab along the top stays readable.
	ProjectCaseProps::PaintClip(Out, G, Layer + 6, FVector2D(W - 21, Y + 62), 1.15f, 94.f, Tint);
	return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 8, Style, bEnabled);
}
