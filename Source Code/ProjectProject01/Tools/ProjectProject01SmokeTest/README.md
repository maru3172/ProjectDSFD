# ProjectProject01 백엔드 흐름 스모크 테스트

통과의 의미는 **백엔드 API 계약 시뮬레이션**이다. 데디 서버 역할의 테스트 요청으로 탈출 결과를 합성 제출하며 Unreal의 이동·포획·탈출·승패 코드를 직접 실행하지 않는다. 보고서의 `EvidenceScope`에도 이 한계를 기록한다. 실제 다중 PC/EOS 통신의 종단 검사 통과로 해석하지 않는다.

백엔드와 MySQL을 먼저 실행한 뒤 다음 명령을 사용합니다.

```powershell
dotnet run --project .\Tools\ProjectProject01SmokeTest\ProjectProject01SmokeTest.csproj
```

검사 범위는 버전 불일치 차단, 테스트 계정 3개 생성, 방 생성·참가·준비·시작,
마네킹 1명/생존자 2명 역할 배정, 일회용 티켓 발급·서버 검증, 대표 탈출 성공 결과의
서버 권위 저장, 리더보드 등록, 세 플레이어의 기존 방 복귀입니다.
등록 확인은 전역 top 50 검색 대신 현재 계정의 정확한 `MatchId` 게시 영수증을 조회한다. 다른 계정의 영수증은 조회할 수 없다.

각 단계 제한 시간은 기본 10초이며 `--timeout-seconds 20`처럼 변경할 수 있습니다.
결과는 `Saved/Diagnostics/Smoke_*/TestReport.xml`, `Events.csv`, `SmokeTest.log`에 기록됩니다.
토큰·티켓·암호화 키는 원본 로그에서 제거됩니다.

실제 등록 경로를 검증하기 때문에 실행한 DB에는 `Smoke...` 테스트 계정과 성공 리더보드 기록이 남습니다.
방은 테스트 종료 시 정리됩니다. 이 도구는 로컬/스테이징 DB에서 실행하고 운영 DB에서는 실행하지 마세요.

이 테스트는 네트워크/백엔드의 최소 정상 흐름을 빠르게 확인하는 용도입니다. 실제 캐릭터 이동,
충돌, 애니메이션과 사람이 수행하는 붙잡기·구출 입력은 PIE/패키지 멀티플레이 테스트로 별도 확인합니다.

## 패키지 클라이언트 왕복 검사 (`RunPackagedRoundTrip.ps1`)

위 스모크 테스트와 달리 **실제 패키지 클라이언트**가 로그인 → 로비 → 봇전 버튼(생존자 · 3단계) → 전용 서버 경기 진행 → 로비 복귀까지 수행한다.
설치판 UE는 전용 서버 타깃을 빌드하지 못하므로, 백엔드의 에디터 전용 서버 모드(`UnrealEditor-Cmd -server`)로 서버를 띄운다.

```powershell
pwsh -File .ToolsProjectProject01SmokeTestRunPackagedRoundTrip.ps1 -ProjectRoot <에디터가 빌드된 프로젝트 폴더> -ClientExe <패키지의 ProjectDFSD.exe> -WorkDir <새 출력 폴더>
```

- 클라이언트는 `ProjectProject01.Multiplayer.PackagedRoundTrip` 테스트가 들어간 Win64 Development 패키지여야 한다.
- 일회용 MySQL은 `127.0.0.1:23307`, 백엔드는 `127.0.0.1:5080`, 게임 포트는 17821이다. 시작 전에 포트가 쓰이고 있으면 멈춘다.
- 계정 · 키 · 비밀값은 실행마다 새로 만들고 출력하지 않는다. 기존 DB와 운영 서버는 건드리지 않는다. 끝나면 이 실행의 프로세스를 모두 끈다.
- 클라이언트의 백엔드 주소는 게임의 실행 인자 `-ProjectProject01Server=127.0.0.1`로 맞춘다(설정 파일 `-ini` 덮어쓰기는 이 설정에 닿지 않는다).
- 혼자 하는 봇전의 방은 그 한 판만을 위해 있어서, 경기에서 나오면 방이 닫히는 것이 정상이다. 테스트는 이를 확인한다.
