// File: Source/ProjectProject01Editor/Private/ProjectEncryptedJoinLocalTest.cpp
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectProject01AuthSubsystem.h"
#include "ProjectProject01LobbySubsystem.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Guid.h"
#include "Settings/LevelEditorPlaySettings.h"

// UE 5.9 업그레이드 뒤 실제 암호화 접속을 끝까지 확인한다(로컬 전용, 필요할 때만 실행).
// 준비: MySQL(127.0.0.1:3307) + 백엔드(http://127.0.0.1:5080)를 켜고, 에디터를 이 인자로 실행한다.
//   -ini:Game:[/Script/ProjectProject01.ProjectProject01GameInstance]:SecurityApiBaseUrl=http://127.0.0.1:5080
// 흐름(실제 게임과 같은 코드): PIE 클라이언트 3개가 계정 등록 → 로그인 → 방 만들기 · 참가 · 준비 → 시작(백엔드가 에디터를
// 데디 서버로 띄움) → 확정 → 일회용 티켓과 AES-GCM 키 받기 → 로비 위젯과 같은 주소로 접속 → 각 클라이언트의
// 서버 연결이 암호화되었는지(UNetConnection::IsEncryptionEnabled) 확인. 티켓 · 키는 로그에 남기지 않는다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectEncryptedJoinLocalTest, "ProjectProject01.Editor.EncryptedJoinLocal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace EncryptedJoinTest
{
	constexpr int32 ClientCount = 3;

	struct FClient
	{
		int32 PIEInstance = INDEX_NONE;
		TWeakObjectPtr<UGameInstance> GameInstance;
		FString AccountId;
		FString DisplayName;
		bool bTravelled = false;
		bool bEncrypted = false;
	};

	UProjectProject01AuthSubsystem* Auth(const FClient& Client)
	{
		return Client.GameInstance.IsValid() ? Client.GameInstance->GetSubsystem<UProjectProject01AuthSubsystem>() : nullptr;
	}

	UProjectProject01LobbySubsystem* Lobby(const FClient& Client)
	{
		return Client.GameInstance.IsValid() ? Client.GameInstance->GetSubsystem<UProjectProject01LobbySubsystem>() : nullptr;
	}

	/** 이 PIE 번호의 현재 월드(접속 뒤에는 새 월드로 바뀐다). */
	UWorld* WorldOf(const FClient& Client)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.PIEInstance == Client.PIEInstance) return Context.World();
		}
		return nullptr;
	}
}

bool FProjectEncryptedJoinLocalTest::RunTest(const FString&)
{
	using namespace EncryptedJoinTest;
	if (!GEditor || GEditor->IsPlaySessionInProgress())
	{
		AddError(TEXT("Stop PIE before the encrypted join test"));
		return false;
	}
	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.EditorPlaySettings->SetPlayNumberOfClients(ClientCount); // 독립 실행 3개(같은 프로세스)
	Request.GlobalMapOverride = TEXT("/Game/MyProject/Level/LevelTest01"); // 로비 위젯이 없는 맵: 요청은 이 테스트만 보낸다
	Request.GameModeOverride = nullptr;
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();

	enum class EStep : uint8 { Boot, Register, Login, CreateRoom, JoinRoom, Ready, Start, Confirm, WaitStarted, Ticket, Travel, Verify };
	struct FState
	{
		EStep Step = EStep::Boot;
		double StepAt = 0.0;
		double NextPollAt = 0.0;
		TArray<FClient> Clients;
		FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10).ToLower();
		FString RoomCode;
		FString RoomId;
	};
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 600.0;

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline]()
	{
		auto End = [this]()
		{
			GEditor->RequestEndPlayMap();
			const double Stop = FPlatformTime::Seconds() + 30.0;
			AddCommand(new FFunctionLatentCommand([this, Stop]()
			{
				if (!GEditor->IsPlaySessionInProgress()) return true;
				if (FPlatformTime::Seconds() < Stop) return false;
				AddError(TEXT("Encrypted join PIE failed to stop"));
				return true;
			}));
			return true;
		};
		const double Now = FPlatformTime::Seconds();
		auto Go = [State, Now](const EStep Next) { State->Step = Next; State->StepAt = Now; State->NextPollAt = 0.0; };
		auto AllIdle = [State]()
		{
			for (const FClient& Client : State->Clients)
			{
				if (const auto* L = Lobby(Client); !L || L->IsRequestInFlight()) return false;
			}
			return true;
		};
		// 단계마다 상한: 서버가 뜨기를 기다리는 단계는 5분, 나머지는 2분. 멈춘 단계를 바로 알 수 있게 한다.
		const double StepLimit = (State->Step == EStep::Confirm || State->Step == EStep::WaitStarted) ? 300.0 : 120.0;
		if (Now > Deadline || (State->Step != EStep::Boot && State->StepAt > 0.0 && Now - State->StepAt > StepLimit))
		{
			FString Phases;
			for (const FClient& Client : State->Clients)
			{
				const auto* A = Auth(Client);
				const UWorld* ClientWorld = WorldOf(Client);
				if (const auto* L = Lobby(Client)) Phases += FString::Printf(TEXT(" [%d] auth=%d signedIn=%d map=%s room=%d started=%d phase=%s"),
					Client.PIEInstance, A ? static_cast<int32>(A->GetAuthState()) : -1, A ? A->IsSignedIn() : false,
					ClientWorld ? *ClientWorld->GetMapName() : TEXT("-"), !L->GetCurrentRoom().RoomId.IsEmpty(),
					L->GetCurrentRoom().bStarted, *L->GetCurrentRoom().SessionWaitPhase);
			}
			AddError(FString::Printf(TEXT("Encrypted join test timed out at step %d.%s"), static_cast<int32>(State->Step), *Phases));
			return End();
		}

		switch (State->Step)
		{
		case EStep::Boot:
		{
			TArray<FClient> Found;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType != EWorldType::PIE || !Context.World() || !Context.World()->HasBegunPlay() || !Context.OwningGameInstance) continue;
				FClient Client;
				Client.PIEInstance = Context.PIEInstance;
				Client.GameInstance = Context.OwningGameInstance;
				Found.Add(Client);
			}
			if (Found.Num() < ClientCount) return false;
			Found.Sort([](const FClient& A, const FClient& B) { return A.PIEInstance < B.PIEInstance; });
			for (int32 Index = 0; Index < ClientCount; ++Index)
			{
				Found[Index].AccountId = FString::Printf(TEXT("enc%d_%s"), Index, *State->Suffix);
				Found[Index].DisplayName = FString::Printf(TEXT("Enc%d_%s"), Index, *State->Suffix);
			}
			Found.SetNum(ClientCount);
			State->Clients = MoveTemp(Found);
			for (const FClient& Client : State->Clients)
			{
				// 인증 · 로비는 게임 인스턴스와 따로 API 주소를 갖는다(설정은 팀 VPN 주소). 테스트용 함수로 로컬 백엔드를 쓴다.
				// 로비 주소가 정확히 http://127.0.0.1:5080이어야 시작할 때 에디터가 데디 서버 운영을 켠다(PrepareEditorLocalServer).
				auto* A = Auth(Client);
				auto* L = Lobby(Client);
				if (!A || !L || !A->ConfigureLocalTestApiEndpoint(TEXT("http://127.0.0.1:5080")) ||
					!L->ConfigureLocalTestApiEndpoint(TEXT("http://127.0.0.1:5080")))
				{
					AddError(FString::Printf(TEXT("Client %d could not switch auth/lobby to the local backend"), Client.PIEInstance));
					return End();
				}
				A->RegisterAccount(Client.AccountId, FString::Printf(TEXT("Enc!%sAa7"), *State->Suffix), Client.DisplayName);
			}
			UE_LOG(LogTemp, Display, TEXT("[EncJoin] Registering %d test accounts (suffix %s)"), ClientCount, *State->Suffix);
			Go(EStep::Register);
			return false;
		}
		case EStep::Register:
			// 백엔드는 등록만 하고 로그인은 따로 받는다(registrationOnly). 등록 요청이 끝나 다시 SignedOut이 되면 로그인한다.
			if (Now - State->StepAt < 0.5) return false;
			for (const FClient& Client : State->Clients)
			{
				if (const auto* A = Auth(Client); !A || A->GetAuthState() != EProjectProject01AuthState::SignedOut) return false;
			}
			for (const FClient& Client : State->Clients)
			{
				Auth(Client)->Login(Client.AccountId, FString::Printf(TEXT("Enc!%sAa7"), *State->Suffix));
			}
			UE_LOG(LogTemp, Display, TEXT("[EncJoin] Accounts registered; signing in"));
			Go(EStep::Login);
			return false;
		case EStep::Login:
		{
			// 직전 요청과 겹쳐 로그인이 시작되지 못한 클라이언트는(SignedOut 그대로) 사람처럼 5초 뒤 다시 로그인한다.
			bool bAllSignedIn = true;
			for (const FClient& Client : State->Clients)
			{
				auto* A = Auth(Client);
				if (A && A->IsSignedIn()) continue;
				bAllSignedIn = false;
				if (A && A->GetAuthState() == EProjectProject01AuthState::SignedOut && Now - State->StepAt > 5.0 && Now >= State->NextPollAt)
				{
					A->Login(Client.AccountId, FString::Printf(TEXT("Enc!%sAa7"), *State->Suffix));
					UE_LOG(LogTemp, Display, TEXT("[EncJoin] Client %d login retried"), Client.PIEInstance);
				}
			}
			if (!bAllSignedIn)
			{
				if (Now >= State->NextPollAt && Now - State->StepAt > 5.0) State->NextPollAt = Now + 5.0;
				return false;
			}
		}
			UE_LOG(LogTemp, Display, TEXT("[EncJoin] All accounts signed in"));
			Lobby(State->Clients[0])->CreateRoom(FString::Printf(TEXT("Enc-%s"), *State->Suffix), false, TEXT("EncRoom!1"));
			Go(EStep::CreateRoom);
			return false;
		case EStep::CreateRoom:
		{
			const auto& Room = Lobby(State->Clients[0])->GetCurrentRoom();
			if (Room.RoomId.IsEmpty() || Room.JoinCode.IsEmpty() || !AllIdle()) return false;
			State->RoomId = Room.RoomId;
			State->RoomCode = Room.JoinCode;
			for (int32 Index = 1; Index < ClientCount; ++Index) Lobby(State->Clients[Index])->JoinRoom(State->RoomCode, TEXT("EncRoom!1"));
			UE_LOG(LogTemp, Display, TEXT("[EncJoin] Room created; two players joining"));
			Go(EStep::JoinRoom);
			return false;
		}
		case EStep::JoinRoom:
			for (int32 Index = 1; Index < ClientCount; ++Index)
			{
				if (Lobby(State->Clients[Index])->GetCurrentRoom().RoomId != State->RoomId) return false;
			}
			if (!AllIdle()) return false;
			for (int32 Index = 1; Index < ClientCount; ++Index) Lobby(State->Clients[Index])->SetReady(true);
			Go(EStep::Ready);
			return false;
		case EStep::Ready:
			if (!AllIdle() || Now - State->StepAt < 2.0) return false;
			// 로컬 백엔드를 쓰면 시작 요청 전에 에디터가 백엔드에 "에디터 데디 서버" 운영을 켠다(PrepareEditorLocalServer).
			Lobby(State->Clients[0])->StartRoom();
			UE_LOG(LogTemp, Display, TEXT("[EncJoin] Start requested"));
			Go(EStep::Start);
			return false;
		case EStep::Start:
			// 실제 로비처럼 5초 카운트다운 뒤 확정한다.
			if (!AllIdle() || Now - State->StepAt < 5.5) return false;
			Lobby(State->Clients[0])->ConfirmStartRoom();
			Go(EStep::Confirm);
			return false;
		case EStep::Confirm:
		case EStep::WaitStarted:
		{
			// 백엔드가 에디터를 데디 서버로 띄우고 준비될 때까지 방 상태를 2초마다 새로 읽는다(에디터 서버는 1–2분 걸릴 수 있다).
			bool bAllStarted = true;
			for (const FClient& Client : State->Clients)
			{
				const auto& Room = Lobby(Client)->GetCurrentRoom();
				bAllStarted &= Room.bStarted && !Room.AssignedRole.IsEmpty() && !Room.TravelUrl.IsEmpty();
			}
			if (bAllStarted && AllIdle())
			{
				UE_LOG(LogTemp, Display, TEXT("[EncJoin] Match started; requesting one-time tickets"));
				for (const FClient& Client : State->Clients) Lobby(Client)->RequestGameJoinTicket();
				Go(EStep::Ticket);
				return false;
			}
			if (Now >= State->NextPollAt && AllIdle())
			{
				for (const FClient& Client : State->Clients) Lobby(Client)->RefreshCurrentRoom();
				State->NextPollAt = Now + 2.0;
				State->Step = EStep::WaitStarted;
			}
			return false;
		}
		case EStep::Ticket:
		{
			bool bAllTickets = true;
			for (const FClient& Client : State->Clients) bAllTickets &= Lobby(Client)->HasGameJoinTicketForCurrentRoom();
			if (!bAllTickets)
			{
				// 세션이 아직 준비 중이면 티켓 요청이 거절될 수 있어 3초마다 다시 요청한다.
				if (AllIdle() && Now >= State->NextPollAt)
				{
					for (const FClient& Client : State->Clients)
					{
						if (!Lobby(Client)->HasGameJoinTicketForCurrentRoom()) Lobby(Client)->RequestGameJoinTicket();
					}
					State->NextPollAt = Now + 3.0;
				}
				return false;
			}
			// 로비 위젯(UProjectProject01LobbyWidget)과 같은 접속 주소. 티켓은 로그에 남기지 않는다.
			for (FClient& Client : State->Clients)
			{
				const auto* L = Lobby(Client);
				UWorld* World = WorldOf(Client);
				APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
				if (!Controller) { AddError(TEXT("A PIE client has no player controller for travel")); return End(); }
				const FString Url = FString::Printf(TEXT("%s?EncryptionToken=%s?GameTicket=%s?LobbyRoomId=%s?MatchId=%s"),
					*L->GetGameTicketTravelUrl(), *L->GetGameJoinTicket(), *L->GetGameJoinTicket(), *L->GetGameTicketRoomId(),
					*L->GetGameTicketMatchId());
				UE_LOG(LogTemp, Display, TEXT("[EncJoin] Client %d (%s) travelling to the session"), Client.PIEInstance, *L->GetGameTicketRole());
				Controller->ClientTravel(Url, TRAVEL_Absolute);
				Client.bTravelled = true;
			}
			Go(EStep::Verify);
			return false;
		}
		case EStep::Verify:
		{
			bool bAllEncrypted = true;
			for (FClient& Client : State->Clients)
			{
				const UWorld* World = WorldOf(Client);
				const UNetDriver* Driver = World ? World->GetNetDriver() : nullptr;
				const UNetConnection* Connection = Driver ? Driver->ServerConnection.Get() : nullptr;
				const bool bInMatch = World && World->GetNetMode() == NM_Client && World->GetMapName().Contains(TEXT("MultiplayTest")) &&
					Connection && Connection->GetConnectionState() == USOCK_Open;
				Client.bEncrypted = bInMatch && Connection->IsEncryptionEnabled();
				bAllEncrypted &= Client.bEncrypted;
			}
			if (!bAllEncrypted && Now - State->StepAt < 120.0) return false;
			for (const FClient& Client : State->Clients)
			{
				UE_LOG(LogTemp, Display, TEXT("[EncJoin] Client %d encrypted=%d"), Client.PIEInstance, Client.bEncrypted);
				TestTrue(FString::Printf(TEXT("Client %d joined the dedicated server over an AES-GCM encrypted connection"),
					Client.PIEInstance), Client.bEncrypted);
			}
			return End();
		}
		}
		return false;
	}));
	return true;
}
#endif
