# BalanceLadder: 봇 밸런스 · 비교 측정 도구

봇전 밸런스 15칸(M1~M5 · P1~P5 · S1~S5)을 재고 판정하는 도구다. 싱글 모드 비교(파트너 · 추격) 시뮬레이션을 돌리는 도구도 함께 있다. 2026-11부터 `Saved/LadderScripts`(git 밖)에서 쓰던 스크립트를 경로가 고정되지 않게 고쳐 옮겼다(2026-12-18).

## 필요한 것
- Windows, Git Bash(이 스크립트들은 bash로 실행), PowerShell 7(`pwsh`), 로그인된 GitHub CLI(`gh`)
- `ProjectDFSD.uproject`의 `EngineAssociation` 버전 엔진(기본 경로 `C:\Program Files\Epic Games\UE_<버전>`, 다르면 `UE_ROOT`)
- 측정 전에 에디터 · 빌드가 모두 꺼져 있어야 한다(빌드가 필요한 측정만).

## 파일
| 파일 | 하는 일 |
|---|---|
| `Common.sh` | 공통 경로. 프로젝트 폴더(`ROOT`)는 이 폴더에서 두 단계 위다. `PROJ`(다른 워크트리), `LADDER_STATE`(결과 폴더, 기본 `Saved/LadderScripts`), `LOGS`(기본 `Saved/Logs`), `UE_ROOT`로 바꿀 수 있다. |
| `FindEditorCmd.sh` | `.uproject`의 엔진 버전으로 `UnrealEditor-Cmd.exe` 경로를 출력한다. |
| `RunLadderParallel.sh` | 한 측정(30판)을 에디터 여러 개로 나눠 돌린다. 이미 끝난 판은 건너뛰고, 15분 동안 로그가 늘지 않는 에디터는 끄고 다시 돌린다(최대 2번 더). |
| `MeasureCell.sh` | 60판(`<ID>` + `<ID>b`)을 잰다. `yes`면 먼저 SafeBuild와 단위 테스트(`ProjectProject01.Bots.AdaptivePolicy` + `ProjectProject01.Operations`)를 돌리고, 실패하면 멈춘다. |
| `JudgeCell.sh` | 승률 · 오차 E · 허용 범위 · 판정을 한 줄로 출력한다. `+`로 여러 측정을 합친다(120판 판정). |
| `RunCellQueue.sh` | 칸 목록 파일을 받아 칸마다 120판(T 60 + R 60)을 재고 판정한다. 대기열 기록은 `queue.log`에 남는다. |
| `WatchBuildRunner.sh` | 이 PC의 빌드 러너가 꺼지면 예약 작업으로 다시 켠다(3분마다 확인). 러너가 꺼져 있으면 빌드 검사가 대기에 묶이고, 측정 대기열도 멈추기 때문이다. |
| `RunSingleSim.sh` | 싱글 모드 비교 시뮬레이션(`ProjectProject01.Simulation.SingleCompare.<Partner.* / Chase.*>`)을 한 에디터로 돌린다. |
| `SummarizeCatchTiming.js` | 측정별 결과, 첫 포획에서 두 번째 포획까지의 간격, AI 몸이 잡은 비율을 요약한다(칸 손잡이가 왜 안 듣는지 볼 때 쓴다). |

## 측정 이름
- `<T|R><번호><칸>` + 뒤쪽 절반 `b`(각 30판, 합쳐 60판).
  - `T`: 값을 바꾼 측정. 예: `T4M1` · `T4M1b`
  - `R`: 같은 값으로 다시 잰 측정. 예: `R3M1` · `R3M1b`
- 번호는 칸마다 하나씩 늘리고, 이미 쓴 번호는 다시 쓰지 않는다(`ls Saved/Logs | grep M1$`로 확인).
- 칸 설정 이름:
  - `M<n>S3`: 사람 둘 vs 마네킹 봇 n단계
  - `P<n>S3`: 사람 하나 + 도우미 봇 vs 마네킹 봇 n단계
  - `H3S<n>`: 사람 같은 마네킹 vs 생존자 봇 n단계
- 판정할 승률:
  - M · P는 생존자 승률이다(한 명 이상 탈출).
  - S는 마네킹 승률이다(둘 다 잡힘).

## 판정 규칙 (2026-12-18 기준)
- 목표(한 값):
  - M · P: 80 / 65 / 50 / 35 / 20
  - S: 90 / 75 / 60 / 45 / 30
- `|승률 − 목표| ≤ E`면 통과다. 판정은 같은 값의 60판 두 번을 합친 **120판**으로 한다.
- E = √(SE² + EU² + ED² + EX²)
  - SE = √(p(1−p)/n)
  - EU: 끝나지 않은 판 몫
  - ED: 에디터 사이 흔들림, 60판당 1.5 × √(60/n)
  - EX = 0
  - 근거는 `JudgeCell.sh` 머리말에 있다.
- 값은 칸 층 · 라인 층 손잡이로만 바꾼다(`Docs/BalanceMainKnobs.md`). 모든 칸이 함께 쓰는 공식은 바꾸지 않는다.

## 쓰는 법
1. 값을 바꾼다. 주 손잡이와 민감도는 `Docs/BalanceMainKnobs.md`에 있다. 왜 그 손잡이를 골랐고 왜 그 크기인지 작업 로그에 남긴다.
2. 칸 목록 파일을 만든다(한 줄에 한 칸, `#`은 주석):
   ```
   # cell T R config target side
   M1 T5M1 R4M1 M1S3 80 M
   S5 T20S5 R7S5 H3S5 30 S
   ```
3. 대기열을 백그라운드로 실행한다:
   ```bash
   bash "Tools/BalanceLadder/RunCellQueue.sh" Saved/LadderScripts/cells-retune2.txt &
   ```
   - 첫 측정 전에 빌드 · 단위 테스트를 한다. 이미 빌드했으면 `BUILD_FIRST=no`를 준다.
   - 측정마다 에디터 · 컴파일러가 꺼지고, GitHub의 언리얼 빌드 검사가 모두 끝나기를 기다린다. 이 PC가 빌드 러너라서, 측정 중에 빌드가 돌면 CPU를 나눠 써 판 결과가 흔들릴 수 있다.
4. 결과는 `Saved/LadderScripts/queue.log`에 칸마다 한 줄씩 남는다(60판 참고 · 120판 판정). 한 칸만 다시 판정하려면:
   ```bash
   bash Tools/BalanceLadder/JudgeCell.sh T5M1+R4M1 80 80 M
   ```
5. 작업 로그에 15칸 표(기준 · 판 수 · 승률 · E · 허용 범위 · 판정)를 옮긴다.

## 싱글 모드 비교 측정
```bash
# 파트너: 뒤돌아보는 봇, 긴 경로, 반응형, TwoStage 마네킹, 120판
bash Tools/BalanceLadder/RunSingleSim.sh Saved/SimLogs/run1/lb lb long Partner.Reactive 120 -SingleSimMannequinAI=TwoStage
# 파트너 수치 시험: 시야 2000 (이번 PIE 월드에서만)
bash Tools/BalanceLadder/RunSingleSim.sh Saved/SimLogs/run2/lb lb short Partner.Simple 60 -SingleSimMannequinAI=TwoStage "-PartnerSet=GuardSightRadius=2000"
```
- 로그 줄 `[SingleSim] Run=…`의 열 설명과 계산 열(포위 압박 지수 등)은 `Docs/PartnerComparisonData/README.md`에 있다.
- 집계 · 비교 스크립트는 `Docs/PartnerComparisonData/analysis/script_*.js`에 있다.

## 시간 (노트북, 에디터 2개)
- 봇전 60판: 약 40~55분. 칸 하나 120판: 약 1시간 40분.
- 싱글 모드: 긴 경로 120판은 약 30~60분(시간 초과 판이 많을수록 길다), 짧은 경로 120판은 약 10분.

## 지켜야 할 것 (겪은 일에서 나온 규칙)
- **빌드 중 소스 편집 금지**(AGENTS.md, BuildGuard): 빌드가 도는 동안 `Source` 아래 파일을 저장하지 않는다.
- **에디터는 한 번에 2개까지**(노트북 과부하).
- **실행 중인 bash 스크립트는 고치지 않는다.** bash는 파일을 읽어 가며 실행해서, 고치면 엉뚱한 줄이 돈다. 바꿀 때는 새 파일을 만들거나, 아직 시작 전인 스크립트에 대기 파일 검사를 넣는다.
- **대기열을 멈출 때는 PID로 멈춘다.** 이름 문자열로 찾으면 그 이름이 명령줄에 들어 있는 다른 셸까지 끊긴다(2026-12-18).
- **다음 단계를 "에디터가 하나도 없을 때"로 기다리게 할 때는**, 따로 띄운 측정이 그 조건을 막지 않는지 확인한다(2026-12-18, 에디터 한 자리가 25분 빔).
- 단위 테스트 결과는 측정마다 다른 파일(`Saved/Logs/Ladder-Unit-<이름>.log`)에 쓴다. 예전처럼 한 파일을 덮어쓰면, 기다리던 쪽이 이전 실행의 결과를 읽을 수 있다(2026-12-18).
- 에디터 시작 명령(`-ExecCmds`)은 쉼표로 나눈다. 세미콜론은 `Automation RunTests …; Quit`에서만 통한다(2026-12-18, 표 다시 불러오기 명령이 돌지 않음).
