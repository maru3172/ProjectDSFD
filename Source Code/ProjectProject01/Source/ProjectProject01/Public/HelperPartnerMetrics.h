// File: Source/ProjectProject01/Public/HelperPartnerMetrics.h
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9

#pragma once

#include "CoreMinimal.h"
#include "HelperPartnerMetrics.generated.h"

/**
 * 싱글 파트너의 행동 방식. 제안서 비교 실험의 두 조건이다.
 * Reactive: 플레이어 이동 반대쪽을 지키며 가까운 마네킹 쪽으로 시선을 돌리고, 시선이 흔들리면 물러난다(기본).
 * SimpleFollow: 정해진 거리만 유지하며 따라가고 시선은 자기 정면만 본다(비교용 기존 방식).
 */
UENUM(BlueprintType)
enum class EHelperPartnerMode : uint8
{
	Reactive UMETA(DisplayName = "반응형"),
	SimpleFollow UMETA(DisplayName = "단순 동행")
};

/** 한 번의 측정(약 0.1초)에서 파트너와 플레이어 상태를 본 결과. */
struct FHelperPartnerSample
{
	float DeltaSeconds = 0.0f;
	EHelperPartnerMode Mode = EHelperPartnerMode::Reactive;
	/** 플레이어가 보고 있지 않은 마네킹이 플레이어 가까이(같은 층) 있다. */
	bool bBlindThreat = false;
	/** 그 마네킹 중 하나 이상이 파트너 시야에 들어 있다(파트너 시야는 마네킹을 멈춘다). */
	bool bBlindThreatCovered = false;
	/** 파트너와 플레이어의 수평 거리(cm). */
	float PartnerDistance = 0.0f;
	/** 플레이어 눈높이에서 파트너까지 벽에 막히지 않는다. */
	bool bPartnerInLineOfSight = true;
	/** 플레이어 시선과 이동 방향 사이 각도(도). 이동 기록이 없으면 음수. */
	float LookAngleFromMovementDegrees = -1.0f;
};

/**
 * 파트너 비교 지표를 한 판 동안 모아 CSV 한 줄로 만든다. 월드에 의존하지 않아 자동 테스트로 검증한다.
 * 기준값을 바꾸면 이전 기록과 비교할 수 없으므로 CSV 열 이름에 단위를 남기고 작업 로그에 이유를 적는다.
 */
struct PROJECTPROJECT01_API FHelperPartnerMetrics
{
	/** 이 거리(cm)보다 멀거나 서로 안 보이는 상태가 SeparationHoldSeconds 이어지면 이탈 1회. */
	static constexpr float SeparationDistance = 1500.0f;
	static constexpr float SeparationHoldSeconds = 3.0f;
	/** 이탈 뒤 이 거리(cm) 안으로 돌아오고 서로 보여야 다음 이탈을 다시 센다. */
	static constexpr float RejoinDistance = 1000.0f;
	/** 시선이 이동 방향에서 이 각도 이상 돌아가면 뒤돌아봄 1회, LookForwardDegrees 안으로 돌아와야 다시 센다. */
	static constexpr float LookBackDegrees = 120.0f;
	static constexpr float LookForwardDegrees = 60.0f;

	void Begin(EHelperPartnerMode InStartMode, int32 InStartDeathCount);
	void AddSample(const FHelperPartnerSample& Sample);
	void NoteModeSwitch() { ++ModeSwitches; }
	/** 남은 목숨이 줄어든 만큼만 더한다. 체크포인트에서 다시 채워진 것은 빼지 않는다(시작 − 끝으로 세면 덜 센다). */
	void NoteDeathCount(int32 CurrentDeathCount);

	static FString CsvHeader();
	/**
	 * Result: Escaped(탈출) · Caught(게임 오버) · LivesOut(목숨 0이 되어 파트너가 사라짐, 판은 계속) ·
	 * Quit(결과 없이 끝남) · Timeout(시뮬레이션 시간 제한).
	 */
	FString ToCsvRow(const FString& Timestamp, const FString& MapName, EHelperPartnerMode EndMode,
		const FString& Result) const;
	/** 파일이 없으면 머리줄을 먼저 쓴다. */
	static bool AppendRow(const FString& FilePath, const FString& Row);
	static const TCHAR* ModeName(EHelperPartnerMode Mode);

	bool IsStarted() const { return bStarted; }
	int32 GetSeparationCount() const { return SeparationCount; }
	int32 GetLookBackCount() const { return LookBackCount; }
	double GetBlindThreatSeconds() const { return BlindThreatSeconds; }
	double GetCoveredSeconds() const { return CoveredSeconds; }
	double GetSeparatedSeconds() const { return SeparatedSeconds; }
	double GetDurationSeconds() const { return ReactiveSeconds + SimpleSeconds; }
	int32 GetDeathsLost() const { return DeathsLost; }

private:
	bool bStarted = false;
	EHelperPartnerMode StartMode = EHelperPartnerMode::Reactive;
	int32 LastDeathCount = 0;
	int32 DeathsLost = 0;
	int32 ModeSwitches = 0;
	double ReactiveSeconds = 0.0;
	double SimpleSeconds = 0.0;
	double BlindThreatSeconds = 0.0;
	double CoveredSeconds = 0.0;
	double FarSeconds = 0.0;
	double SeparatedSeconds = 0.0;
	bool bSeparated = false;
	int32 SeparationCount = 0;
	bool bLookingBack = false;
	int32 LookBackCount = 0;
};
