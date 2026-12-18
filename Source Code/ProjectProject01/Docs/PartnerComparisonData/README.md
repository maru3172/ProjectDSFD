# 봇 시뮬레이션 원본 데이터 (파트너 · 추격 비교)

판마다 한 줄이다. 결과 표(기획 문서 `Docs/PartnerComparisonTest.md`, 작업 로그)의 모든 수치는 이 파일들로 다시 계산할 수 있다. 12-18부터 각 줄에는 시뮬레이션 로그(`[SingleSim]`)의 모든 값과 아래 계산 열이 함께 들어 있다.

## 파일
| 파일 | 무엇 | 판 수 |
|---|---|---|
| `Bot_Chase120_ShutterLong_2026-12-18.csv` | 추격 비교, 긴 경로, 뒤돌아보는 봇: 기존 A*(Basic) vs TwoStage | 240 |
| `Bot_Chase120_ShutterShort_2026-12-18.csv` | 추격 비교, 짧은 경로, 뒤돌아보는 봇 | 240 |
| `Bot_Chase120_ShutterLong_NoLookBack_2026-12-18.csv` | 추격 비교, 긴 경로, 뒤를 안 보는 봇 | 240 |
| `Bot_Chase120_ShutterShort_NoLookBack_2026-12-18.csv` | 추격 비교, 짧은 경로, 뒤를 안 보는 봇 | 240 |
| `Bot_ChaseDiag30_Shutter_2026-12-18.csv` | 추격 진단 판(단계별 군집 · 분산 배정), 두 경로 · 두 AI, 판정용 아님 | 120 |
| `Bot_ChaseTestA30_Shutter_2026-12-18.csv` | TwoStage 수치 시험 A(분산 간격 700 → 1000cm), 두 경로 | 60 |
| `Bot_ChaseTestB30_Shutter_2026-12-18.csv` | TwoStage 수치 시험 B(분산 범위 ±5000 → ±8000cm), 두 경로 | 60 |
| `Bot_Partner120_Shutter{Long,Short}_2026-12-17.csv` | 파트너 비교(단순 동행 vs 반응형), 뒤돌아보는 봇, 마네킹은 맵에 원래 있던 AI(`BP_CombinedMannequinAIController`) | 240씩 |
| `Bot_Partner120_Shutter{Long,Short}_NoLookBack_2026-12-17.csv` | 파트너 비교, 뒤를 안 보는 봇, 같은 마네킹 AI | 240씩 |
| `Bot_PartnerTS120_Shutter{Long,Short}[_NoLookBack]_2026-12-18.csv` | 파트너 비교 재측정: 마네킹을 TwoStage(`BP_MannequinAIController_TwoStage`)로 바꿔 끼움, 파트너 시야 1500(지금 값), 두 봇 · 두 경로 | 240씩 |
| `Bot_PartnerTSPilot_Sight2000_ShutterShort_2026-12-18.csv` | 수치 예비 시험: 파트너 시야 2000(`-PartnerSet`), 뒤돌아보는 봇 · 짧은 경로, 두 모드 60판씩 | 120 |
| `PartnerMetricsBot_raw_TwoStage_2026-12-18.csv` | TwoStage 상대 960판의 파트너 CSV 원래 줄(09:18~11:47, 사각지대 위협 · 덮은 시간 · 이탈 시간 · 잃은 목숨 포함). 같은 시간에 두 봇이 함께 돌아 판과 1:1로 맞추지 않았다 | 960 |
| `Summary_SimRuns_2026-12-18.csv` | 위 파일들의 파일 · 봇 · 경로 · 조건별 요약(생존율, 결과별 판 수, 판당 포획, 목숨을 다 쓴 판, 포위 압박 지수 평균 등) | 24줄 |
| `Bot_*_2026-12-17.csv`(그 밖) | 12-17 이전 측정(30판 등), 기획 문서 5-1 · 5-2 · 5-3의 원본 | |

공통 조건: 방화셔터 맵(`ShutterGeneratorTestLevel`), LevelTest01 탈출구 복사, 시간 4배속. 긴 경로는 경유지 4곳(약 300m)이고, 판 번호가 경로 시드라 같은 번호는 같은 길이다. 짧은 경로는 출발 → 탈출구(약 16초)다.

## 열
| 열 | 뜻 |
|---|---|
| `Bot` | `LookBack`(발소리가 나면 1초 돌아보는 봇) · `NoLookBack`(뒤를 안 보는 봇) |
| `RouteKind` · `RouteLengthCm` | 경로(Long · Short) · 경로 길이(cm) |
| `Run` · `Kind` · `Variant` · `AI` | 판 이름 · 비교 종류(Chase · Partner) · 조건(Basic · TwoStage · SimpleFollow · Reactive) · 마네킹 AI 컨트롤러 |
| `Result` · `Duration` | 결과(Escaped · Caught · Timeout) · 판 길이(게임 초, 시간 초과는 600) |
| `Catches` · `FirstCatch` | 잡힌 횟수(목숨 손실) · 첫 포획 시각(−1 = 없음) |
| `Pressure` | 움직이는 마네킹이 10m 안에 있던 시간(초) |
| `Clump` · `Crowd` | 움직이는 마네킹 둘이 2.5m 안 · 3마리 이상이 10m 안에 있던 시간(초) |
| `Surround` | 15m 안 마네킹이 차지한 90° 방향 수의 평균(1~4) |
| `Engaged` | 판 동안 15m 안에 들어온 서로 다른 마네킹 수 |
| `LookDecisions` · `LookBacks` | 등 뒤 발소리가 난 순간(돌아봐야 했던 순간) · 실제로 120° 이상 돌아본 횟수 |
| `CoverPct` · `Separations` · `PartnerGone` | 사각지대 보완율(%) · 파트너 이탈 횟수 · 파트너가 사라진 시각(목숨 소진, −1 = 끝까지 있음) |
| `RoamCrowd` · `SearchCrowd` · `Tiers` · `DistAssign` | (진단 · 시험 파일만) 배회 중 군집 · 수색 중 군집(초), TwoStage 단계별 평균 마리 수(0/1/2/3), 분산 배정 횟수 |
| `BlindThreatSec` · `CoveredSec` · `SeparatedSec` · `DeathsLost` | (파트너 파일만) 사각지대 위협 시간 · 그중 파트너가 덮은 시간 · 이탈해 있던 시간 · 잃은 목숨(파트너 기록) |

## 계산 열 (12-18)
| 열 | 계산 |
|---|---|
| `Outcome` | `EscapedClean`(한 번도 안 잡히고 탈출) · `EscapedAfterCatch`(잡혔지만 탈출) · `CaughtGameOver`(잡혀서 게임 오버) · `Timeout`(시간 초과) |
| `Score` | 판 점수. 탈출 1, 게임 오버 0, **시간 초과 0**(탈출 실패로 셈). 생존율 = `Score` 평균 |
| `LivesLost` · `LivesOut` | min(`Catches`, 3) · 목숨을 다 쓴 판(`Catches` ≥ 3이면 1) |
| `SurroundPart` · `PressurePart` | (`Surround` − 1) ÷ 3 · `Pressure` ÷ 60, 둘 다 0~1로 자름 |
| `EncirclementIndex` | **포위 압박 지수** = 100 × (0.7 × `SurroundPart` + 0.3 × `PressurePart`). 가중치는 추격 비교 긴 경로 480판에서 실패를 예측하는 로지스틱 회귀로 정했다(AUC 0.87, 작업 로그 `2026-12-18_추격_AI_비교_TwoStage.md` 결과 9). 목숨 손실은 지수에 넣지 않고 참고 값으로 따로 본다 |

## 원래 로그
시뮬레이션 에디터 로그는 저장소에 넣지 않았다. 이 PC의 `Saved/SimLogs/2026-12-18/`에 보관한다(git 밖). CSV가 로그의 `[SingleSim]` 줄을 빠짐없이 담고 있어, 결과를 다시 계산하는 데 로그는 필요 없다.

## 계산 근거 (`analysis/`)
결과 표에 옮겨 적은 숫자의 원본 출력과, 그 출력을 만든 스크립트다. 스크립트는 `Saved/SimLogs/2026-12-18/`의 로그 폴더를 인자로 받는다(예: `node script_chase_failw.js <SimLogs 폴더>`).

| 파일 | 무엇 | 쓰인 곳 |
|---|---|---|
| `chase_main_summary_lookback.txt` · `chase_check_summary_nolookback.txt` | 추격 비교 본 측정 · 확인 측정 집계(시간 초과를 뺀 첫 집계) | 추격 로그 결과 1 · 2 |
| `chase_timeouts_as_failures_*.txt` | 시간 초과 = 실패로 다시 낸 생존율 · 무사 탈출률 · 구간 · 실패 내역 · 시간 초과 판의 상황 | 추격 로그 결과 7, 기획 문서 5-3-1 |
| `chase_diagnosis_tiers.txt` | 진단 판: 배회 중 · 수색 중 군집, 단계별 마리 수, 분산 배정 | 추격 로그 결과 3 |
| `chase_number_test_A_vs_default.txt` · `..._B_vs_default.txt` | 수치 시험 A · B와 기본값 비교(차이와 95% 구간) | 추격 로그 결과 4 · 5 |
| `first_equal_weight_index.txt` | 1차 시험 지수(같은 비중) | 추격 로그 결과 8 |
| `encirclement_index_regression.txt` | 포위 압박 지수: 로지스틱 회귀 계수 · 가중치 · AUC · 결과별 지수 | 추격 로그 결과 9 · 11 |
| `partner120_summary_*.txt` · `partner120_retest_vs_30runs.txt` | 파트너 120판 집계(뒤돌아보는 봇 · 뒤를 안 보는 봇), 30판 재측정 비교 | 기획 문서 5-0, 파트너 120판 로그 |
| `partnerTS120_sight1500_summary.txt` | TwoStage 상대 파트너 960판 집계(지표 10개 · 예전 AI 상대 차이 · 시간 초과 내역 · 부족함 점검) | 파트너 재측정 로그 결과 1 |
| `partnerTS_pilot_sight2000_vs_1500.txt` | 시야 2000 예비 시험과 1500(같은 판 1~60) 비교 | 파트너 재측정 로그 11:55 |
| `script_*.js` | 위 출력을 만든 스크립트(집계 · 시간 초과 = 실패 · 진단 · 수치 시험 비교 · 지수 · CSV 내보내기) | — |
