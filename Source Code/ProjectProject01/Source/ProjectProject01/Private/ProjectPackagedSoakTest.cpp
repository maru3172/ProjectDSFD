// File: Source/ProjectProject01/Private/ProjectPackagedSoakTest.cpp
// Target: ProjectDFSD Development Win64
// Long-run check in one packaged client process (2026-12-23 performance and stability checks): sign in once, then repeat
// lobby UI open/close, a one-click bot match on the dedicated server, and the return to the lobby. Each cycle logs memory,
// live UObject count, match connect time, lobby return time and the lobby panel open/close times.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Components/ComboBoxString.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MultiplayTestPlayerController.h"
#include "ProjectProject01AuthSubsystem.h"
#include "ProjectProject01LobbySubsystem.h"
#include "ProjectProject01LoginWidget.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectIterator.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectPackagedSoakTest, "ProjectProject01.Multiplayer.PackagedSoak",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FProjectPackagedSoakTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ProjectPackagedSoak")))
	{
		Names.Add(TEXT("RepeatedMatches"));
		Parameters.Add(TEXT("RepeatedMatches"));
	}
}

bool FProjectPackagedSoakTest::RunTest(const FString&)
{
	const FString Account = FPlatformMisc::GetEnvironmentVariable(TEXT("PROJECT_QA_ROUND_TRIP_ACCOUNT"));
	const FString Password = FPlatformMisc::GetEnvironmentVariable(TEXT("PROJECT_QA_ROUND_TRIP_PASSWORD"));
	if (Account.IsEmpty() || Password.IsEmpty())
	{
		AddError(TEXT("Supply credentials for an isolated QA account via the test environment"));
		return false;
	}
	int32 Cycles = 8;
	FParse::Value(FCommandLine::Get(), TEXT("ProjectPackagedSoakCycles="), Cycles);
	Cycles = FMath::Clamp(Cycles, 1, 50);
	enum class EStep { OpenLogin, SignIn, Lobby, WaitForMatch, PlayMatch, WaitForLobby, Done };
	struct FState
	{
		EStep Step = EStep::OpenLogin;
		int32 Cycle = 0;
		double CreatedAt = 0, MatchBeganAt = 0, ReturnRequestedAt = 0, LobbyArrivedAt = 0;
		double ConnectMs = 0;
		double FirstUsedMB = 0;
	};
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 120.0 + 90.0 * Cycles;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, Account, Password, Cycles]()
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Packaged soak timed out at cycle %d step %d"), State->Cycle, static_cast<int32>(State->Step)));
			return true;
		}
		UWorld* World = GEngine ? GEngine->GetCurrentPlayWorld() : nullptr;
		if (!World || World->WorldType != EWorldType::Game || !World->HasBegunPlay()) return false;
		UGameInstance* Instance = World->GetGameInstance();
		auto* Auth = Instance ? Instance->GetSubsystem<UProjectProject01AuthSubsystem>() : nullptr;
		auto* Lobby = Instance ? Instance->GetSubsystem<UProjectProject01LobbySubsystem>() : nullptr;
		if (!Auth || !Lobby) return false;
		const FString Map = World->GetMapName();
		const auto FindLobbyWidget = [World]() -> UProjectProject01LobbyWidget*
		{
			for (TObjectIterator<UProjectProject01LobbyWidget> It; It; ++It)
				if (It->GetWorld() == World && It->IsInViewport()) return *It;
			return nullptr;
		};
		switch (State->Step)
		{
		case EStep::OpenLogin:
			State->Step = EStep::SignIn;
			if (!Map.EndsWith(TEXT("LoginLevel"))) UGameplayStatics::OpenLevel(World, TEXT("/Game/MyProject/Level/LoginLevel"));
			return false;
		case EStep::SignIn:
			if (!Map.EndsWith(TEXT("LoginLevel")) || !World->GetFirstPlayerController()) return false;
			State->Step = EStep::Lobby;
			Auth->Login(Account, Password);
			return false;
		case EStep::Lobby:
		{
			if (!Map.EndsWith(TEXT("LobbyLevel")) || Auth->GetAuthState() != EProjectProject01AuthState::SignedIn) return false;
			if (Lobby->IsRequestInFlight() || Lobby->HasCurrentRoom() || Lobby->IsMatchmaking()) return false;
			UProjectProject01LobbyWidget* Widget = FindLobbyWidget();
			if (!Widget) return false;
			UFunction* Open = Widget->FindFunction(TEXT("HandleBotMatchClicked"));
			UFunction* Back = Widget->FindFunction(TEXT("HandleBotMatchBackClicked"));
			UFunction* Create = Widget->FindFunction(TEXT("HandleBotMatchCreateClicked"));
			if (!TestTrue(TEXT("Lobby bot match handlers"), Open && Back && Create)) return true;
			// Lobby UI: open and close the bot match panel 20 times, timing each call on the game thread.
			double OpenSum = 0, OpenMax = 0, CloseSum = 0, CloseMax = 0;
			for (int32 Index = 0; Index < 20; ++Index)
			{
				const double A = FPlatformTime::Seconds(); Widget->ProcessEvent(Open, nullptr);
				const double B = FPlatformTime::Seconds(); Widget->ProcessEvent(Back, nullptr);
				const double C = FPlatformTime::Seconds();
				OpenSum += B - A; OpenMax = FMath::Max(OpenMax, B - A); CloseSum += C - B; CloseMax = FMath::Max(CloseMax, C - B);
			}
			const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
			const double UsedMB = Memory.UsedPhysical / (1024.0 * 1024.0);
			if (State->Cycle == 0) State->FirstUsedMB = UsedMB;
			AddInfo(FString::Printf(TEXT("[PackagedSoak] Cycle=%d LobbyUsedMB=%.1f DeltaMB=%.1f Objects=%d PanelOpenAvgMs=%.3f PanelOpenMaxMs=%.3f PanelCloseAvgMs=%.3f PanelCloseMaxMs=%.3f"),
				State->Cycle, UsedMB, UsedMB - State->FirstUsedMB, GUObjectArray.GetObjectArrayNumMinusAvailable(),
				OpenSum * 50.0, OpenMax * 1000.0, CloseSum * 50.0, CloseMax * 1000.0));
			if (State->Cycle >= Cycles) { State->Step = EStep::Done; return true; }
			Widget->ProcessEvent(Open, nullptr);
			auto Combo = [Widget](const TCHAR* Name)
			{
				const FObjectProperty* Property = FindFProperty<FObjectProperty>(UProjectProject01LobbyWidget::StaticClass(), Name);
				return Property ? Cast<UComboBoxString>(Property->GetObjectPropertyValue_InContainer(Widget)) : nullptr;
			};
			UComboBoxString* Role = Combo(TEXT("BotMatchRole"));
			UComboBoxString* Difficulty = Combo(TEXT("BotMatchDifficulty"));
			if (!TestNotNull(TEXT("Bot match choices"), Role) || !Difficulty) return true;
			Role->SetSelectedOption(TEXT("생존자"));
			Difficulty->SetSelectedIndex(2);
			Widget->ProcessEvent(Create, nullptr);
			if (!Lobby->IsRequestInFlight()) return false; // records still writing: try next frame
			State->CreatedAt = FPlatformTime::Seconds();
			State->Step = EStep::WaitForMatch;
			return false;
		}
		case EStep::WaitForMatch:
			if (World->GetNetMode() != NM_Client) return false;
			if (const auto* PC = Cast<AMultiplayTestPlayerController>(World->GetFirstPlayerController()))
			{
				if (PC->GetMatchPhase() != EMultiplayTestMatchPhase::InProgress) return false;
				State->MatchBeganAt = FPlatformTime::Seconds();
				State->ConnectMs = (State->MatchBeganAt - State->CreatedAt) * 1000.0;
				State->Step = EStep::PlayMatch;
			}
			return false;
		case EStep::PlayMatch:
			if (FPlatformTime::Seconds() - State->MatchBeganAt < 5.0 || Lobby->IsRequestInFlight()) return false;
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				auto* Menu = CreateWidget<UProjectProject01SessionMenuWidget>(PC);
				if (!TestNotNull(TEXT("Session menu for lobby return"), Menu)) return true;
				Menu->ConfigureForSession(true);
				Menu->AddToViewport(500);
				State->ReturnRequestedAt = FPlatformTime::Seconds();
				State->Step = EStep::WaitForLobby;
				Lobby->ReturnToRoom();
			}
			return false;
		case EStep::WaitForLobby:
			if (State->LobbyArrivedAt == 0 && World->GetNetMode() == NM_Standalone && Map.EndsWith(TEXT("LobbyLevel"))) State->LobbyArrivedAt = FPlatformTime::Seconds();
			if (World->GetNetMode() != NM_Standalone || !Map.EndsWith(TEXT("LobbyLevel")) || Lobby->IsRequestInFlight() ||
				FPlatformTime::Seconds() - State->ReturnRequestedAt < 3.0) return false;
			TestFalse(TEXT("The solo bot room closed after its only match"), Lobby->HasCurrentRoom());
			TestTrue(TEXT("Authentication was retained"), Auth->GetAuthState() == EProjectProject01AuthState::SignedIn);
			AddInfo(FString::Printf(TEXT("[PackagedSoak] Cycle=%d ConnectMs=%.0f ReturnToLobbyMs=%.0f"),
				State->Cycle + 1, State->ConnectMs, (State->LobbyArrivedAt - State->ReturnRequestedAt) * 1000.0));
			State->LobbyArrivedAt = 0;
			++State->Cycle;
			State->Step = EStep::Lobby;
			return false;
		case EStep::Done:
			return true;
		}
		return true;
	}));
	return true;
}
#endif
