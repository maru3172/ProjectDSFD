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
#include "Components/TextBlock.h"
#include "Engine/UserInterfaceSettings.h"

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

#if WITH_DEV_AUTOMATION_TESTS
#include "ProjectCaseFileStack.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectCaseFileStackTest, "ProjectProject01.UITheme.CaseFileStack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FProjectCaseFileStackTest::RunTest(const FString&)
{
	int32 Open = 1; bool bMotion = true;
	TArray<FText> Names; for (const TCHAR* Name : {TEXT("개인 기록"), TEXT("컬렉션"), TEXT("성장 기록"), TEXT("배틀패스"), TEXT("이벤트"), TEXT("리플레이"), TEXT("사건 보관함")}) Names.Add(FText::FromString(Name));
	TSharedPtr<SProjectCaseFileStack> Pile;
	const TSharedRef<SWidget> Scene = ProjectDFSDUI::FrameBare(SAssignNew(Pile, SProjectCaseFileStack).Files(Names).Selected_Lambda([&] { return Open; }).Motion_Lambda([&] { return bMotion; })
		.OnPicked_Lambda([&](const int32 Index) { Open = Index; })
		[SNew(STextBlock).Text(FText::FromString(TEXT("꾸미기 컬렉션"))).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 24)).ColorAndOpacity(ProjectDFSDUI::Text())], 1080);
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("UIThemeQA"); IFileManager::Get().MakeDirectory(*Directory, true);
	FWidgetRenderer Renderer(false); const FIntPoint Size(1280, 720); auto* Target = ProjectUIRenderCapture::Create(Size);
	auto Shot = [&](const TCHAR* Name, const float Delta)
	{
		Renderer.DrawWidget(Target, Scene, 1.f, FVector2D(Size), Delta); FlushRenderingCommands(); TArray<FColor> Pixels;
		if (!TestTrue(TEXT("The pile can be read"), ProjectUIRenderCapture::Read(Target, Pixels))) return;
		TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG); FFileHelper::SaveArrayToFile(PNG, *(Directory / FString::Printf(TEXT("FileStack_%s.png"), Name)));
	};
	Shot(TEXT("0_open"), .016f); TestEqual(TEXT("The open file lies in front"), Pile->Front(), 1); TestEqual(TEXT("A file that is already open does not move"), Pile->Lift(), 1.f);
	Open = 4; Shot(TEXT("1_picked"), .016f); TestEqual(TEXT("The picked file is in front at once, so a click is never waited for"), Pile->Front(), 4); TestTrue(TEXT("It starts inside the pile"), Pile->Lift() < .05f);
	Shot(TEXT("2_rising"), .05f); const float Half = Pile->Lift(); TestTrue(TEXT("It rises"), Half > .1f && Half < 1.f);
	Open = 2; Shot(TEXT("3_changed"), .016f); TestEqual(TEXT("Another pick in the middle of a move is taken"), Pile->Front(), 2);
	for (int32 Step = 0; Step < 8; ++Step) Shot(TEXT("4_settled"), .05f);
	TestEqual(TEXT("The move ends by itself within half a second"), Pile->Lift(), 1.f);
	Pile->Flip(1); TestEqual(TEXT("Page Down opens the next file in the fixed order"), Open, 3); Pile->Flip(-1); TestEqual(TEXT("Page Up goes back"), Open, 2);
	Open = 0; Pile->Flip(-1); TestEqual(TEXT("The first file stays the first"), Open, 0); Open = 6; Pile->Flip(1); TestEqual(TEXT("The last file stays the last"), Open, 6);
	bMotion = false; Open = 5; Shot(TEXT("5_no_motion"), .016f); TestTrue(TEXT("With menu motion off the file is simply there"), Pile->Front() == 5 && Pile->Lift() == 1.f);
	Target->ReleaseResource();
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "InteractionPromptWidget.h"
#include "ProjectCaseHud.h"
#include "ProjectProject01LoginWidget.h"
#include "ProjectStoreBackdrop.h"
#include "Widgets/SOverlay.h"

/** A scene to read the panels over: the burnt store, or plain white as the worst case. */
class SProjectCaseScene final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseScene) : _Bright(false) {} SLATE_ARGUMENT(bool, Bright) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { bBright = Args._Bright; }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
	{
		if (bBright) FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, FLinearColor(.72f, .72f, .70f));
		else ProjectDFSDUI::PaintStoreBackdrop(Out, G, Layer, FLinearColor(2.6f, 2.6f, 2.6f, 1));
		return Layer + 1;
	}
private: bool bBright = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectCaseHudTest, "ProjectProject01.UITheme.InMatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FProjectCaseHudTest::RunTest(const FString&)
{
	auto* Prompt = NewObject<UInteractionPromptWidget>(); static_cast<UUserWidget*>(Prompt)->Initialize();
	Prompt->ShowInteractionPrompt(FText::FromString(TEXT("F 키: 셔터 올리기")));
	auto* Notice = NewObject<UProjectProject01TransientNoticeWidget>(); static_cast<UUserWidget*>(Notice)->Initialize();
	Notice->ShowNotice(TEXT("동료가 도움을 요청했습니다"), 3.f, 1.f);
	auto* Finder = NewObject<UProjectCaseViewfinder>(); static_cast<UUserWidget*>(Finder)->Initialize();
	auto Panel = [](const EProjectCasePanel Kind, const UProjectCasePanel::EState State, const TCHAR* Words)
	{
		auto* P = NewObject<UProjectCasePanel>(); P->Kind = Kind; if (Kind == EProjectCasePanel::Checklist) P->Padding = FMargin(18, 15, 34, 16);
		auto* Label = NewObject<UTextBlock>(P); Label->SetText(FText::FromString(Words)); auto Font = Label->GetFont(); Font.Size = 16; if (State != UProjectCasePanel::EState::Idle) Font.TypefaceFontName = TEXT("Bold"); Label->SetFont(Font);
		P->AddChild(Label); P->SetState(State); return P;
	};
	auto* Live = Panel(EProjectCasePanel::Cassette, UProjectCasePanel::EState::Live, TEXT("보이스: 활성"));
	auto* Idle = Panel(EProjectCasePanel::Cassette, UProjectCasePanel::EState::Idle, TEXT("보이스: 비활성"));
	auto* Waiting = Panel(EProjectCasePanel::Cassette, UProjectCasePanel::EState::Waiting, TEXT("보이스: 비활성\n연결 중"));
	auto* Sheet = Panel(EProjectCasePanel::Checklist, UProjectCasePanel::EState::Live, TEXT("현재 빙의한 마네킹: 3번\n현재 상태: 생존자 추격\n명령 상태: 감지 범위 추격\n전체 AI 데스카운트 소모: 활성\n\n생존자 추격 중: 3번, 7번\n생존자 시야로 정지: 없음"));
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("UIThemeQA"); IFileManager::Get().MakeDirectory(*Directory, true);
	FWidgetRenderer Renderer(false);
	for (const bool bBright : {false, true}) for (const FIntPoint Size : {FIntPoint(1280, 720), FIntPoint(800, 600)})
	{
		const TSharedRef<SWidget> Scene = SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SProjectCaseScene).Bright(bBright)]
			+ SOverlay::Slot()[Finder->TakeWidget()] + SOverlay::Slot()[Notice->TakeWidget()] + SOverlay::Slot()[Prompt->TakeWidget()]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(24, 92)[Sheet->TakeWidget()]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(24, 92)[SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[Live->TakeWidget()] + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 10)[Idle->TakeWidget()] + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[Waiting->TakeWidget()]];
		auto* Target = ProjectUIRenderCapture::Create(Size);
		const float Dpi = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Size);
		for (int32 Pass = 0; Pass < 3; ++Pass) Renderer.DrawWidget(Target, Scene, Dpi, FVector2D(Size), 0);
		FlushRenderingCommands(); TArray<FColor> Pixels; if (!TestTrue(TEXT("The match view can be read"), ProjectUIRenderCapture::Read(Target, Pixels))) continue;
		TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
		FFileHelper::SaveArrayToFile(PNG, *(Directory / FString::Printf(TEXT("InMatch_%s_%dx%d.png"), bBright ? TEXT("Bright") : TEXT("Dark"), Size.X, Size.Y)));
		if (bBright)
		{
			// The middle of the view stays free: everything in the central half, above the hint, is still the scene itself.
			int32 Covered = 0, Looked = 0; const FColor Scenery = Pixels[(Size.Y * 48 / 100) * Size.X + Size.X / 2];
			for (int32 Y = Size.Y * 40 / 100; Y < Size.Y * 60 / 100; Y += 3) for (int32 X = Size.X * 30 / 100; X < Size.X * 70 / 100; X += 3) { ++Looked; Covered += Pixels[Y * Size.X + X] != Scenery; }
			TestEqual(TEXT("Nothing covers the middle of the view"), Covered, 0); TestTrue(TEXT("The middle was looked at"), Looked > 500);
		}
		Target->ReleaseResource();
	}
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "ProjectCaseKeyTable.h"
#include "ProjectProject01GameInstance.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectCaseKeyTableTest, "ProjectProject01.UITheme.KeyTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProjectCaseKeyTableTest::RunTest(const FString&)
{
	const auto Entries = UProjectCaseKeyTable::Parse(TEXT("조작키\nW/A/S/D : 이동 | 마우스 : 시점\n왼쪽 Shift : 달리기\n좌/우 방향키 : 관전 대상 전환\n마우스 우클릭 : 명령 휠\n  휠에서 좌클릭으로 실행"));
	if (!TestEqual(TEXT("Every key of the text is in the table, the heading is not"), Entries.Num(), 5)) return false;
	TestEqual(TEXT("Movement is four keys"), Entries[0].Keys.Num(), 4);
	TestTrue(TEXT("A name with a slash stays one key"), Entries[3].Keys.Num() == 1 && Entries[3].Keys[0] == TEXT("좌/우 방향키"));
	TestTrue(TEXT("An explaining line stays with its key"), Entries[4].Notes.Num() == 1 && Entries[4].Notes[0] == TEXT("휠에서 좌클릭으로 실행"));
	auto* Settings = NewObject<UProjectProject01GameUserSettings>();
	Settings->SetToDefaults();
	TestFalse(TEXT("Files move by default"), Settings->IsMenuMotionReduced());
	Settings->SetMenuMotionReduced(true); TestTrue(TEXT("Menu motion can be turned off on its own"), Settings->IsMenuMotionReduced() && Settings->GetScreenShakeScale() > 0);
	Settings->SetToDefaults(); TestFalse(TEXT("Resetting the settings brings it back"), Settings->IsMenuMotionReduced());
	return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "ProjectCaseHud.h"
#include "ProjectCaseLedger.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectCaseRegisterTest, "ProjectProject01.UITheme.Registers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FProjectCaseRegisterTest::RunTest(const FString&)
{
	const FString Lines = TEXT("순위 | 이름 | 방 이름 | 역할 | 개인 종합점수 | 구출 | 탈출(초)\n1 | 서지우 | 지하 1층 수색조 | 생존자 | 92.4 | 2 | 231.40\n2 | 민하 | 밤샘 근무 | 생존자 | 88.1 | 1 | 244.02\n3 | 아주 긴 이름을 쓰는 참가자 | 아주 긴 이름을 붙인 공개 방 | 생존자 | 80.0 | 0 | 260.75\n4 | 도윤 | 폐점 정리 | 생존자 | 71.6 | 1 | 283.11\n");
	const auto Rows = UProjectCaseLedger::Parse(Lines);
	if (!TestEqual(TEXT("The head and every record become a line"), Rows.Num(), 5)) return false;
	for (const auto& Row : Rows) TestEqual(TEXT("Every line has the same columns"), Row.Num(), 7);
	TestEqual(TEXT("A cell loses the spaces around it"), Rows[1][1], FString(TEXT("서지우")));
	auto* Ledger = NewObject<UProjectCaseLedger>(); Ledger->SetLines(Lines);
	auto Pass = [](const TCHAR* Words, const bool bReady)
	{
		auto* P = NewObject<UProjectCasePanel>(); P->Kind = EProjectCasePanel::Pass; P->Padding = FMargin(7, 4, 12, 4);
		auto* Label = NewObject<UTextBlock>(P); Label->SetText(FText::FromString(Words)); auto Font = Label->GetFont(); Font.Size = 18; Label->SetFont(Font);
		P->AddChild(Label); P->SetState(bReady ? UProjectCasePanel::EState::Live : UProjectCasePanel::EState::Idle); return P;
	};
	// The page that teaches, over a scene: its heading, its words and its button.
	auto* Lesson = NewObject<UProjectCasePanel>(); Lesson->Kind = EProjectCasePanel::Manual; Lesson->Padding = FMargin(62, 68, 62, 34);
	Lesson->Heading = TEXT("시설 운영 매뉴얼  ·  3장 신입 직원 교육"); Lesson->FormNumber = TEXT("서식 3-01");
	auto* LessonWords = NewObject<UTextBlock>(Lesson); LessonWords->SetText(FText::FromString(TEXT("걷기 연습: 주변을 10 m 걸어 보세요. 마네킹은 보고 있는 동안 움직이지 못합니다.")));
	{ auto Font = LessonWords->GetFont(); Font.Size = 20; LessonWords->SetFont(Font); } Lesson->AddChild(LessonWords);
	{
		auto* Target = ProjectUIRenderCapture::Create(FIntPoint(1280, 720)); FWidgetRenderer Single(false);
		const TSharedRef<SWidget> Scene = SNew(SOverlay) + SOverlay::Slot()[SNew(SProjectCaseScene)] + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[Lesson->TakeWidget()];
		for (int32 Frame = 0; Frame < 3; ++Frame) Single.DrawWidget(Target, Scene, GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(1280, 720)), FVector2D(1280, 720), 0);
		FlushRenderingCommands(); TArray<FColor> Pixels; if (TestTrue(TEXT("The lesson picture can be read"), ProjectUIRenderCapture::Read(Target, Pixels)))
		{ TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(1280, 720, Pixels, PNG); FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectSavedDir() / TEXT("UIThemeQA/Lesson_1280x720.png"))); }
		Target->ReleaseResource();
	}
	TArray<UProjectCasePanel*> Cards{Pass(TEXT("서지우 [방장] — 시작 대기"), false), Pass(TEXT("민하 — 준비"), true), Pass(TEXT("도윤 — 대기"), false)};
	const auto Words = [](const TCHAR* Text, const int32 Size) { return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), Size)); };
	const TSharedRef<SVerticalBox> Right = SNew(SVerticalBox);
	for (auto* Card : Cards) Right->AddSlot().AutoHeight().Padding(0, 3)[Card->TakeWidget()];
	for (int32 Number = 1; Number < 4; ++Number) Right->AddSlot().AutoHeight().Padding(0, 6)[ProjectCaseProps::TapeLabel(Number, SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Words(TEXT("2027-01-02 21:54 · 일반 경기"), 18)] + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[Words(TEXT("4분 12초 · 38.5 MB"), 15)])];
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("UIThemeQA"); IFileManager::Get().MakeDirectory(*Directory, true);
	FWidgetRenderer Renderer(false);
	for (const FIntPoint Size : {FIntPoint(1280, 720), FIntPoint(800, 600)})
	{
		const TSharedRef<SWidget> Board = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.7f).Padding(18)[Ledger->TakeWidget()] + SHorizontalBox::Slot().FillWidth(1).Padding(6, 18, 18, 18)[Right];
		auto* Target = ProjectUIRenderCapture::Create(Size);
		const float Dpi = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Size);
		for (int32 Frame = 0; Frame < 3; ++Frame) Renderer.DrawWidget(Target, Board, Dpi, FVector2D(Size), 0);
		FlushRenderingCommands(); TArray<FColor> Pixels;
		// Names may be shortened on a narrow screen. Figures may not: half a number is a wrong number.
		int32 Figures = 0;
		TFunction<void(TSharedRef<SWidget>)> Visit = [&](const TSharedRef<SWidget> Node)
		{
			if (Node->GetType() == TEXT("STextBlock")) if (const FString Words = StaticCastSharedRef<STextBlock>(Node)->GetText().ToString(); Words.IsNumeric() && Words.Contains(TEXT(".")))
			{ ++Figures; TestTrue(FString::Printf(TEXT("%s is printed whole at %dx%d"), *Words, Size.X, Size.Y), Node->GetCachedGeometry().GetLocalSize().X >= Node->GetDesiredSize().X - .5f); }
			if (FChildren* Children = Node->GetChildren()) for (int32 Index = 0; Index < Children->Num(); ++Index) Visit(Children->GetChildAt(Index));
		};
		Visit(Board); TestEqual(TEXT("Every score and time was looked at"), Figures, 8);
		if (TestTrue(TEXT("The register picture can be read"), ProjectUIRenderCapture::Read(Target, Pixels)))
		{
			TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
			FFileHelper::SaveArrayToFile(PNG, *(Directory / FString::Printf(TEXT("Registers_%dx%d.png"), Size.X, Size.Y)));
		}
		Target->ReleaseResource();
	}
	return true;
}
#endif
