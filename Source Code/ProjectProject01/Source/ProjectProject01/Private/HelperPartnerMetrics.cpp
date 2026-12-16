// File: Source/ProjectProject01/Private/HelperPartnerMetrics.cpp
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9

#include "HelperPartnerMetrics.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

void FHelperPartnerMetrics::Begin(const EHelperPartnerMode InStartMode, const int32 InStartDeathCount)
{
	*this = FHelperPartnerMetrics();
	bStarted = true;
	StartMode = InStartMode;
	LastDeathCount = InStartDeathCount;
}

void FHelperPartnerMetrics::NoteDeathCount(const int32 CurrentDeathCount)
{
	if (!bStarted)
	{
		return;
	}
	if (CurrentDeathCount < LastDeathCount)
	{
		DeathsLost += LastDeathCount - CurrentDeathCount;
	}
	LastDeathCount = CurrentDeathCount;
}

void FHelperPartnerMetrics::AddSample(const FHelperPartnerSample& Sample)
{
	const double Dt = FMath::Max(0.0f, Sample.DeltaSeconds);
	if (!bStarted || Dt <= 0.0)
	{
		return;
	}

	(Sample.Mode == EHelperPartnerMode::SimpleFollow ? SimpleSeconds : ReactiveSeconds) += Dt;

	if (Sample.bBlindThreat)
	{
		BlindThreatSeconds += Dt;
		if (Sample.bBlindThreatCovered)
		{
			CoveredSeconds += Dt;
		}
	}

	// 이탈: 멀거나 안 보이는 상태가 잠깐(3초 미만) 생기는 것은 모퉁이를 도는 정도라 세지 않는다.
	const bool bFar = Sample.PartnerDistance > SeparationDistance || !Sample.bPartnerInLineOfSight;
	bool bJustSeparated = false;
	if (bFar)
	{
		FarSeconds += Dt;
		if (!bSeparated && FarSeconds >= SeparationHoldSeconds)
		{
			bSeparated = true;
			bJustSeparated = true;
			++SeparationCount;
		}
	}
	else
	{
		FarSeconds = 0.0;
		if (bSeparated && Sample.PartnerDistance <= RejoinDistance)
		{
			bSeparated = false;
		}
	}
	// 이탈 시간은 3초가 찬 다음 측정부터 센다(그 전 3초는 이탈 판정을 기다린 시간).
	if (bSeparated && !bJustSeparated)
	{
		SeparatedSeconds += Dt;
	}

	// 뒤돌아봄: 120도 이상 돌아간 순간 한 번 세고, 60도 안으로 돌아와야 다음을 센다(경계에서 흔들려도 한 번).
	if (Sample.LookAngleFromMovementDegrees >= 0.0f)
	{
		if (!bLookingBack && Sample.LookAngleFromMovementDegrees >= LookBackDegrees)
		{
			bLookingBack = true;
			++LookBackCount;
		}
		else if (bLookingBack && Sample.LookAngleFromMovementDegrees <= LookForwardDegrees)
		{
			bLookingBack = false;
		}
	}
}

const TCHAR* FHelperPartnerMetrics::ModeName(const EHelperPartnerMode Mode)
{
	return Mode == EHelperPartnerMode::SimpleFollow ? TEXT("SimpleFollow") : TEXT("Reactive");
}

FString FHelperPartnerMetrics::CsvHeader()
{
	return TEXT("Timestamp,Map,StartMode,EndMode,ModeSwitches,ReactiveSec,SimpleSec,DurationSec,Result,")
		TEXT("BlindThreatSec,CoveredSec,CoverPercent,SeparationCount,SeparatedSec,LookBackCount,DeathsLost");
}

FString FHelperPartnerMetrics::ToCsvRow(const FString& Timestamp, const FString& MapName,
	const EHelperPartnerMode EndMode, const FString& Result) const
{
	const double CoverPercent = BlindThreatSeconds > 0.0 ? 100.0 * CoveredSeconds / BlindThreatSeconds : 0.0;
	// 지도 이름이나 결과에 쉼표가 들어가도 열이 밀리지 않게 바꾼다.
	const auto Clean = [](FString Value) { return Value.Replace(TEXT(","), TEXT(" ")); };
	return FString::Printf(TEXT("%s,%s,%s,%s,%d,%.1f,%.1f,%.1f,%s,%.1f,%.1f,%.1f,%d,%.1f,%d,%d"),
		*Clean(Timestamp), *Clean(MapName), ModeName(StartMode), ModeName(EndMode), ModeSwitches,
		ReactiveSeconds, SimpleSeconds, GetDurationSeconds(), *Clean(Result),
		BlindThreatSeconds, CoveredSeconds, CoverPercent, SeparationCount, SeparatedSeconds, LookBackCount, DeathsLost);
}

bool FHelperPartnerMetrics::AppendRow(const FString& FilePath, const FString& Row)
{
	IFileManager& Files = IFileManager::Get();
	const bool bNewFile = !Files.FileExists(*FilePath);
	if (bNewFile)
	{
		Files.MakeDirectory(*FPaths::GetPath(FilePath), true);
	}
	const FString Text = (bNewFile ? CsvHeader() + LINE_TERMINATOR : FString()) + Row + LINE_TERMINATOR;
	// 엑셀에서 바로 열리도록 UTF-8로 쓴다(새 파일만 BOM 포함).
	return FFileHelper::SaveStringToFile(Text, *FilePath,
		bNewFile ? FFileHelper::EEncodingOptions::ForceUTF8 : FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&Files, bNewFile ? FILEWRITE_None : FILEWRITE_Append);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectProject01HelperPartnerMetricsTest,
	"ProjectProject01.Helper.PartnerMetrics", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01HelperPartnerMetricsTest::RunTest(const FString&)
{
	FHelperPartnerMetrics Metrics;
	FHelperPartnerSample Sample;
	Sample.DeltaSeconds = 0.5f;
	Sample.PartnerDistance = 500.0f;
	Metrics.AddSample(Sample);
	TestEqual(TEXT("Samples before Begin are ignored"), Metrics.GetDurationSeconds(), 0.0);

	Metrics.Begin(EHelperPartnerMode::Reactive, 3);

	// 사각지대: 1초 위협, 그중 0.5초 파트너가 덮음.
	Sample.bBlindThreat = true;
	Sample.bBlindThreatCovered = true;
	Metrics.AddSample(Sample);
	Sample.bBlindThreatCovered = false;
	Metrics.AddSample(Sample);
	Sample.bBlindThreat = false;
	TestEqual(TEXT("Blind threat time adds up"), Metrics.GetBlindThreatSeconds(), 1.0);
	TestEqual(TEXT("Only covered threat time counts as cover"), Metrics.GetCoveredSeconds(), 0.5);

	// 이탈: 2.5초 멀어졌다 돌아오면 세지 않고, 3초 이어지면 한 번만 센다.
	Sample.PartnerDistance = 2000.0f;
	for (int32 Index = 0; Index < 5; ++Index) Metrics.AddSample(Sample);
	Sample.PartnerDistance = 500.0f;
	Metrics.AddSample(Sample);
	TestEqual(TEXT("A short gap under 3 s is not a separation"), Metrics.GetSeparationCount(), 0);
	Sample.bPartnerInLineOfSight = false;
	for (int32 Index = 0; Index < 10; ++Index) Metrics.AddSample(Sample);
	TestEqual(TEXT("Losing sight for 3 s or more is one separation"), Metrics.GetSeparationCount(), 1);
	TestEqual(TEXT("Separated time starts at the 3 s mark"), Metrics.GetSeparatedSeconds(), 2.0);
	Sample.bPartnerInLineOfSight = true;
	Sample.PartnerDistance = 1200.0f;
	Metrics.AddSample(Sample);
	Sample.bPartnerInLineOfSight = false;
	for (int32 Index = 0; Index < 10; ++Index) Metrics.AddSample(Sample);
	TestEqual(TEXT("No new separation until the partner is back within 10 m"), Metrics.GetSeparationCount(), 1);
	Sample.bPartnerInLineOfSight = true;
	Sample.PartnerDistance = 800.0f;
	Metrics.AddSample(Sample);
	Sample.PartnerDistance = 1600.0f;
	for (int32 Index = 0; Index < 6; ++Index) Metrics.AddSample(Sample);
	TestEqual(TEXT("After rejoining, the next long gap counts again"), Metrics.GetSeparationCount(), 2);

	// 뒤돌아봄: 경계에서 흔들려도 한 번, 앞을 다시 봐야 다음을 센다.
	Sample.PartnerDistance = 500.0f;
	for (const float Angle : {130.0f, 100.0f, 125.0f, 50.0f, 150.0f, -1.0f})
	{
		Sample.LookAngleFromMovementDegrees = Angle;
		Metrics.AddSample(Sample);
	}
	TestEqual(TEXT("Look-backs count once per turn"), Metrics.GetLookBackCount(), 2);

	// 잃은 목숨: 줄어든 만큼만 센다. 체크포인트에서 다시 채워져도 이미 잃은 것은 그대로 남는다.
	Metrics.NoteDeathCount(2);
	Metrics.NoteDeathCount(3);
	Metrics.NoteDeathCount(2);
	TestEqual(TEXT("A refill does not hide earlier losses"), Metrics.GetDeathsLost(), 2);

	Sample.Mode = EHelperPartnerMode::SimpleFollow;
	Metrics.NoteModeSwitch();
	Metrics.AddSample(Sample);
	const FString Row = Metrics.ToCsvRow(TEXT("2026-12-17 10:00:00"), TEXT("Map,A"), EHelperPartnerMode::SimpleFollow,
		TEXT("Escaped"));
	TArray<FString> Columns;
	Row.ParseIntoArray(Columns, TEXT(","), false);
	TArray<FString> HeaderColumns;
	FHelperPartnerMetrics::CsvHeader().ParseIntoArray(HeaderColumns, TEXT(","), false);
	TestEqual(TEXT("Row has one value per header column"), Columns.Num(), HeaderColumns.Num());
	if (Columns.Num() == HeaderColumns.Num())
	{
		TestEqual(TEXT("Comma in the map name does not shift columns"), Columns[1], FString(TEXT("Map A")));
		TestEqual(TEXT("Start mode"), Columns[2], FString(TEXT("Reactive")));
		TestEqual(TEXT("End mode"), Columns[3], FString(TEXT("SimpleFollow")));
		TestEqual(TEXT("Mode switches"), Columns[4], FString(TEXT("1")));
		TestEqual(TEXT("Cover percent"), Columns[11], FString(TEXT("50.0")));
		TestEqual(TEXT("Deaths lost"), Columns[15], FString(TEXT("2")));
	}
	return true;
}
#endif
