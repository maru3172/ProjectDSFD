#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "ProjectUIRenderCapture.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

/** Everything the screens are made of, on one picture. */
class SProjectCasePropsBoard final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCasePropsBoard) {} SLATE_END_ARGS()
	void Construct(const FArguments&)
	{
		const auto Words = [](const TCHAR* Text, const int32 Size) { return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), Size)).ColorAndOpacity(ProjectDFSDUI::Text()); };
		ChildSlot.Padding(40)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[ProjectCaseProps::Sheet(SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Words(TEXT("사건 종결 보고서"), 26)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 10)[Words(TEXT("서관 2층에서 시작해 1층으로 나왔다. 동료 한 명은 돌아오지 못했다."), 16)]
				+ SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 40, 0)[ProjectCaseProps::Stamp(FText::FromString(TEXT("탈출")), 30, ProjectCaseProps::StampPale())]
					+ SHorizontalBox::Slot().AutoWidth()[ProjectCaseProps::Stamp(FText::FromString(TEXT("미귀환")), 30, ProjectCaseProps::StampRed(), 5.f, true)]], FMargin(44, 34), 1201, 11.f)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 26)[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ProjectCaseProps::LabelTape(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[ProjectCaseProps::KeyCap(FText::FromString(TEXT("F")), 16)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Words(TEXT("셔터 올리기"), 18)])]
				+ SHorizontalBox::Slot().AutoWidth().Padding(40, 0).VAlign(VAlign_Center)[ProjectCaseProps::KeyCap(FText::FromString(TEXT("Shift")), 16)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Words(TEXT("달리기"), 18)]]
		];
	}
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const FVector2D Size(G.GetLocalSize());
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D(40, Size.Y - 250), FVector2D(Size.X - 80, 210), 1.f, FLinearColor(.030f, .030f, .030f, 1), Tint, 77, 12.f, -.6f);
		ProjectCaseProps::PaintFloorPlan(Out, G, Layer + 1, FVector2D(150, Size.Y - 220), FVector2D(620, 150), 1.f, FLinearColor(.24f, .24f, .245f, .8f), 5);
		ProjectCaseProps::PaintHoles(Out, G, Layer + 1, FVector2D(86, Size.Y - 236), 180, 1.f, Tint);
		ProjectCaseProps::PaintTapeStrip(Out, G, Layer + 2, FVector2D(Size.X - 250, Size.Y - 236), FVector2D(110, 30), -8.f, Tint);
		ProjectCaseProps::PaintClip(Out, G, Layer + 2, FVector2D(Size.X - 130, Size.Y - 264), 1.4f, 6.f, Tint);
		return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 4, Style, bEnabled);
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectCasePropsTest, "ProjectProject01.UITheme.CaseProps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FProjectCasePropsTest::RunTest(const FString&)
{
	const auto L = [](const FLinearColor& C) { return .2126f * C.R + .7152f * C.G + .0722f * C.B; };
	const auto Contrast = [&](const FLinearColor& A, const FLinearColor& B) { return (FMath::Max(L(A), L(B)) + .05f) / (FMath::Min(L(A), L(B)) + .05f); };
	const FLinearColor Paper(.030f, .030f, .030f);
	TestTrue(TEXT("Stamps stand out from the paper by at least 3:1"), Contrast(ProjectCaseProps::StampRed(), Paper) >= 3.f && Contrast(ProjectCaseProps::StampPale(), Paper) >= 3.f);
	const auto& Selected = ProjectDFSDUI::ButtonStyle(true).Normal;
	TestTrue(TEXT("The open tab's frame keeps 3:1 against its own ground"), Contrast(Selected.OutlineSettings.Color.GetSpecifiedColor(), Selected.TintColor.GetSpecifiedColor()) >= 3.f);
	using ProjectDFSDUI::EButtonKind;
	const auto& Main = ProjectDFSDUI::ButtonStyle(EButtonKind::Main).Normal; const auto& Risk = ProjectDFSDUI::ButtonStyle(EButtonKind::Risk).Normal;
	TestTrue(TEXT("The main action has the strongest frame on the page"), Main.OutlineSettings.Width >= 2.f && Contrast(Main.OutlineSettings.Color.GetSpecifiedColor(), Main.TintColor.GetSpecifiedColor()) >= 4.5f);
	TestTrue(TEXT("Risky actions stay readable on their darker ground"), Contrast(ProjectDFSDUI::RiskText(), Risk.TintColor.GetSpecifiedColor()) >= 4.5f);
	TestTrue(TEXT("No button is filled with colour"), L(Main.TintColor.GetSpecifiedColor()) < .12f && L(Risk.TintColor.GetSpecifiedColor()) < .12f);

	const FString Directory = FPaths::ProjectSavedDir() / TEXT("UIThemeQA"); IFileManager::Get().MakeDirectory(*Directory, true);
	FWidgetRenderer Renderer(false); const FIntPoint Size(1280, 720); auto* Target = ProjectUIRenderCapture::Create(Size);
	const TSharedRef<SWidget> Board = SNew(SProjectCasePropsBoard);
	TArray<FColor> First, Second;
	for (TArray<FColor>* Pixels : {&First, &Second})
	{
		for (int32 Pass = 0; Pass < 3; ++Pass) Renderer.DrawWidget(Target, Board, FVector2D(Size), .1f);
		FlushRenderingCommands(); TestTrue(TEXT("Board can be read"), ProjectUIRenderCapture::Read(Target, *Pixels));
	}
	TestTrue(TEXT("Nothing on the paper moves or blinks"), First == Second);
	TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(Size.X, Size.Y, First, PNG);
	TestTrue(TEXT("Board saved"), FFileHelper::SaveArrayToFile(PNG, *(Directory / TEXT("CaseProps_1280x720.png"))));
	Target->ReleaseResource();
	return true;
}
#endif
