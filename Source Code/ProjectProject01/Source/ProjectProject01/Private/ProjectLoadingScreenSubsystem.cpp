#include "ProjectLoadingScreenSubsystem.h"
#include "ProjectMatchReplay.h"
#include "ProjectLoadingScreenState.h"
#include "ProjectProject01GameInstance.h"
#include "ProjectProject01AuthSubsystem.h"
#include "ProjectProject01LobbySubsystem.h"
#include "MultiplayTestPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LevelStreaming.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Input/SButton.h"
#include "Styling/CoreStyle.h"
#include "ProjectCaseProps.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"
#if !UE_SERVER
#include "MoviePlayer.h"
#endif

namespace ProjectLoading
{
	using FStatePtr=TSharedPtr<FProjectLoadingScreenState,ESPMode::ThreadSafe>;
	bool IsFrontEnd(const FString& Map)
	{return Map.Contains(TEXT("TitleLevel")) || Map.Contains(TEXT("LoginLevel")) || Map.Contains(TEXT("LobbyLevel")) ||
		Map.Contains(TEXT("LeaderBoardTest")) || Map.StartsWith(TEXT("/Engine/")) || Map.IsEmpty();}

	/** One line of the manual per wait. Each holds for both sides and names no key, because keys can be changed. */
	const TCHAR* ManualLine(const int32 Index)
	{
		static const TCHAR* const Lines[] = {
			TEXT("마네킹은 생존자가 보고 있는 동안 움직이지 못합니다."),
			TEXT("방화 셔터는 올려서 지나가고, 다시 내릴 수 있습니다."),
			TEXT("도움, 위험, 위치 핑은 말하지 않아도 동료에게 전해집니다."),
			TEXT("먼저 탈출하거나 탈락하면 남은 생존자를 관전합니다.")};
		return Lines[FMath::Abs(Index) % UE_ARRAY_COUNT(Lines)];
	}

	/** The security room's monitor: a floor plan with camera marks, kept faint and still. Neutral grey only, drawn without any UObject because the map may still be loading. */
	class SMonitor final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMonitor){} SLATE_ARGUMENT(FStatePtr,State) SLATE_END_ARGS()
		void Construct(const FArguments& Args){State=Args._State;SetVisibility(EVisibility::HitTestInvisible);}
		virtual FVector2D ComputeDesiredSize(float) const override{return FVector2D(1,1);}
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool) const override
		{
			const FLinearColor Tint=Style.GetColorAndOpacityTint();const FVector2D Size(G.GetLocalSize());
			if(Size.X<320||Size.Y<240)return Layer;
			const auto* White=FCoreStyle::Get().GetBrush("WhiteBrush");
			auto Grey=[&](const float Value,const float Alpha=1.f){return FLinearColor(Value,Value,Value,Alpha)*Tint;};
			auto Lines=[&](const TArray<FVector2D>& Points,const FLinearColor& Colour,const float Width){FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),Points,ESlateDrawEffect::None,Colour,true,Width);};
			// With other people in the list the plan keeps clear of their column.
			const double Left=Size.X*(State.IsValid()&&State->Read().Multiplayer?.27:.10),Right=Size.X*.94;
			const FVector2D At(Left,Size.Y*.10),Plan(Right-Left,Size.Y*.31); // Ends above the message: nothing is drawn behind words.
			ProjectCaseProps::PaintFloorPlan(Out,G,Layer,At,Plan,1.f,Grey(.070f,.75f),23);
			// Cameras: a mark and the two edges of what it sees.
			for(const FVector4 Camera:{FVector4(.06,.31,.9,.35),FVector4(.94,.31,2.2,.35),FVector4(.50,.72,-1.57,.30)})
			{
				const FVector2D Eye=At+FVector2D(Plan.X*Camera.X,Plan.Y*Camera.Y);const double Reach=Plan.Y*Camera.W;
				TArray<FVector2D> Cone;for(const double Side:{-.38,.38})Cone.Add(Eye+FVector2D(FMath::Cos(Camera.Z+Side),FMath::Sin(Camera.Z+Side))*Reach);
				Lines({Cone[0],Eye,Cone[1]},Grey(.13f,.8f),1.f);
				FSlateDrawElement::MakeBox(Out,Layer+1,G.ToPaintGeometry(FVector2D(7,7),FSlateLayoutTransform(Eye-FVector2D(3.5,3.5))),White,ESlateDrawEffect::None,Grey(.22f));
			}
			// Scan lines and the corners of the picture.
			for(double Y=2;Y<Size.Y;Y+=5)FSlateDrawElement::MakeBox(Out,Layer+1,G.ToPaintGeometry(FVector2D(Size.X,1),FSlateLayoutTransform(FVector2D(0,Y))),White,ESlateDrawEffect::None,FLinearColor(0,0,0,.35f)*Tint);
			const double E=14,L=26;
			for(const FVector2D Corner:{FVector2D(E,E),FVector2D(Size.X-E,E),FVector2D(Size.X-E,Size.Y-E),FVector2D(E,Size.Y-E)})
			{const double X=Corner.X<Size.X*.5?1:-1,Y=Corner.Y<Size.Y*.5?1:-1;Lines({Corner+FVector2D(X*L,0),Corner,Corner+FVector2D(0,Y*L)},Grey(.20f),1.5f);}
			FSlateDrawElement::MakeText(Out,Layer+2,G.ToPaintGeometry(FVector2D(360,20),FSlateLayoutTransform(FVector2D(28,22))),FString(TEXT("CCTV  ·  서관 층 안내도")),FCoreStyle::GetDefaultFontStyle("Regular",13),ESlateDrawEffect::None,Grey(.34f));
			return Layer+3;
		}
	private:
		FStatePtr State;
	};

	class SScreen final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SScreen){} SLATE_ARGUMENT(FStatePtr,State) SLATE_EVENT(FSimpleDelegate,OnCancel) SLATE_END_ARGS()
		void Construct(const FArguments& Args)
		{
			State=Args._State;
			BarStyle=FCoreStyle::Get().GetWidgetStyle<FProgressBarStyle>("ProgressBar");
			BarStyle.SetFillImage(*FCoreStyle::Get().GetBrush("WhiteBrush"));
			auto Text=[this](TFunction<FString()> Value,int32 Size,bool Small=false)
			{return SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",Size)).ColorAndOpacity(FLinearColor(.88f,.87f,.83f))
				.Text_Lambda([Value](){return FText::FromString(Value());}).AutoWrapText(false)
				.WrapTextAt_Lambda([this,Small](){return Small?PeerWidth():OwnWidth();});};
			TSharedRef<SVerticalBox> Own=SNew(SVerticalBox);
            // Fixed text rows keep the bottom-anchored gauge still when text wraps or cancel appears.
            Own->AddSlot().AutoHeight().Padding(0,0,0,12)[SNew(SBox).Tag(TEXT("ProjectLoadingOwnTitle")).HeightOverride(36)[Text([](){return FString(TEXT("게임을 불러오는 중"));},24)]];
            Own->AddSlot().AutoHeight().Padding(0,0,0,8)[SNew(SBox).HeightOverride(56).Clipping(EWidgetClipping::ClipToBounds)[Text([this](){const auto S=State->Read();const FString Role=S.OwnRole.IsEmpty()?FString():TEXT(" · ")+S.OwnRole;return FString::Printf(TEXT("%s (나)%s — %d%%"),*S.OwnName,*Role,S.Progress);},22)]];
            Own->AddSlot().AutoHeight()[SNew(SBox).Tag(TEXT("ProjectLoadingOwnGauge")).HeightOverride(24)[SNew(SProgressBar).Style(&BarStyle).Percent_Lambda([this](){return TOptional<float>(State->Read().Progress/100.f);}).FillColorAndOpacity(FLinearColor(.66f,.25f,.12f))]];
            auto Footer=SNew(SHorizontalBox);
            auto StageText=Text([this](){const auto S=State->Read();return FString::Printf(TEXT("%s · %d초 경과"),*S.Stage,FMath::Max(0,int32(FPlatformTime::Seconds()-S.Started)));},16);
            StageText->SetWrapTextAt(0.f);StageText->SetAutoWrapText(true);
            Footer->AddSlot().FillWidth(1).VAlign(VAlign_Center)[StageText];
            Footer->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12,0,0,0)
            [SNew(SButton).Visibility_Lambda([this](){return State->Read().CanCancel?EVisibility::Visible:EVisibility::Hidden;})
			.OnClicked_Lambda([Cancel=Args._OnCancel](){Cancel.ExecuteIfBound();return FReply::Handled();})
			[Text([](){return FString(TEXT("세션 대기 취소"));},15)]];
            Own->AddSlot().AutoHeight().Padding(0,10,0,0)[SNew(SBox).HeightOverride(48).Clipping(EWidgetClipping::ClipToBounds)[Footer]];
			TSharedRef<SVerticalBox> Peers=SNew(SVerticalBox).Tag(TEXT("ProjectLoadingPeers"));
			for(int32 Index=0;Index<2;++Index)
			{
				auto Other=[this,Index]()->TOptional<FProjectLoadingParticipant>
				{auto S=State->Read();S.Participants.RemoveAll([&S](const auto& P){return P.UserId==S.OwnId || (S.OwnId.IsEmpty() && P.DisplayName==S.OwnName);});return S.Participants.IsValidIndex(Index)?TOptional<FProjectLoadingParticipant>(S.Participants[Index]):TOptional<FProjectLoadingParticipant>();};
                TSharedRef<SVerticalBox> Row=SNew(SVerticalBox).Visibility_Lambda([this,Other](){return State->Read().Multiplayer && Other().IsSet()?EVisibility::Visible:EVisibility::Hidden;});
                Row->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(40).Clipping(EWidgetClipping::ClipToBounds)[Text([Other](){const auto P=Other();return P.IsSet()?FString::Printf(TEXT("%s — %d%%"),*P->DisplayName,P->Progress):FString();},15,true)]];
				Row->AddSlot().AutoHeight().Padding(0,5,0,5)[SNew(SBox).HeightOverride(12)[SNew(SProgressBar).Style(&BarStyle).Percent_Lambda([Other](){const auto P=Other();return TOptional<float>(P.IsSet()?P->Progress/100.f:0.f);}).FillColorAndOpacity(FLinearColor(.45f,.46f,.48f))]];
                Row->AddSlot().AutoHeight().Padding(0,0,0,16)[SNew(SBox).HeightOverride(36)[Text([Other](){const auto P=Other();return P.IsSet()?FString(P->Progress==100?TEXT("준비 완료"):P->Progress>=70?TEXT("화면 준비 중"):TEXT("접속·맵 로딩 확인 대기")):FString();},12,true)]];
                Peers->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(114)[Row]];
			}
            // Affix modes: the mode title and every affix of this match, each with its group-coloured badge.
            TSharedRef<SVerticalBox> Affixes=SNew(SVerticalBox).Visibility_Lambda([this](){return State->ReadAffixes().IsActive()?EVisibility::Visible:EVisibility::Collapsed;});
            Affixes->AddSlot().AutoHeight().Padding(0,0,0,12)[SNew(STextBlock).Tag(TEXT("ProjectLoadingAffixTitle")).Font(FCoreStyle::GetDefaultFontStyle("Bold",20))
                .ColorAndOpacity(FLinearColor(.88f,.87f,.83f)).Text_Lambda([this](){return FText::FromString(State->ReadAffixes().ModeTitle());})];
            for(int32 Index=0;Index<ProjectAffixes::All().Num();++Index)
            {
                auto Info=[this,Index]()->const ProjectAffixes::FInfo*{const auto A=State->ReadAffixes();return A.Ids.IsValidIndex(Index)?ProjectAffixes::Find(A.Ids[Index]):nullptr;};
                Affixes->AddSlot().AutoHeight().Padding(0,0,0,10)
                [SNew(SHorizontalBox).Visibility_Lambda([Info](){return Info()?EVisibility::Visible:EVisibility::Collapsed;})
                    +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
                    [SNew(SBox).WidthOverride(44).HeightOverride(44)
                        [SNew(SBorder).Tag(TEXT("ProjectLoadingAffixIcon")).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).HAlign(HAlign_Center).VAlign(VAlign_Center)
                            .BorderBackgroundColor_Lambda([Info](){const auto* I=Info();return I?ProjectAffixes::GroupColor(I->Group):FLinearColor::Transparent;})
                            [SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",20)).ColorAndOpacity(FLinearColor(.06f,.06f,.06f))
                                .Text_Lambda([Info](){const auto* I=Info();return FText::FromString(I?I->Glyph:TEXT(""));})]]]
                    +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [SNew(SVerticalBox)
                        +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",17)).ColorAndOpacity(FLinearColor(.88f,.87f,.83f))
                            .Text_Lambda([Info](){const auto* I=Info();return FText::FromString(I?FString::Printf(TEXT("%s · %s"),I->Name,ProjectAffixes::GroupName(I->Group)):FString());})]
                        +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",13)).ColorAndOpacity(FLinearColor(.7f,.69f,.66f))
                            .AutoWrapText(true).Text_Lambda([Info](){const auto* I=Info();return FText::FromString(I?I->Summary:TEXT(""));})]]];
            }
			const TSharedRef<SWidget> Tip=SNew(STextBlock).Tag(TEXT("ProjectLoadingTip")).Text(FText::FromString(ManualLine(FMath::Rand()))).Font(FCoreStyle::GetDefaultFontStyle("Regular",16))
				.ColorAndOpacity(FLinearColor(.56f,.56f,.55f)).AutoWrapText(false).WrapTextAt_Lambda([this](){return MessageWidth()-48.f;}).Justification(ETextJustify::Center);
			TSharedRef<SOverlay> Layout=SNew(SOverlay)
				+SOverlay::Slot()[SNew(SMonitor).State(State)]
				+SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0,32,24,0)
				[SNew(SBox).WidthOverride_Lambda([this](){return FOptionalSize(AffixWidth());})[Affixes]]
				+SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(24,0,0,0)
				[SNew(SBox).WidthOverride_Lambda([this](){return FOptionalSize(PeerWidth());}).VAlign(VAlign_Center)
					.Padding_Lambda([this,Own,Peers]()
					{
						const float Height = static_cast<float>(GetCachedGeometry().GetLocalSize().Y);
						if (Height <= 0.f) return FMargin(0.f);
						const float PeerHeight = static_cast<float>(Peers->GetDesiredSize().Y);
						const float OwnTop = Height - OwnBottomInset - static_cast<float>(Own->GetDesiredSize().Y);
						const float CenteredPeerBottom = (Height + PeerHeight) * 0.5f;
						const float BottomPadding = CenteredPeerBottom - OwnTop + PeerTitleGap;
						return FMargin(0.f, 0.f, 0.f, FMath::Clamp(BottomPadding, 0.f, FMath::Max(0.f, (Height - PeerHeight) * 0.5f)));
					})[Peers]]
				+SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
				[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0,0,0,.92f)).Padding(FMargin(24,18)).HAlign(HAlign_Center)
                [SNew(SVerticalBox)+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[SNew(STextBlock).Tag(TEXT("ProjectLoadingMessage")).Text_Lambda([this](){return FText::FromString(State->Read().Multiplayer?TEXT("모든 참가자가 준비되면 시작됩니다."):TEXT("로딩중입니다. 잠시만 기다려주세요."));})
				.Font(FCoreStyle::GetDefaultFontStyle("Regular",23)).ColorAndOpacity(FLinearColor(.88f,.87f,.83f))
				.AutoWrapText(false).WrapTextAt_Lambda([this](){return MessageWidth()-48.f;}).Justification(ETextJustify::Center)]
				+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,16,0,0)[Tip]]]
				+SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(24,0,24,OwnBottomInset)
				[SNew(SBox).WidthOverride_Lambda([this](){return FOptionalSize(OwnWidth());})[Own]];
			ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor::Black)
				.Padding(0)[SNew(SBorder).Padding(0).BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
				.ColorAndOpacity_Lambda([this](){return FLinearColor(1,1,1,State->ContentOpacity(FPlatformTime::Seconds()));})[Layout]]];
		}
	private:
		static constexpr float OwnBottomInset = 32.f;
		static constexpr float PeerTitleGap = 12.f;

		float ScreenWidth() const {const float Width=float(GetCachedGeometry().GetLocalSize().X);return Width>0?Width:1280.f;}
		float PeerWidth() const {return FMath::Min(260.f,ScreenWidth()*.23f);}
		float AffixWidth() const {return FMath::Min(380.f,ScreenWidth()*.3f);}
        float MessageWidth() const {return State->Read().Multiplayer?FMath::Min(600.f,ScreenWidth()*.42f):OwnWidth();}
		float OwnWidth() const {return FMath::Min(900.f,FMath::Max(200.f,ScreenWidth()-48.f));}
		TSharedPtr<FProjectLoadingScreenState,ESPMode::ThreadSafe> State;
		FProgressBarStyle BarStyle;
	};
}

TSharedRef<SWidget> MakeProjectLoadingScreenWidget(TSharedPtr<FProjectLoadingScreenState,ESPMode::ThreadSafe> State,FSimpleDelegate OnCancel)
{return SNew(ProjectLoading::SScreen).State(State).OnCancel(OnCancel);}

bool UProjectLoadingScreenSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{return Super::ShouldCreateSubsystem(Outer) && !IsRunningDedicatedServer() && !IsRunningCommandlet();}
void UProjectLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);State=MakeShared<FProjectLoadingScreenState,ESPMode::ThreadSafe>();
	PreLoadHandle=FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this,&ThisClass::PreLoadMap);
	PostLoadHandle=FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this,&ThisClass::PostLoadMap);
	Ticker=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this,&ThisClass::TickLoading),.05f);
}
void UProjectLoadingScreenSubsystem::Deinitialize()
{
	CancelLoading();FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadHandle);FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	Super::Deinitialize();
}
bool UProjectLoadingScreenSubsystem::IsLoading() const {return State && State->Read().Active;}
void UProjectLoadingScreenSubsystem::SetMatchAffixes(const FProjectMatchAffixes& Affixes)
{if(State)State->SetAffixes(Affixes.IsValid()?Affixes:FProjectMatchAffixes());}

void UProjectLoadingScreenSubsystem::BeginLoading(bool Multiplayer)
{
	if(!State || IsRunningDedicatedServer() || (GetWorld() && GetWorld()->GetNetMode()==NM_DedicatedServer)) return;
	if(!IsLoading())
	{
		State->Begin(Multiplayer,FPlatformTime::Seconds());DepartureWorld=GetWorld();bAllowCurrentWorld=false;EpochId.Reset();
		WorldLoadingStartedAt=FPlatformTime::Seconds();bAwaitingServer=false;PreparationProgress=0;
		if(auto* Auth=GetGameInstance()->GetSubsystem<UProjectProject01AuthSubsystem>())
		{FScopeLock Lock(&State->Mutex);if(!Auth->GetSignedInDisplayName().IsEmpty())State->Data.OwnName=Auth->GetSignedInDisplayName();}
		if(Multiplayer)if(auto* Lobby=GetGameInstance()->GetSubsystem<UProjectProject01LobbySubsystem>();Lobby && Lobby->HasCurrentRoom())
		{FScopeLock Lock(&State->Mutex);for(const auto& P:Lobby->GetCurrentRoom().Members){FProjectLoadingParticipant Row;Row.UserId=P.UserId;Row.DisplayName=P.DisplayName;State->Data.Participants.Add(Row);}}
	}
	AttachOverlay();
}
void UProjectLoadingScreenSubsystem::ShowSessionPreparation(const FString& Stage,uint8 Progress,bool CanCancel,FSimpleDelegate OnCancel)
{
	const bool WasLoading=IsLoading();BeginLoading(true);if(!IsLoading())return;
	if(WasLoading && !bAwaitingServer)return; // A stale lobby poll must not restart an admitted connection.
	if(!bAwaitingServer || Progress>PreparationProgress)PhaseStartedAt=FPlatformTime::Seconds();
	if(bAwaitingServer && Progress<PreparationProgress)return;
	bAwaitingServer=true;PreparationProgress=Progress;PreparationCancelAction=OnCancel;
	State->Advance(FMath::Min<uint8>(Progress,15),Stage);
	{FScopeLock Lock(&State->Mutex);State->Data.CanCancel=CanCancel && PreparationCancelAction.IsBound();}
	if(auto* Lobby=GetGameInstance()->GetSubsystem<UProjectProject01LobbySubsystem>();Lobby && Lobby->HasCurrentRoom())
	{
		const FString Role=Lobby->GetCurrentRoom().AssignedRole;
		if(Role==TEXT("Mannequin") || Role==TEXT("Survivor"))
		{FScopeLock Lock(&State->Mutex);State->Data.OwnRole=Role==TEXT("Mannequin")?TEXT("마네킹"):TEXT("생존자");}
	}
}
void UProjectLoadingScreenSubsystem::RequestCancelPreparation()
{
	if(!bAwaitingServer || !State || !State->Read().CanCancel)return;
	{FScopeLock Lock(&State->Mutex);State->Data.CanCancel=false;State->Data.Stage=TEXT("세션 대기를 취소하는 중…");}
	PreparationCancelAction.ExecuteIfBound();
}
void UProjectLoadingScreenSubsystem::BeginServerTravel()
{
	BeginLoading(true);if(!State)return;
	bAwaitingServer=false;PreparationCancelAction.Unbind();WorldLoadingStartedAt=FPlatformTime::Seconds();
	{FScopeLock Lock(&State->Mutex);State->Data.CanCancel=false;}
	State->Advance(20,TEXT("게임 서버 접속 중…"));
}
void UProjectLoadingScreenSubsystem::AttachOverlay()
{
	if(!IsLoading())return;
	auto* Viewport=GetGameInstance()->GetGameViewportClient();if(!Viewport)return;
	if(AttachedViewport.Get()==Viewport && Overlay)return;
	if(auto* Old=AttachedViewport.Get();Old && Overlay)Old->RemoveViewportWidgetContent(Overlay.ToSharedRef());
	Overlay=MakeProjectLoadingScreenWidget(State,FSimpleDelegate::CreateUObject(this,&ThisClass::RequestCancelPreparation));
	Viewport->AddViewportWidgetContent(Overlay.ToSharedRef(),1000001);AttachedViewport=Viewport;
}
void UProjectLoadingScreenSubsystem::PreLoadMap(const FWorldContext& Context,const FString& Map)
{
	if(Context.OwningGameInstance!=GetGameInstance() || Context.RunAsDedicated)return;
	if(ProjectLoading::IsFrontEnd(Map)){CancelLoading();return;}
	BeginLoading(GetWorld() && GetWorld()->GetNetMode()==NM_Client);State->Advance(30,TEXT("맵을 읽는 중"));
	{FScopeLock Lock(&State->Mutex);State->Data.Map=Map;}
#if !UE_SERVER
	if(IsMoviePlayerEnabled() && GetMoviePlayer() && !GetMoviePlayer()->IsMovieCurrentlyPlaying())
	{
		FLoadingScreenAttributes Attributes;Attributes.bAutoCompleteWhenLoadingCompletes=true;Attributes.bMoviesAreSkippable=false;
		Attributes.bAllowEngineTick=false;Attributes.WidgetLoadingScreen=SNew(ProjectLoading::SScreen).State(State);
		GetMoviePlayer()->SetupLoadingScreen(Attributes);
	}
#endif
}
void UProjectLoadingScreenSubsystem::PostLoadMap(UWorld* World)
{
	if(!World || World->GetGameInstance()!=GetGameInstance())return;
	if(World->IsPlayingReplay()){CancelLoading();return;}
	if(ProjectLoading::IsFrontEnd(World->GetOutermost()->GetName())){CancelLoading();return;}
	if(!IsLoading())return;
	State->Advance(70,TEXT("맵 로딩 완료 · 플레이 화면 준비 중"));AttachOverlay();
}
void UProjectLoadingScreenSubsystem::BeginMultiplayerGate(const FString& Epoch,const FString& OwnId,const FString& OwnName,int32 Expected,bool Released)
{
	BeginLoading(true);EpochId=Epoch;bAllowCurrentWorld=true;
	if(bAwaitingServer){bAwaitingServer=false;WorldLoadingStartedAt=FPlatformTime::Seconds();}
	PreparationCancelAction.Unbind();
	FScopeLock Lock(&State->Mutex);State->Data.CanCancel=false;State->Data.Multiplayer=true;State->Data.Released=Released;State->Data.Expected=Expected;State->Data.OwnId=OwnId;
	if(!OwnName.IsEmpty())State->Data.OwnName=OwnName;
}
void UProjectLoadingScreenSubsystem::UpdateParticipants(const FString& Epoch,const TArray<FProjectLoadingParticipant>& Participants)
{
	if(!State || Epoch!=EpochId)return;FScopeLock Lock(&State->Mutex);
	for(const auto& P:Participants)
	{
		if(auto* Existing=State->Data.Participants.FindByPredicate([&](const auto& X){return X.UserId==P.UserId;}))*Existing=P;
		else State->Data.Participants.Add(P);
	}
}
void UProjectLoadingScreenSubsystem::ReleaseMultiplayerGate(const FString& Epoch)
{if(State && Epoch==EpochId){FScopeLock Lock(&State->Mutex);State->Data.Released=true;}}
void UProjectLoadingScreenSubsystem::NotifyViewReady()
{if(State)State->Advance(100,State->Read().Multiplayer?TEXT("준비 완료 · 다른 참가자를 기다리는 중"):TEXT("준비 완료"));}
uint8 UProjectLoadingScreenSubsystem::GetLocalProgress() const {return State?State->Read().Progress:0;}
bool UProjectLoadingScreenSubsystem::FinishPresentation(float RevealSeconds)
{
	if(!IsLoading())return false;if(bAwaitingServer)return true;
	PendingRevealSeconds=RevealSeconds;NotifyViewReady();State->TryClose(FPlatformTime::Seconds());return true;
}
void UProjectLoadingScreenSubsystem::CancelLoading()
{
	if(auto* Viewport=AttachedViewport.Get();Viewport && Overlay)Viewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
	AttachedViewport.Reset();Overlay.Reset();DepartureWorld.Reset();EpochId.Reset();bAllowCurrentWorld=false;
	bAwaitingServer=false;PreparationProgress=0;PhaseStartedAt=0;WorldLoadingStartedAt=0;PreparationCancelAction.Unbind();
	if(State){FScopeLock Lock(&State->Mutex);State->Data.Active=false;}
}
void UProjectLoadingScreenSubsystem::FailLoading(const FString& Message)
{
	CancelLoading();
	if(auto* Auth=GetGameInstance()->GetSubsystem<UProjectProject01AuthSubsystem>();Auth && Auth->IsSignedIn())Auth->InvalidateSessionFromServerFailure(Message);
	else if(auto* PC=GetGameInstance()->GetFirstLocalPlayerController())PC->ClientReturnToMainMenuWithTextReason(FText::FromString(Message));
}
bool UProjectLoadingScreenSubsystem::TickLoading(float Delta)
{
	if(!IsLoading())return true;AttachOverlay();const double Now=FPlatformTime::Seconds();auto Snapshot=State->Read();
	if(bAwaitingServer)
	{
		// Backend allocation already has 120s queue / 90s startup bounds. A short
		// grace lets its ordinary rollback arrive; never consume map-loading's timeout here.
		const double Limit=PreparationProgress>=15?20:PreparationProgress>=10?100:130;
		if(Now-PhaseStartedAt>Limit)FailLoading(TEXT("세션 또는 게임 서버 준비 시간이 초과되었습니다. 다시 로그인해 주세요."));
		return true;
	}
	if(Now-WorldLoadingStartedAt>120){FailLoading(TEXT("참가자 또는 맵 로딩 시간이 초과되었습니다. 다시 로그인해 주세요."));return true;}
	UWorld* World=GetWorld();
	if(World && (bAllowCurrentWorld || World!=DepartureWorld.Get()) && World->HasBegunPlay())
	{
		int32 Total=0,Ready=0;
		for(const auto* Level:World->GetStreamingLevels())if(IsValid(Level) && (Level->ShouldBeLoaded() || Level->ShouldBeVisible()))
		{++Total;if((!Level->ShouldBeLoaded() || Level->IsLevelLoaded()) && (!Level->ShouldBeVisible() || Level->IsLevelVisible()))++Ready;}
		State->Advance(uint8(70+(Total>0?20*Ready/Total:20)),TEXT("플레이 화면·시점 준비 중"));
	}
	if(Snapshot.Progress>=100)
	{
		State->TryClose(Now);Snapshot=State->Read();
		if(Snapshot.Closing && Now-Snapshot.ClosingAt>=.4)
		{
			const float Reveal=PendingRevealSeconds;CancelLoading();
			if(auto* GI=Cast<UProjectProject01GameInstance>(GetGameInstance()))GI->FadeEntireScreenFromBlack(Reveal);
		}
	}
	return true;
}
