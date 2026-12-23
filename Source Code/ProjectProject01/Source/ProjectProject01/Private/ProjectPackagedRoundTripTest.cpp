// File: Source/ProjectProject01/Private/ProjectPackagedRoundTripTest.cpp
// Target: ProjectDFSD Development Win64
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MultiplayTestPlayerController.h"
#include "ProjectProject01AuthSubsystem.h"
#include "ProjectProject01LobbySubsystem.h"
#include "ProjectProject01LoginWidget.h"
#include "Components/ComboBoxString.h"
#include "UObject/UObjectIterator.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectPackagedRoundTripTest, "ProjectProject01.Multiplayer.PackagedRoundTrip",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FProjectPackagedRoundTripTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ProjectPackagedRoundTrip")))
	{
		Names.Add(TEXT("BotMatchAndLobby"));
		Parameters.Add(TEXT("BotMatchAndLobby"));
	}
}

bool FProjectPackagedRoundTripTest::RunTest(const FString&)
{
	const FString Account = FPlatformMisc::GetEnvironmentVariable(TEXT("PROJECT_QA_ROUND_TRIP_ACCOUNT"));
	const FString Password = FPlatformMisc::GetEnvironmentVariable(TEXT("PROJECT_QA_ROUND_TRIP_PASSWORD"));
	if (Account.IsEmpty() || Password.IsEmpty())
	{
		AddError(TEXT("Supply credentials for an isolated QA account via the test environment"));
		return false;
	}
	enum class EStep { OpenLogin, SignIn, OpenMatch, WaitForMatch, ReturnToLobby, VerifyLobby };
	struct FState
	{
		EStep Step = EStep::OpenLogin;
		FString BeforeRoom;
		bool bBotRoom = false;
		double ReturnRequestedAt = 0;
		double MatchBeganAt = 0;
	};
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 210;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, Account, Password]()
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Packaged round trip timed out at step %d"), static_cast<int32>(State->Step)));
			return true;
		}
		UWorld* World = GEngine ? GEngine->GetCurrentPlayWorld() : nullptr;
		if (!World || World->WorldType != EWorldType::Game || !World->HasBegunPlay()) return false;
		UGameInstance* Instance = World->GetGameInstance();
		auto* Auth = Instance ? Instance->GetSubsystem<UProjectProject01AuthSubsystem>() : nullptr;
		auto* Lobby = Instance ? Instance->GetSubsystem<UProjectProject01LobbySubsystem>() : nullptr;
		if (!Auth || !Lobby) return false;
		const FString Map = World->GetMapName();
		switch (State->Step)
		{
		case EStep::OpenLogin:
			if (!Auth->GetApiBaseUrlForAuthenticatedRequest().Equals(TEXT("http://127.0.0.1:5080")))
			{
				AddError(TEXT("Packaged round trip requires the isolated loopback backend"));
				return true;
			}
			State->Step = EStep::SignIn;
			if (!Map.EndsWith(TEXT("LoginLevel"))) UGameplayStatics::OpenLevel(World, TEXT("/Game/MyProject/Level/LoginLevel"));
			return false;
		case EStep::SignIn:
			if (!Map.EndsWith(TEXT("LoginLevel")) || !World->GetFirstPlayerController()) return false;
			State->Step = EStep::OpenMatch;
			Auth->Login(Account, Password);
			return false;
		case EStep::OpenMatch:
			if (!Map.EndsWith(TEXT("LobbyLevel")) || Auth->GetAuthState() != EProjectProject01AuthState::SignedIn) return false;
			// The lobby asks for the current room right after sign-in, and CreateBotMatch ignores calls while a request
			// is in flight. Wait for the lobby to settle, then confirm the request was actually sent.
			if (Lobby->IsRequestInFlight() || Lobby->HasCurrentRoom() || Lobby->IsMatchmaking()) return false;
			// Use the lobby screen's own one-click bot match path. Calling CreateBotMatch directly leaves an idle solo
			// bot room, and the lobby screen then leaves that room by design (LoginWidget: BotRoomIdle).
			{
				UProjectProject01LobbyWidget* LobbyWidget = nullptr;
				for (TObjectIterator<UProjectProject01LobbyWidget> It; It; ++It)
				{
					if (It->GetWorld() == World && It->IsInViewport()) { LobbyWidget = *It; break; }
				}
				if (!LobbyWidget) return false;
				UFunction* OpenBotMatch = LobbyWidget->FindFunction(TEXT("HandleBotMatchClicked"));
				UFunction* CreateBotMatch = LobbyWidget->FindFunction(TEXT("HandleBotMatchCreateClicked"));
				if (!TestNotNull(TEXT("Lobby bot match button handlers"), OpenBotMatch) || !CreateBotMatch) return true;
				LobbyWidget->ProcessEvent(OpenBotMatch, nullptr);
				auto Combo = [LobbyWidget](const TCHAR* Name)
				{
					const FObjectProperty* Property = FindFProperty<FObjectProperty>(UProjectProject01LobbyWidget::StaticClass(), Name);
					return Property ? Cast<UComboBoxString>(Property->GetObjectPropertyValue_InContainer(LobbyWidget)) : nullptr;
				};
				UComboBoxString* Role = Combo(TEXT("BotMatchRole"));
				UComboBoxString* Difficulty = Combo(TEXT("BotMatchDifficulty"));
				if (!TestNotNull(TEXT("Bot match role and difficulty choices"), Role) || !Difficulty) return true;
				Role->SetSelectedOption(TEXT("생존자"));
				Difficulty->SetSelectedIndex(2);
				AddInfo(TEXT("[PackagedRoundTrip] Authenticated lobby entered"));
				LobbyWidget->ProcessEvent(CreateBotMatch, nullptr);
			}
			// The button handler returns quietly while case records are being written; try again next frame (the deadline
			// still ends the test if the request never goes out).
			if (!Lobby->IsRequestInFlight()) return false;
			State->Step = EStep::WaitForMatch;
			return false;
		case EStep::WaitForMatch:
			if (Lobby->HasCurrentRoom())
			{
				State->BeforeRoom = Lobby->GetCurrentRoom().RoomId;
				State->bBotRoom = Lobby->GetCurrentRoom().bBotMatch;
			}
			if (World->GetNetMode() != NM_Client || State->BeforeRoom.IsEmpty()) return false;
			if (const auto* PC = Cast<AMultiplayTestPlayerController>(World->GetFirstPlayerController()))
			{
				if (PC->GetMatchPhase() != EMultiplayTestMatchPhase::InProgress) return false;
				AddInfo(TEXT("[PackagedRoundTrip] Dedicated connection admitted; authoritative match is in progress"));
				State->MatchBeganAt = FPlatformTime::Seconds();
				State->Step = EStep::ReturnToLobby;
			}
			return false;
		case EStep::ReturnToLobby:
			if (FPlatformTime::Seconds() - State->MatchBeganAt < 5.0 || Lobby->IsRequestInFlight()) return false;
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				auto* Menu = CreateWidget<UProjectProject01SessionMenuWidget>(PC);
				if (!TestNotNull(TEXT("Session menu for lobby return"), Menu)) return true;
				Menu->ConfigureForSession(true);
				Menu->AddToViewport(500);
				State->Step = EStep::VerifyLobby;
				State->ReturnRequestedAt = FPlatformTime::Seconds();
				Lobby->ReturnToRoom();
			}
			return false;
		case EStep::VerifyLobby:
			// A solo bot room exists only for its one match: leaving the match closes it and the player is back at the
			// bot match start screen (LoginWidget BotRoomIdle; the backend answers rooms/current with 404). A shared room
			// stays, so the player must be back in that same room with the match cleared.
			if (World->GetNetMode() != NM_Standalone || !Map.EndsWith(TEXT("LobbyLevel")) || Lobby->IsRequestInFlight() ||
				FPlatformTime::Seconds() - State->ReturnRequestedAt < 3.0 || (!State->bBotRoom && !Lobby->HasCurrentRoom())) return false;
			if (State->bBotRoom)
			{
				TestFalse(TEXT("The solo bot room closed after its only match"), Lobby->HasCurrentRoom());
			}
			else
			{
				TestEqual(TEXT("Authenticated account returned to the same room"), Lobby->GetCurrentRoom().RoomId, State->BeforeRoom);
				TestFalse(TEXT("Returning to room cleared the active match"), Lobby->GetCurrentRoom().bStarted);
			}
			TestTrue(TEXT("Authentication was retained"), Auth->GetAuthState() == EProjectProject01AuthState::SignedIn);
			AddInfo(FString::Printf(TEXT("[PackagedRoundTrip] Room=%s Bot=%d"), *State->BeforeRoom, State->bBotRoom ? 1 : 0));
			AddInfo(FString::Printf(TEXT("[PackagedRoundTrip] Lobby returned %.3fs after the match became active"),
				FPlatformTime::Seconds() - State->MatchBeganAt));
			return true;
		}
		return true;
	}));
	return true;
}
#endif
