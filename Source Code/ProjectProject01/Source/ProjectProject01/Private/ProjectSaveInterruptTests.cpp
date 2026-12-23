// Save interrupted by a killed process (2026-12-23 performance and stability checks).
// The writer keeps committing large checkpoints through the real async write path (WriteCheckpoint -> SaveGameAsync ->
// HandleAsyncSaveComplete) until an outside script kills the process. A fresh process then runs the reader, which must
// find a valid checkpoint at least as new as the last one the writer logged as committed. Both only run with
// -ProjectSaveInterrupt=<namespace>, inside that UUID-only test slot namespace; -ProjectSaveInterruptCleanup deletes it.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Kismet/GameplayStatics.h"
#include "ProjectProject01CheckpointStore.h"
#include "ProjectProject01GameInstance.h"
#include "ProjectProject01SaveSubsystem.h"
#include "ProjectProject01SinglePlayerSaveGame.h"

namespace ProjectSaveInterrupt
{
	bool Namespace(FString& Out)
	{
		return FParse::Value(FCommandLine::Get(), TEXT("ProjectSaveInterrupt="), Out) && Out.Len() == 32;
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectSaveInterruptWriterTest, "ProjectProject01.Save.InterruptWriter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FProjectSaveInterruptWriterTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	FString Namespace;
	if (ProjectSaveInterrupt::Namespace(Namespace) && FParse::Param(FCommandLine::Get(), TEXT("ProjectSaveInterruptWriter")))
	{
		Names.Add(TEXT("UntilKilled"));
		Parameters.Add(TEXT("UntilKilled"));
	}
}

bool FProjectSaveInterruptWriterTest::RunTest(const FString&)
{
	FString Namespace;
	if (!ProjectSaveInterrupt::Namespace(Namespace)) return false;
	auto* Instance = NewObject<UProjectProject01GameInstance>();
	auto* Store = NewObject<UProjectProject01SaveSubsystem>(Instance);
	Store->AddToRoot();
	Store->TestSlotNamespace = Namespace;
	const FString Base = Store->GetPrimarySlotName(1);
	struct FState { int64 Revision = 0; int64 Pending = -1; uint64 Generation = 0; int32 Committed = 0; FRandomStream Random{1234}; };
	const auto State = MakeShared<FState>();
	{
		const auto Current = ProjectCheckpointStore::SelectNewest(Base, [Store](const FString& Slot){ FString Error; return Store->LoadValidatedSlot(Slot, Error); });
		State->Revision = Current.Save ? Current.Save->SaveRevision : 0;
	}
	const double Deadline = FPlatformTime::Seconds() + 120.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Store, Base, State, Deadline]()
	{
		if (Store->bSaveInProgress) return FPlatformTime::Seconds() > Deadline;
		const auto Current = ProjectCheckpointStore::SelectNewest(Base, [Store](const FString& Slot){ FString Error; return Store->LoadValidatedSlot(Slot, Error); });
		if (State->Pending >= 0)
		{
			if (Current.Save && Current.Save->SaveRevision == State->Pending)
			{
				State->Revision = State->Pending;
				++State->Committed;
				AddInfo(FString::Printf(TEXT("[SaveInterrupt] Committed=%lld Slot=%s"), State->Revision, *Current.Slot));
				UE_LOG(LogTemp, Display, TEXT("[SaveInterrupt] Committed=%lld Slot=%s"), State->Revision, *Current.Slot);
				GLog->Flush();
			}
			State->Pending = -1;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			Store->RemoveFromRoot();
			return true;
		}
		// Next checkpoint: a large preview widens the file write so the outside kill often lands mid-write.
		auto* Save = NewObject<UProjectProject01SinglePlayerSaveGame>();
		Save->SavedMapPackageName = TEXT("/Game/SaveInterruptFixture");
		Save->SaveRevision = State->Revision + 1;
		Save->CheckpointId = FName(*FString::Printf(TEXT("Interrupt_%lld"), Save->SaveRevision));
		Save->SavedAtUtc = FDateTime::UtcNow();
		Save->LastPlayedAtUtc = Save->SavedAtUtc;
		TArray<uint8> Preview;
		Preview.SetNumUninitialized(8 * 1024 * 1024);
		for (int32 Index = 0; Index < Preview.Num(); Index += 4) *reinterpret_cast<uint32*>(&Preview[Index]) = State->Random.GetUnsignedInt();
		Store->bSaveInProgress = true;
		Store->PendingWriteSlot = ProjectCheckpointStore::NextWriteSlot(Base, Current);
		Store->PendingWriteSave = Save;
		Store->PendingSaveGeneration = ++State->Generation;
		State->Pending = Save->SaveRevision;
		Store->WriteCheckpoint(State->Generation, MoveTemp(Preview));
		return false;
	}));
	return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectSaveInterruptReaderTest, "ProjectProject01.Save.InterruptReader",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FProjectSaveInterruptReaderTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	FString Namespace;
	if (ProjectSaveInterrupt::Namespace(Namespace) && FParse::Param(FCommandLine::Get(), TEXT("ProjectSaveInterruptReader")))
	{
		Names.Add(TEXT("AfterKill"));
		Parameters.Add(TEXT("AfterKill"));
	}
}

bool FProjectSaveInterruptReaderTest::RunTest(const FString&)
{
	FString Namespace;
	if (!ProjectSaveInterrupt::Namespace(Namespace)) return false;
	auto* Instance = NewObject<UProjectProject01GameInstance>();
	auto* Store = NewObject<UProjectProject01SaveSubsystem>(Instance);
	Store->TestSlotNamespace = Namespace;
	const FString Base = Store->GetPrimarySlotName(1);
	int32 Valid = 0, Invalid = 0, Missing = 0;
	for (const FString& Slot : ProjectCheckpointStore::AllSlots(Base))
	{
		TArray<uint8> Bytes;
		if (!UGameplayStatics::LoadDataFromSlot(Bytes, Slot, 0)) { ++Missing; continue; }
		FString Error;
		if (Store->LoadValidatedSlot(Slot, Error)) ++Valid; else ++Invalid;
	}
	const auto Current = ProjectCheckpointStore::SelectNewest(Base, [Store](const FString& Slot){ FString Error; return Store->LoadValidatedSlot(Slot, Error); });
	const FProjectProject01SaveSlotInfo Info = Store->GetSaveSlotInfo(1);
	int64 Expected = 0;
	FParse::Value(FCommandLine::Get(), TEXT("ProjectSaveInterruptCommitted="), Expected);
	const int64 Recovered = Current.Save ? Current.Save->SaveRevision : 0;
	AddInfo(FString::Printf(TEXT("[SaveInterrupt] Recovered=%lld Expected>=%lld ValidGenerations=%d InvalidGenerations=%d Missing=%d Menu=%s"),
		Recovered, Expected, Valid, Invalid, Missing, *Info.CheckpointId.ToString()));
	TestNotNull(TEXT("A valid checkpoint survives the killed write"), Current.Save);
	TestTrue(TEXT("Nothing the writer reported as committed is lost"), Recovered >= Expected);
	TestTrue(TEXT("The slot list (fresh store, no in-memory pointer) shows the recovered checkpoint"),
		Info.bHasSave && Current.Save && Info.CheckpointId == Current.Save->CheckpointId);
	if (Current.Save) TestTrue(TEXT("The recovered checkpoint passes its integrity check"), Current.Save->HasValidIntegrity());
	if (FParse::Param(FCommandLine::Get(), TEXT("ProjectSaveInterruptCleanup")))
	{
		for (int32 Index = 1; Index <= 3; ++Index) Store->DeleteSaveSlot(Index);
	}
	return true;
}
#endif
