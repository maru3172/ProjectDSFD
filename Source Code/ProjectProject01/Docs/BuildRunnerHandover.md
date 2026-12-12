# 빌드 서버(언리얼 자동 빌드) 인수인계

> 작성 2026-12-09. 이 문서만 보고 다른 사람이 빌드 서버를 맡을 수 있게 정리했다.
> 함께 볼 것: 팀원 사용법 `Docs/GitWorkflowGuide.md`(4장·4-1), 빌드 규칙 `Docs/BuildGuard.md`, 도입 기록 `Docs/WorkLogs/2026-12-08_PR병합_자동빌드확인.md`, `Docs/WorkLogs/2026-12-09_팀_빌드서버_분담.md`.

---

## 1. 한 줄 요약

PR을 올리면 GitHub이 **PR 올린 사람의 PC 빌드 서버**에 언리얼 빌드·단위 테스트를 맡기고, 그 PC가 꺼져 있으면 **켜진 아무 팀 빌드 PC**에 맡긴다. GitHub 서버에는 언리얼 엔진이 없어서 빌드는 언제나 팀원 PC에서 돈다.

## 2. 동작 원리

```
팀원 PC ──PR 올림──▶ GitHub ◀── "할 일 있어?" (계속 물어봄) ── 빌드 PC(러너)
                       │                                          │
                       └───── "이 PR 빌드해 줘" ─────────────────▶│ ① PR 코드를 GitHub에서 받음
                                                                   │ ② 언리얼 빌드 + 단위 테스트
GitHub ◀─────────────── ③ 결과(통과/실패) 보고 ────────────────────┘
   └──▶ PR 화면에 결과 표시
```

- PC끼리 직접 연결되지 않는다. 모두 GitHub하고만 통신하고, 빌드 PC가 GitHub으로 나가는 연결만 쓴다(포트 개방·공유기 설정 없음).
- PR에 들어 있는 코드가 빌드 PC에서 실행된다. 그래서 외부인(포크) PR은 어느 빌드 PC에서도 돌지 않게 막았다.

## 3. 구성 요소

| 무엇 | 어디 | 하는 일 |
|---|---|---|
| 가벼운 검사 | `.github/workflows/repo-checks.yml` (GitHub 서버) | 모든 PR·푸시: LFS 포인터, 100MB 넘는 파일, 빌드 폴더, 비밀값 흔적 |
| 언리얼 빌드 워크플로 | `.github/workflows/unreal-build.yml` | 작업 3개: `changes` → `route` → `build` (아래) |
| `changes` | GitHub 서버, 몇 초 | 빌드가 필요한지 판단: `Source/`·`Plugins/`·`Config/`·`.uproject`·`Tools/BuildGuard/`·이 워크플로가 바뀜, 또는 PR 라벨 `unreal-build`, 또는 수동 실행 |
| `route` | GitHub 서버, 몇 초 | 빌드 PC 고르기: PR 작성자의 주인 라벨 `unreal-<로그인>`을 가진 **online** 러너가 있으면 그 라벨, 없으면 공용 라벨 `unreal` |
| `build` | 고른 빌드 PC | 에디터·측정·다른 빌드가 끝나길 기다림 → `SafeBuild.ps1`로 빌드 → 단위 테스트(`ProjectProject01.Bots.AdaptivePolicy+ProjectProject01.Operations`) |
| 러너 | 각 빌드 PC의 `C:\actions-runner` | GitHub Actions 공식 셀프 호스트 러너. 이름 `<PC 이름>-unreal`, 라벨 `self-hosted, Windows, X64, unreal, unreal-<로그인>` |
| 자동 시작 | 각 빌드 PC의 작업 스케줄러 `GitHub Actions Runner (ProjectDSFD unreal)` | 로그온 때 `C:\actions-runner\run.cmd` 실행(배터리에서도, 시간 제한 없음) |
| 등록 스크립트 | `Tools/BuildGuard/RegisterBuildRunner.ps1` | 팀원 PC 등록 한 번에: 엔진 확인 → 러너 내려받기 → 라벨 붙여 등록 → 작업 스케줄러 등록·시작 |
| 등록 토큰 버튼 | Git 관리 도구 → 고급 기능 → PR · 자동 검사 → "팀원 빌드 서버 등록 토큰" | 관리자만, 1시간 유효, 클립보드로만 복사(로그에 안 남김) |
| 비밀값 `RUNNER_STATUS_TOKEN` | 저장소 Settings → Secrets and variables → Actions | `route`가 러너 목록을 읽는 데 쓴다. 없으면 공용 라벨로만 보낸다 |
| `main` 보호 | 저장소 Settings → Branches | 필수 검사 `checks`·`build`, 최신 기준, 승인 1명, 대화 해결, 선형 이력, 관리자 예외. 빌드가 필요 없는 PR은 `build`가 "건너뜀"이 되고 통과로 친다 |

## 4. 어느 PC가 빌드하나

| PR 올린 사람 PC | 다른 팀 빌드 PC | 결과 |
|---|---|---|
| 켜짐(로그인) | 상관없음 | PR 올린 사람 PC |
| 꺼짐 또는 미등록 | 하나라도 켜짐 | 켜진 다른 팀 빌드 PC |
| 꺼짐 | 모두 꺼짐 | 대기 → 누군가 켜면 시작. 24시간 넘으면 실패 → "검사 다시 실행" |

- 고른 PC에 에디터가 열려 있거나 밸런스 측정이 돌고 있으면 끝날 때까지 기다린다(BuildGuard 규칙: 빌드 중 소스 편집·동시 빌드 금지).
- `RUNNER_STATUS_TOKEN`이 없으면 항상 "켜진 아무 PC"로 간다. 실행 기록에 `RUNNER_STATUS_TOKEN is not set` 알림이 남는다.

## 5. 처음 설정 (관리자, 한 번만)

1. **관리자 PC 러너** — 이미 되어 있음(`MARU3172-unreal`, 라벨에 `unreal-maru3172`). 새 관리자 PC라면 6장처럼 등록한다.
2. **`RUNNER_STATUS_TOKEN` 만들기**
   1. GitHub → 오른쪽 위 프로필 → Settings → Developer settings → Personal access tokens → **Fine-grained tokens** → Generate new token.
   2. 이름 예: `ProjectDSFD runner status`. 만료일은 팀이 정한 기간(만료되면 7장 "주인 PC로 안 감" 참고).
   3. Repository access: **Only select repositories → ProjectDSFD**.
   4. Permissions → Repository permissions → **Administration: Read-only** 하나만.
   5. 만든 토큰을 복사 → 저장소 Settings → Secrets and variables → Actions → New repository secret → 이름 `RUNNER_STATUS_TOKEN`, 값 붙여넣기.
   - 왜 필요한가: 러너 목록 API는 저장소 관리 권한이 있어야 읽히고, 워크플로 기본 토큰(`GITHUB_TOKEN`)에는 그 권한을 줄 수 없다. 읽기 전용이라 이 토큰으로는 아무것도 바꿀 수 없다.
3. **외부 기여자 승인** — 저장소 Settings → Actions → General → "Require approval for all external contributors"(이미 켜져 있음). 바꾸지 않는다.

## 6. 팀원 PC 등록 (팀원마다 한 번)

준비: `ProjectDFSD.uproject`의 `EngineAssociation`에 적힌 언리얼 엔진(2026-12-12부터 5.9, `C:\Program Files\Epic Games\UE_5.9` — 등록 스크립트가 이 버전을 읽어 찾음), `C:` 드라이브 여유 약 30GB, 저장소를 받아 둔 상태, PowerShell 7(`pwsh`) 권장.

1. **관리자:** Git 관리 도구 → 고급 기능 보기 → PR · 자동 검사 → **팀원 빌드 서버 등록 토큰** → 클립보드의 토큰을 그 팀원에게만 1:1로 전달(1시간 유효, 단체방·커밋·문서에 올리지 않기).
   - 명령으로 만들 때: `gh api -X POST repos/maru3172/ProjectDSFD/actions/runners/registration-token --jq .token`
2. **팀원:** 저장소 폴더에서 PowerShell로
   ```powershell
   pwsh -File "Source Code/ProjectProject01/Tools/BuildGuard/RegisterBuildRunner.ps1" -Token <받은 토큰> -Login <자기 GitHub 아이디>
   ```
   - 엔진 위치가 다르면 `-EngineDir "<엔진 폴더>"`를 붙인다. (단, 빌드 스크립트 `SafeBuild.ps1`도 같은 위치를 쓰므로 엔진은 기본 위치를 권장)
3. **확인:** 관리자 도구의 "빌드 서버 상태" 또는
   ```
   gh api repos/maru3172/ProjectDSFD/actions/runners --jq '.runners[] | "\(.name) \(.status) \([.labels[].name]|join(","))"'
   ```
   에 `<PC 이름>-unreal online ... unreal,unreal-<아이디>`가 보이면 끝.
4. **첫 빌드:** 그 PC의 첫 빌드는 엔진 중간 파일을 만드느라 수십 분 걸린다. 그다음부터는 증분 빌드라 몇 분.

이미 등록된 PC에 라벨만 붙일 때(관리자):
```
gh api repos/maru3172/ProjectDSFD/actions/runners --jq '.runners[] | "\(.id) \(.name)"'
gh api -X POST repos/maru3172/ProjectDSFD/actions/runners/<id>/labels -f 'labels[]=unreal-<아이디>'
```

## 7. 문제 해결

| 증상 | 원인 | 조치 |
|---|---|---|
| 로그인할 때마다 "1개 파일이 복사되었습니다" 창이 뜸 | 빌드 서버(`run.cmd`)가 시작하며 설정 파일을 복사하는 문구. 그 창 안에서 러너가 돈다 | 정상. **닫지 말고 최소화** |
| 빌드가 계속 "대기"(Queued) | 고른 라벨의 빌드 PC가 모두 꺼짐 | 그 PC를 켜거나 도구의 "빌드 서버 켜기"(`schtasks /Run /TN "GitHub Actions Runner (ProjectDSFD unreal)"`) |
| 빌드가 "busy, waiting"만 반복 | 그 PC에서 에디터·측정·다른 빌드가 돌고 있음 | 끝나면 저절로 시작. 급하면 측정을 멈추거나 에디터를 닫음 |
| 24시간 뒤 실패 | 그동안 맡을 PC가 없었음 | PC를 켠 뒤 PR의 "검사 다시 실행" |
| 내 PC가 켜져 있는데 다른 PC에서 빌드됨 | `RUNNER_STATUS_TOKEN` 없음·만료, 또는 내 러너에 `unreal-<아이디>` 라벨 없음, 또는 `route` 시점에 내 러너가 꺼져 있었음 | 실행 기록의 `route` 단계 마지막 줄(`author X -> runner label Y`) 확인 → 비밀값 다시 넣기 또는 라벨 추가 |
| 등록 스크립트: "token may have expired" | 등록 토큰은 1시간만 유효 | 관리자에게 새 토큰 |
| 등록 스크립트: "already a registered runner" | 그 PC에 이미 러너가 있음 | 지우고 다시: `cd C:\actions-runner; .\config.cmd remove --token <제거 토큰>` (제거 토큰: `gh api -X POST repos/maru3172/ProjectDSFD/actions/runners/remove-token --jq .token`) |
| 빌드 단계에서 `Saved/Logs` 관련 실패 | 깨끗한 체크아웃에 폴더가 없음 | 워크플로가 만들도록 되어 있음. 다시 나면 워크플로 확인 |
| 빌드가 매번 처음부터 | 체크아웃이 작업 폴더를 지움 | `clean: false` 유지(바꾸지 않기) |

## 8. 빌드 PC 빼기

- 잠깐 끄기: 러너 창을 닫는다(다음 로그온 때 다시 켜짐). 계속 끄려면 작업 스케줄러에서 그 작업을 "사용 안 함".
- 완전히 빼기: 저장소 Settings → Actions → Runners → 그 러너 → Remove(명령 안내가 나옴), 그 PC의 작업 스케줄러 작업 삭제, `C:\actions-runner` 폴더 삭제.
- 사람이 팀을 떠나면 그 사람의 러너를 빼고, 남은 PR은 공용 라벨로 간다(자동).

## 9. 바꿀 때 주의

- 워크플로 파일이나 `Tools/BuildGuard/`를 바꾸는 PR은 그 자체로 언리얼 빌드가 돈다(검증용).
- 필수 검사 이름 `checks`·`build`를 바꾸면 `main` 보호 설정도 같이 바꿔야 한다.
- 러너 라벨 규칙(`unreal`, `unreal-<소문자 아이디>`)과 작업 스케줄러 작업 이름은 등록 스크립트·워크플로·Git 관리 도구가 같이 쓴다. 바꾸면 세 곳을 함께 고친다.
- 포크 PR 제외 조건(`head.repo.full_name == github.repository`)은 지우지 않는다.
