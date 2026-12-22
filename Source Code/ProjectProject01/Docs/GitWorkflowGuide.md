# Git 작업 가이드 (PR · 자동 검사)

팀 전원이 따르는 Git 작업 방법이다. 2026-12-08부터 `main`은 보호되어 있어 **PR로만** 합칠 수 있다.
자세한 규칙 원문은 개발 작업 규칙 개정안 3-7(브랜치·커밋)에 있다. 이 문서는 실제로 쓰는 방법만 담는다.
**그림이 들어간 HTML 판:** 같은 폴더의 `GitWorkflowGuide.html`을 더블클릭해 브라우저로 연다.

---

## 1. 한눈에 보는 흐름

```mermaid
flowchart LR
    A[작업 브랜치 만들기<br/>최신 main에서] --> B[작업 · 커밋]
    B --> C[푸시]
    C --> D[PR · 자동 병합<br/>Git 관리 도구가 자동]
    D --> E[자동 검사<br/>저절로 돎]
    E --> F[팀원 1명 검토 · 승인]
    F --> G[저절로 병합<br/>Rebase and merge]
    G --> H[내 PC main 갱신<br/>pull --ff-only]
```

**꼭 지킬 것 3가지**
1. `main`에 직접 올리지 않는다. 항상 PR로 합친다.
2. 자동 검사 통과 + 팀원 1명 승인 뒤에 합친다. (관리자는 예외)
3. 합칠 때는 **Rebase and merge**만 쓴다. `revert`·강제 푸시는 쓰지 않는다.

---

## 2. 처음 한 번만 할 일 (팀원 각자 PC)

저장소 폴더에서 PowerShell 또는 Git Bash로:

```bash
git config --local pull.ff only
```

`git pull`이 몰래 병합 커밋(3-way 병합)을 만들지 않고, 빨리 감기가 안 되면 멈추게 한다.

### 2-1. 최신 main을 받을 때 `pull`이 막히면 (2026-12-08 LFS 전환 이후 한 번)

에셋 6개가 LFS로 옮겨지면서 "files that should have been pointers" 메시지로 `pull`이 막힐 수 있다. 파일 내용은 같으니 아래로 해결한다.
(이 6개를 로컬에서 직접 고쳤다면 먼저 따로 복사해 두기)

```bash
git fetch
git checkout origin/main -- "Source Code/ProjectProject01/Content/MyProject/BP_HelperRearGuardCharacter.uasset" "Source Code/ProjectProject01/Content/MyProject/BP_MannequinAIController.uasset" "Source Code/ProjectProject01/Content/MyProject/BP_ProjectPracticeGameModeBase.uasset" "Source Code/ProjectProject01/Content/MyProject/Input/IA_Player_DebugCamera.uasset" "Source Code/ProjectProject01/Content/MyProject/Input/IA_Player_Move.uasset" "Source Code/ProjectProject01/Content/MyProject/Level/PracticeLevel02.umap"
git pull --ff-only
```

---

### 2-2. 언리얼 엔진 5.9 (2026-12-12부터)

프로젝트는 **UE 5.9**를 쓴다(버전은 `ProjectDFSD.uproject`의 `EngineAssociation` 한 곳). **최신 main을 받기 전에** Epic Games Launcher → Unreal Engine → 라이브러리에서 **5.9**를 설치한다. 5.8인 채로 받으면 프로젝트가 열리지 않거나 "다른 엔진 버전으로 열기" 창이 뜬다 — 거기서 5.8을 고르면 `.uproject`가 바뀌니 고르지 말고 5.9를 설치한다. 처음 열 때는 전체 빌드 · 셰이더 컴파일로 수십 분 걸린다. 빌드 서버를 등록한 PC에도 5.9가 있어야 한다.

---

## 3. 사용 방법 — Git 관리 도구 하나로

`Source Code/ProjectProject01/Tools/ProjectProject01GitMerge/Start-GitManager.cmd`를 **Windows 탐색기에서** 더블클릭.
텍스트로 열린다면 VS Code·Rider·Visual Studio 같은 편집기나 GitHub 웹에서 연 것이다. 탐색기에서 폴더를 열고 더블클릭한다(처음 한 번은 빌드로 10–30초 뒤 "ProjectDFSD · Git 관리" 창이 뜬다).
PR 관련 기능은 GitHub CLI 로그인이 필요하다(처음 한 번: `gh auth login`).


**쉬운 작업 (첫 화면) — 대부분 이것만 쓰면 된다.** 위에 지금 브랜치·바뀐 파일·안 올린 커밋과 **다음 할 일 ▶**이 나온다. 그 번호의 버튼을 누른다.

| 버튼 | 하는 일 |
|---|---|
| ① 최신 받기 | 원격 정보를 받는다. main에 있으면 main을 최신으로 (병합 커밋 없이) |
| ② 새 작업 시작 | 최신 main에서 새 브랜치. 다음 순번 이름을 제안하고 이미 쓴 이름은 막는다. 바뀐 파일은 같이 옮겨 간다 |
| ③ 저장하기 (커밋) | 아래 목록에서 **체크한 파일만** 커밋. 메시지는 영어 한 줄. Saved·Binaries·Intermediate는 처음부터 체크 해제. Word·PowerPoint·Excel을 연 채로 커밋할 때 생기는 `~$`로 시작하는 임시 파일은 `.gitignore`가 자동으로 뺀다(12-17) |
| ④ 올리기 (push) | 작업 브랜치를 원격에 올린다 (main 거부, 강제 푸시 없음). **PR이 없으면 내 이름으로 PR을 자동으로 열고 자동 병합을 켠다**(제목 = 마지막 커밋 제목, 설명 = 커밋 목록) → 팀원 승인 + 검사가 끝나면 저절로 합쳐진다. 이미 합친 브랜치면 PR을 열지 않고 ②로 새 브랜치를 만들라고 알려 준다 |
| ⑤ PR 만들기 | PR 제목·설명을 직접 쓰고 싶을 때만. 만들면서 자동 병합도 켠다. 이미 있으면 알려 준다 |
| ⑥ 검사 · 승인 · 합치기 | 막힌 이유(검사 진행·실패, 승인 대기, 뒤처짐, 충돌)와 할 일을 알려 주고, 조건이 되면 Rebase and merge |
| 팀원 PR 검토하기 | 검토할 팀원 PR 목록 → PR 탭에서 변경 파일 보기 → 검토 승인 |

나머지 기능(10개 화면)은 아래쪽 **"고급 기능 보기"**를 체크하면 나타난다(PC마다 기억). 고급 화면은 이렇게 생겼다.

- **왼쪽 메뉴**에서 화면을 고른다: 작업(변경 · 커밋, 스태시) · 기록(커밋 이력) · 브랜치 · 원격(브랜치, 원격 · 태그 · LFS, 작업 폴더 · 복구) · 합치기 · PR(PR · 자동 검사, 에셋 보호 병합) · 도구(깃 보조 기능, 추가 Git 명령).
- 화면 맨 위에 **이 화면이 무엇을 하는지** 한 줄 설명이 있다.
- 버튼은 **보기**(아무것도 안 바뀜) · **바꾸기**(커밋·브랜치 등을 바꿈) · **조심**(지우거나 되돌림) 세 줄로 묶여 있다. 버튼에 마우스를 올리면 무슨 일을 하는지 설명이 뜬다. 조심 줄은 누르기 전에 설명을 꼭 읽는다.
- 자주 안 쓰는 버튼은 **더 보기 ▾** 안에 접혀 있다(기능은 하나도 빠지지 않음).
- 창 크기는 물론, 목록 · 내용 칸 사이 경계를 끌어 칸 크기도 바꿀 수 있다(바꾼 비율은 창 크기를 바꿔도 유지).

**고급 기능 (10개 탭)**
| 할 일 | 탭 | 버튼 |
|---|---|---|
| 브랜치 만들기 | 브랜치 | 새 브랜치 — 이름은 `Develop/<영역><순번>` (문서는 `Document/<영역><순번>`), **PR마다 새 이름** (8-1) |
| 커밋 | 변경 · 커밋 | 선택 스테이지 → 커밋 만들기 (바꾼 파일만 골라 담기) |
| 올리기 | 원격 · 태그 · LFS | push |
| PR 열기 | PR · 자동 검사 | PR 만들기 |
| 충돌 미리 보기 | PR · 자동 검사 | 충돌 미리 진단 |
| 검사 결과 보기 | PR · 자동 검사 | PR 새로고침 → 목록에서 PR 선택 |
| 팀원 PR 승인 | PR · 자동 검사 | 변경 파일 보기 → 검토 승인 |
| 합치기 | PR · 자동 검사 | 병합 (Rebase and merge) |
| 내 PC 최신화 | 원격 · 태그 · LFS | pull · fast-forward |

**PR 목록에서 볼 칸**

| 칸 | 값 | 뜻 · 할 일 |
|---|---|---|
| 자동 검사 | 모두 통과 | 합칠 수 있음 |
| | 진행 N | 기다린다 |
| | 실패 N | "검사 다시 실행" 또는 고쳐서 다시 푸시 |
| 병합 상태 | 병합 가능 | 바로 합친다 |
| | main보다 뒤처짐 | 최신 main 위로 옮긴 뒤(rebase) 다시 푸시 |
| | 충돌 | 충돌을 풀어야 한다 (5장) |
| 검토 | 승인됨 / 검토 필요 | 팀원 PR은 승인돼야 합칠 수 있음 |

---

### 3-1. GitHub Desktop을 쓸 때

**PR 열기**
1. 오른쪽 위 **Fetch origin** → 위쪽 가운데 **Current branch**에서 작업 브랜치(예: `Document/GameDesign2`) 선택.
2. 메뉴 **Branch → Create pull request** (`Ctrl+R`; 새 버전은 **Branch → Preview pull request** → **Create pull request**).
3. 브라우저에서 **base: `main` ← compare: 작업 브랜치**인지 확인 → 제목(영어) → **Create pull request**.
4. 만든 PR 화면 아래 **Enable auto-merge → Rebase and merge**를 눌러 둔다(승인 + 검사가 끝나면 저절로 합쳐짐). Git 관리 도구의 ④ 올리기는 이것까지 자동으로 한다. 자동 병합 토큰이 등록돼 있으면 PR을 열고 몇 분 안에 서버가 대신 켜 준다 — PR 화면에 **Disable auto-merge**가 보이면 이미 켜진 것이라 누를 필요 없다.
5. 팀원에게 승인 요청.

**새 작업 시작:** **Fetch origin** → **Current branch → New branch** → 이름은 8-1 형식, **Create branch based on…**은 `main`.

**3-way 병합이 생기는 버튼 — 누르지 않는다**

| 누르지 않는다 | 대신 |
|---|---|
| **Branch → Merge into current branch…** | **Branch → Rebase current branch…** → `main` |
| 작업 브랜치의 **Update from main** | 위와 같이 **Rebase current branch** |
| `main`에서 커밋하고 **Push origin** | 작업 브랜치를 먼저 만들고 그 브랜치에서 커밋 |

명령을 쳐야 할 때는 **Repository → Open in Command Prompt**(또는 Git Bash)로 창을 열어 붙여 넣는다.

### 3-2. 커밋 메시지 쓰는 법

형식: `타입(영역): 제목` — **영어**, 한 줄. 필요하면 빈 줄 뒤에 본문, 또 빈 줄 뒤에 꼬리말.

| 부분 | 규칙 |
|---|---|
| 타입 (소문자) | `feat` 새 기능 · `fix` 버그 수정 · `docs` 문서(작업 기록 포함) · `style` 동작 그대로 모양만 · `refactor` 동작 그대로 구조 개선 · `perf` 성능 · `test` 테스트 · `build` 빌드 설정 · 부품 · `ci` 자동 검사 · 워크플로 · `chore` 그 밖의 자잘한 것. `revert`는 쓰지 않음 |
| 영역 | 브랜치 이름의 영역과 같게(`Develop/Bots3` → `(Bots)`). 여러 영역이면 생략 |
| 제목 | 50자 이내, 동사 원형으로 시작 · 첫 글자 대문자(Add, Fix, Update …), 끝에 마침표 없음 |
| 본문 (선택) | 한 줄 72자 이내. 어떻게보다 **무엇을, 왜** |
| 꼬리말 (선택) | `Refs: #12`(관련 이슈) · `Resolves: #12`(이 커밋으로 끝남). 한 줄에 하나 |
| 한 커밋 한 타입 | 기능 추가와 상관없는 정리는 커밋을 나눈다 |
| 잘못 썼으면 | push 전 내 커밋만 `git commit --amend`로 고친다. 이미 push한 건 그대로 둔다(강제 푸시 금지) |

```
feat(Bots): Add patrol routes for enemies

Enemies stood still when no player was in sight.
They now walk the waypoints placed in each level.

Refs: #40
```

Rebase and merge로 합치므로 커밋 메시지가 main에 그대로 남는다. PR 제목도 같은 형식으로 쓴다. **PR 제목의 타입이 다음 버전 번호와 릴리스 노트의 칸을 정한다**(8-8) — 형식이 틀리면 "그 밖"으로 들어간다. 형식이 틀리면 PR 검사 **PR title**에 노란 경고가 뜬다(합치기는 막지 않음). PR 화면 제목 옆 **Edit**로 고치면 다시 검사한다.

### 3-3. 초안 PR과 리뷰 전환

같은 목표의 작업도 독립적으로 검토할 수 있는 단위로 나눈다. 각 단위는 최신 `origin/main`에서 새 브랜치로 시작하고, 확인한 변경을 목적별로 커밋·푸시한다. 그 단위의 작업과 검증이 끝나면 작은 PR을 열고 다음 작업으로 넘어간다. 앞 작업에 의존하는 단위는 그 변경이 들어간 `main`에서 시작한다.

진행 중인 변경을 먼저 공유할 때는 초안 PR을 사용한다. 초안 상태에서는 병합이 잠긴다.

| 할 일 | GitHub 웹 | GitHub CLI |
|---|---|---|
| 초안 PR 열기 | PR 생성 화면의 **Create pull request** 옆 ▼ → **Create draft pull request** | `gh pr create --base main --draft` |
| 열린 PR을 초안으로 돌리기 | 오른쪽 **Reviewers** 아래 **Convert to draft** → 확인 | `gh pr ready 112 --undo` |
| 리뷰 가능한 상태로 바꾸기 | 필요한 검증을 마치고 결과를 PR에 기록한 뒤, 병합 영역의 **Ready for review** 선택 | `gh pr ready 112` |

CLI의 `112`는 예시 PR 번호다. Git 관리 도구의 **④ 올리기**는 일반 PR을 자동으로 열 수 있다. 처음부터 초안으로 공유할 때는 작업 브랜치를 `git push -u origin <브랜치>`로 올린 뒤 웹이나 CLI에서 초안으로 연다. [GitHub 초안 PR 안내](https://docs.github.com/en/pull-requests/how-tos/create-pull-requests/changing-the-stage-of-a-pull-request)

## 4. 자동 검사

| 검사 | 어디서 | 언제 | 무엇을 |
|---|---|---|---|
| `checks` (가벼운 검사) | GitHub 서버 | 모든 PR·푸시, 십수 초 | 에셋이 LFS로 올라갔는지, 100MB 넘는 파일, `Saved`·`Binaries` 등 빌드 폴더, 비밀값 흔적 |
| `build` (언리얼 빌드) | 팀 빌드 PC (PR 올린 사람 PC 먼저) | **필요할 때만** | 프로젝트 빌드 + 단위 테스트 |

**언리얼 빌드가 도는 경우:** `Source/`, `Plugins/`, `Config/`, `.uproject`, 빌드 스크립트, 빌드 워크플로가 바뀌었을 때 / PR에 `unreal-build` 라벨을 붙였을 때 / 도구의 "언리얼 빌드 수동 실행".
**안 도는 경우:** 에셋(`Content`)·문서만 바뀌었을 때 → "건너뜀"이 되고 통과로 친다. 빌드 서버가 꺼져 있어도 막히지 않는다.

**걸리는 시간:** 가벼운 검사 십수 초, 언리얼 빌드 약 3–6분(처음 한 번은 더 걸림).
빌드 서버에서 에디터·측정·다른 빌드가 돌고 있으면 끝날 때까지 기다렸다가 시작한다.


**자동화 한눈에 — 무엇이 자동이고 무엇을 내가 하나 (12-10)**

| 단계 | 누가 | 설명 |
|---|---|---|
| 커밋 | 나 | Git 관리 도구 ③ 저장하기 (형식은 3-2) |
| 올리기 · PR · 자동 병합 켜기 | **자동**(Git 관리 도구 ④ · 서버) | 도구 ④는 PR까지 열고 자동 병합을 켬. GitHub Desktop · 웹은 PR만 직접 만들면 몇 분 안에 서버가 자동 병합을 켬(관리자가 토큰을 등록한 뒤 — 그 전에는 Enable auto-merge를 직접) |
| 자동 검사 (CI) | **자동** | Repo checks · Unreal build(빌드 PC) · Tools build |
| PR 제목 형식 검사 | **자동**(경고만) | 형식이 틀리면 노란 경고. 제목을 고치면 다시 검사 |
| 승인 | 팀원 | 자기 PR은 스스로 승인 못 함. Dependabot 작은 업데이트만 봇이 승인 |
| 합치기 | **자동**(자동 병합) | 승인 + 필수 검사가 끝나면 Rebase and merge |
| 다음 버전 · 릴리스 노트 | **자동**(초안) | 8-8 |
| 출시(태그 · 릴리스) | 관리자 | 플레이 테스트 · 제출 · 시연 때 Publish |
| 실행 파일 패키징 · 배포 (CD) | **아직 없음** | 첫 플레이 테스트 빌드를 낼 때 넣을 예정(출시하면 빌드 PC가 패키징해 릴리스에 첨부) |

### 4-1. 빌드 서버 함께 쓰기 — 내 PR은 내 PC에서 먼저

GitHub은 언리얼 빌드를 직접 하지 않고, 팀원 PC에 깔린 빌드 서버(러너)에게 맡긴다. 빌드 서버는 GitHub에 "할 일 있어?"를 계속 물어보고, 할 일이 오면 PR 코드를 GitHub에서 받아 빌드·테스트한 뒤 결과를 GitHub에 올린다. 팀원끼리 PC가 직접 연결되지는 않고 포트를 열 필요도 없다.

| PR 올린 사람 PC | 다른 팀 빌드 PC | 어디서 빌드 |
|---|---|---|
| 켜짐(로그인) | 상관없음 | **PR 올린 사람 PC** |
| 꺼짐 또는 미등록 | 하나라도 켜짐 | 켜진 다른 팀 빌드 PC |
| 꺼짐 | 모두 꺼짐 | 대기 → 누군가 켜면 시작 (24시간 넘으면 실패, "검사 다시 실행") |

- 내 PC가 빌드를 맡았는데 에디터를 열어 두었으면, 에디터를 닫을 때까지 그 빌드는 기다린다.
- 빌드 서버 창("1개 파일이 복사되었습니다" 뒤에 남는 창)은 **닫지 말고 최소화**한다. 닫으면 다음 로그인까지 꺼진다(도구의 "빌드 서버 켜기"로 다시 켤 수 있다).
- 다른 팀원 PR의 코드가 내 PC에서 돌 수 있다(내 PC가 꺼져 있는 팀원의 PR). 외부인(포크) PR은 어느 PC에서도 돌지 않는다.
- 언리얼 빌드가 **실패**하면: PR 검사의 **Details** → 실행 화면 **Summary**에 단위 테스트 표, 그 아래 **Artifacts**의 `unreal-build-logs-번호`에 빌드 로그(`SafeBuild.log`) · 테스트 로그(`CI-Unit.log`)가 있다(14일 보관). 다른 팀원 PC에서 돈 빌드여도 누구나 받아 볼 수 있다.

**내 PC 등록 (한 번만, 프로젝트 엔진 버전이 깔린 PC — 지금 UE 5.9)**

등록해 두면 내 PR은 내 PC에서 빌드되고, 다른 팀원 PC가 꺼져 있을 때는 그 팀원 PR도 맡는다. **팀 빌드 PC가 하나라도 켜져 있으면 관리자 PC는 꺼 둬도 된다.**
1. 관리자에게 등록 토큰을 받는다. 관리자는 Git 관리 도구 → 고급 기능 → PR · 자동 검사 → **팀원 빌드 서버 등록 토큰**(1시간 유효, 클립보드로 복사됨). **토큰은 직접 전달하고 채팅방 · 파일 · 커밋에 남기지 않는다.**
2. 저장소 폴더에서 PowerShell로:
   ```powershell
   pwsh -File "Source Code/ProjectProject01/Tools/BuildGuard/RegisterBuildRunner.ps1" -Token <받은 토큰> -Login <내 GitHub 아이디>
   ```
3. 스크립트가 알아서 처리한다: GitHub Actions 러너를 `C:\actions-runner`에 내려받아 등록하고(라벨 `unreal`, `unreal-내아이디`), 바로 켠 뒤 로그인할 때마다 저절로 켜지게 예약한다.
4. 러너 창은 **닫지 말고 최소화**한다. 처음 빌드는 엔진 빌드 파일을 만드느라 오래 걸리고(수십 분), 그다음부터는 몇 분이다. 빌드용 폴더(`C:\actions-runner\_work`)에 약 30GB가 필요하다.

필요한 것: 프로젝트 엔진 버전(`.uproject`의 `EngineAssociation`, 지금 5.9), C++ 빌드용 Visual Studio, PowerShell 7(`pwsh` — 없으면 `winget install Microsoft.PowerShell`). 등록이 됐는지는 Git 관리 도구의 **빌드 서버 상태**에서 내 PC가 온라인으로 보이면 된다(12-17).

---

## 5. 충돌 — 미리 진단하고, 생기면 이렇게

### 5-1. 3-way 병합은 저절로 생기지 않는다

| 어디서 | rebase가 안 되면 |
|---|---|
| GitHub "Rebase and merge" | 버튼이 막히고 "충돌로 rebase할 수 없음"이 뜬다 (병합 커밋으로 넘어가지 않음 — 저장소에서 병합 커밋을 끄고 선형 이력을 강제) |
| 도구의 병합 버튼 | "충돌"·"뒤처짐"이면 거절한다 |
| `git pull --ff-only` / 도구의 pull | 합치지 않고 멈춘다 |
| 그냥 `git pull` | **2장의 `pull.ff only` 설정을 안 했으면 병합 커밋을 만든다** → 꼭 설정해 둘 것 |

### 5-2. 미리 진단

도구의 **"충돌 미리 진단"** 또는 명령으로:

```bash
git fetch
git rev-list --left-right --count origin/main...HEAD           # 왼쪽 숫자 > 0 이면 main이 앞서 있음
git merge-tree --write-tree --name-only origin/main HEAD        # 종료 코드 0 = 충돌 없음, 1 = 충돌 (파일 목록 출력)
```

작업 폴더는 건드리지 않는다.

### 5-3. 종류별 해결

| 충돌 | 누가 잡나 | 해결 |
|---|---|---|
| 같은 줄을 서로 고침 (글자 충돌) | GitHub가 병합을 막음 | 작업 브랜치를 최신 main 위로 rebase하며 푼다. 판단이 갈리면 해당 팀원과 상의 |
| 줄은 안 겹치는데 합치면 깨짐 (의미 충돌) | 자동 검사 (main과 합친 결과로 빌드·테스트) | 검사 실패 → 고쳐서 다시 푸시 |
| 같은 에셋(.uasset/.umap)을 둘 다 고침 | GitHub가 충돌로 표시 | 바이너리라 섞을 수 없음 → 한쪽을 골라야 함. **미리 `git lfs lock <파일>`로 잠그고 작업** |
| 검사 통과 뒤 main이 바뀜 | main 보호의 "최신 기준 필수" | 최신 main 위로 옮겨 다시 푸시 → 검사 재통과 뒤 합침 |

---

### 5-4. 3-way 병합이 필요해 보일 때 — 이렇게 푼다

3-way 병합이 꼭 필요한 상황은 사실상 없다. 충돌은 내 PC에서 rebase하며 풀고, 어려우면 Squash로 합친다. "선형 이력" 규칙을 끄거나 병합 커밋으로 합치지 않는다.

| 상황 | 조치 |
|---|---|
| 충돌로 "Rebase and merge"가 막힘 (가장 흔함) | 내 PC에서 rebase하며 풀고, 결과를 **순번을 올린 새 브랜치**로 올려 새 PR. 옛 PR은 Close |
| 커밋이 많아 rebase마다 충돌이 반복 | PR에서 **Squash and merge** (커밋 하나로, 병합 커밋 없음) · 8-4 rerere 켜기 |
| 에셋(.uasset·.umap) 충돌 | 섞을 수 없다 → 고친 사람과 상의해 한쪽을 고른다 · 다음부터 LFS lock |
| 여러 사람이 같이 쓰는 브랜치 | rebase하면 다른 사람 이력이 어긋난다 → **Squash and merge**, 이후 한 브랜치 한 사람 |

```bash
git fetch
git switch Develop/<영역>
git rebase origin/main              # 충돌이 나면 멈춤 → 파일을 고친 뒤
git add <고친 파일>
git rebase --continue               # 또 나면 반복, 꼬이면 git rebase --abort 로 시작 전으로
git switch -c Develop/<영역>2       # 고친 결과를 새 이름으로
git push -u origin Develop/<영역>2  # → 새 PR

# 에셋 충돌 (rebase 중): 어느 쪽을 남길지
git checkout --theirs <에셋 파일>   # 내 작업 쪽 (rebase 중에는 theirs = 내 커밋)
git checkout --ours   <에셋 파일>   # main 쪽
git add <에셋 파일>
git rebase --continue
```
GitHub Desktop: **Branch → Rebase current branch** → `main` → 충돌 파일을 고치고 **Continue rebase**.

## 6. 상황별 대처

| 상황 | 이렇게 |
|---|---|
| Git 관리 도구 로그에 `error connecting to api.github.com` | 그 순간 인터넷 · GitHub 연결이 끊긴 것(도구 고장 아님). 연결을 확인하고 같은 버튼을 다시 누른다. 계속되면 githubstatus.com에서 GitHub 장애인지 본다 |
| PR을 열고 20분이 지나도 자동 병합이 안 켜짐(**Disable auto-merge**가 안 보임) | 서버가 자동 병합을 켜지 못한 것(관리자 토큰 미등록 · 만료, 충돌, GitHub 예약 실행 지연). PR 화면 맨 아래 **Enable auto-merge → Rebase and merge → Confirm**을 직접 누르고 관리자에게 알린다 |
| 아직 작업 중인 PR의 병합을 막고 싶음 | [초안 PR과 리뷰 전환](#3-3-초안-pr과-리뷰-전환)을 따른다. 리뷰 가능한 상태에서 자동 병합만 끄려면 **Disable auto-merge**를 누른다 |
| main을 받았더니 프로젝트가 안 열림 · "엔진 버전" 창 | 프로젝트가 UE 5.9로 바뀌었다(12-12). 런처에서 5.9 설치 후 다시 연다. "다른 엔진 버전으로 열기"에서 5.8을 고르지 말 것(`.uproject`가 바뀜 — 바뀌었으면 커밋하지 말고 되돌림). 5.8 기준으로 열어 둔 PR은 **Update with rebase** 후 다시 빌드 |
| PR에 **PR title** 노란 경고 | PR 제목이 `type(영역): 제목` 형식이 아니거나(마침표 · 소문자 시작 · 너무 김 포함) 해서 뜨는 경고. 합치기는 막지 않지만, 제목이 버전과 릴리스 노트 칸을 정하니 PR 화면 제목 옆 **Edit**로 고친다(고치면 다시 검사) |
| 승인도 받고 검사도 통과했는데 안 합쳐짐 | PR이 main보다 뒤처졌을 가능성이 크다(자동 병합은 최신이 될 때까지 기다림). **Update branch ▼ → Update with rebase** → 검사가 다시 돌고 승인을 다시 받으면 자동으로 합쳐진다 |
| 워크플로 파일(`.github/workflows`)을 고친 PR을 검토할 때 | **꼭 파일을 직접 보고** 승인한다. 봇이 Dependabot PR을 승인할 수 있게 해 두어서, 워크플로를 고치면 이론상 스스로 승인하게 만들 수도 있다 |
| 내 PR이 "Merging is blocked (승인 필요)" | 자기 PR은 GitHub가 자기 승인을 막는다 → 팀원에게 검토·승인 요청 (관리자는 예외로 합칠 수 있음) |
| 누가 승인할 수 있나 | 쓰기 권한이 있는 사람 중 **PR을 올린 사람 말고 1명**: `maru3172`(관리자) · `isidore0` · `GHDsw` · `BAEKGYEONGCHEOL`. 서로 검토해 주고, 합치기는 각자. 자기 PR은 스스로 승인할 수 없다 |
| "Awaiting requested review from …" | 그 사람에게 검토를 요청해 둔 상태. 그 사람이 Approve하면 사라진다 |
| Review changes 버튼이 안 보인다 | **Files changed** 탭 오른쪽 위(새 화면은 "Submit review"). 창이 좁으면 접혀 있다. 자기 PR이면 Approve가 막혀 있다 |
| Approve · Comment · Request changes | 합쳐도 됨 / 의견만 / 고쳐야 함(합치기 막힘). Request changes를 받으면 **같은 브랜치**에 고쳐 push → 같은 PR에 반영 → 다시 승인 (새 PR 아님) |
| 커밋에 "A authored and B committed" | 정상. Rebase and merge를 누른 사람이 커미터로 남는다. 작성자(기여 기록)는 그대로 |
| 팀원 PR이 왔다 (승인하는 쪽) | PR 화면 → **Files changed**에서 변경 확인 → 오른쪽 위 **Review changes** → **Approve** → **Submit review**. 도구에서는 변경 파일 보기 → 검토 승인 |
| "쓰기 권한이 있는 검토자의 경우 최소 1개의 승인 검토가 필요합니다" | 쓰기 권한이 있는 팀원 1명의 승인이 필요하다는 뜻. 팀원 PR은 관리자가 승인, 자기 PR은 팀원에게 요청(관리자는 예외 병합 가능) |
| PR에 "This branch is out-of-date with the base branch" | **"Update branch" 옆 화살표(▼) → "Update with rebase"**. 화살표 없이 "Update branch"는 병합 커밋을 만든다 |
| 실수로 화살표 없이 "Update branch"를 눌렀다 | PR 브랜치에 병합 커밋(`Merge branch 'main' into …`)이 생긴다. **main에는 안 남는다**(Rebase and merge가 빼고 일렬로 넣음). 그 브랜치를 PC에서 이어 쓰던 사람은 push가 거절되니, 강제 푸시 말고 `git fetch` → `git rebase origin/<브랜치>` → `git push`(아직 안 올린 내 커밋만 위에 얹힘) |
| push가 "rejected (non-fast-forward)" | 누군가 같은 PR 브랜치를 먼저 바꿨다(Update branch 등). 위와 같이 `git fetch` → `git rebase origin/<브랜치>` → `git push`. `--force`는 쓰지 않는다 |
| `main`에 push했다가 `GH006: Protected branch update failed` | 보호가 정상으로 막은 것 → 6-1 |
| 승인 뒤 새 커밋을 올렸다 | 이전 승인은 무효가 된다 → 다시 승인 받기 |
| 리뷰 댓글이 남아 있다 | 대화를 해결(Resolve)해야 합칠 수 있다 |
| 언리얼 빌드가 "대기"로 오래 있음 | 빌드 서버가 에디터·측정이 끝나기를 기다리는 중 → 기다리기 |
| 언리얼 빌드가 24시간 대기 후 실패 | 빌드 서버 PC가 꺼져 있었음 → 켠 뒤 "검사 다시 실행" |
| 언리얼 빌드 실패 — 왜 실패했는지 보기 | 검사 **Details** → **Summary**의 단위 테스트 표(어느 테스트가 Fail인지) → 아래 **Artifacts**에서 `unreal-build-logs-번호` 받기: `SafeBuild.log`(컴파일 오류는 `error`로 찾기) · `CI-Unit.log`(테스트). 표 대신 "단위 테스트를 돌리지 않았습니다"면 빌드 단계에서 멈춘 것(취소된 실행은 요약이 없음) |
| 검사가 "timed out"·시간 초과로 끝남 | 작업이 멈춰 시간 제한에 걸림(가벼운 검사 5–15분, 도구 빌드 20분, Dependabot 40분, 언리얼 빌드 5시간 — 대기 시간 포함). 실행 화면 **Re-run jobs**로 다시. 되풀이되면 관리자에게 |
| 언제부터 고장났는지 찾고 싶다 | "깃 보조 기능" 탭 → bisect 시작 (에디터·빌드 중에는 막힘, 길게 볼 땐 worktree에서) |
| rebase 뒤 내용이 그대로인지 보고 싶다 | "깃 보조 기능" → rebase 전후 비교 (range-diff) |
| 빌드·측정 중인데 다른 브랜치를 작업해야 한다 | "작업 폴더 · 복구" → worktree 추가 → 그 폴더에서 작업 (원래 폴더 파일은 그대로) |
| 검사가 "cancelled"·"The operation was canceled"로 끝남 | 같은 브랜치에 바로 다음 push가 와서 옛 실행이 자동 취소된 것(정상). 새 커밋으로 다시 돈 실행의 결과를 본다 |
| 작업 기록(WorkLog)만 올린다 | `Document/WorkLogUpload<순번>` 새 브랜치로 PR (8-1) |

---

### 6-1. main에 직접 push가 거절됐을 때

커밋은 사라지지 않고 내 PC에 그대로 있다. 커밋을 작업 브랜치로 옮겨 PR로 올리고, 로컬 main은 원격 main으로 맞춘다.
```bash
git config --local pull.ff only          # 처음 한 번
git fetch
git log --oneline origin/main..HEAD      # 내 커밋 확인
git diff --name-only origin/main...HEAD  # 2-1의 에셋 6개가 보이면 멈추고 관리자에게
git switch -c Develop/<영역>             # 내 커밋을 새 작업 브랜치에 (파일은 그대로)
git push -u origin Develop/<영역>
git branch -f main origin/main           # 로컬 main을 원격 main으로 (커밋은 위 브랜치에 남음)
```
1. GitHub(또는 GitHub Desktop의 Create pull request)에서 `Develop/<영역>` → `main` PR을 연다.
2. 검사가 끝나면 관리자가 승인 → **Rebase and merge**. "out-of-date"가 뜨면 **Update with rebase**.
3. 합친 뒤 내 PC를 최신으로: 다른 브랜치에 있는 상태에서 `git branch -f main origin/main` → 2-1의 `git checkout origin/main -- (에셋 6개)` → `git switch main` → `git status`가 깨끗하면 끝.
4. 다음 작업은 순번을 올린 새 브랜치(`Develop/<영역>2`)를 최신 main에서.

## 7. 하지 않는 것

- `main`에 직접 푸시, 강제 푸시(`--force`)
- `git revert` (푸시한 변경을 물러야 하면 팀과 상의 후 고치는 새 커밋)
- 그냥 `git pull` (반드시 `--ff-only`, 2장 설정)
- `git add -A`로 한꺼번에 담기 (바꾼 파일만 골라 담기)
- `Saved`·`Binaries`·`Intermediate`·`DerivedDataCache` 커밋
- 에셋을 잠그지 않고 여럿이 동시에 고치기
- "Update branch"(화살표 없이)·GitHub Desktop "Merge into current branch"·"Update from main" — 병합 커밋이 생긴다
- 합친 브랜치로 다음 PR 올리기 (PR마다 새 이름, 8-1)
- 빌드·테스트가 깨진 채 커밋, `--no-verify`로 검사 건너뛰기
- 비밀값(토큰·비밀번호·API 키) 커밋 — push가 막히고, 막히지 않아도 이력에 남는다
- push한 커밋을 `amend`·rebase로 고쳐 쓰기, 이력 다시 쓰기(filter-repo 등) — 관리자와 상의
- 백업 없이 rebase·reset — 먼저 `git branch backup/<날짜>`, 잘못되면 `git reflog`로 되찾기
- `cherry-pick` — 같은 변경이 커밋 두 개로 생긴다. rebase를 쓴다
- 지난 커밋을 꺼내 본 상태(분리된 HEAD)에서 커밋
- 줄바꿈(CRLF/LF)·인코딩을 파일 전체에 걸쳐 바꾸기
- 무시된 파일을 `git add -f`로 억지로 넣기, 이유 없이 `.gitignore` 고치기
- `git config --global`·원격 주소 바꾸기(필요하면 이 저장소만 `--local`), 원격 브랜치 지우기(관리자가 정리), 이름 없는 stash 쌓아 두기(`git stash push -m "이유"`, 다 쓰면 정리)

---

## 8. 기능별 사용법 (단계별)

### 8-1. 브랜치 이름 — PR마다 새 이름

- 형식: `<분류>/<영역><순번>`. 예: 첫 PR `Develop/BotBalance`, 다음 PR `Develop/BotBalance2`, 그다음 `Develop/BotBalance3`.
- 이유: "Rebase and merge"는 PR 커밋을 `main` 위에 **새 커밋으로 다시 만들어** 붙인다. 합친 뒤에도 원격 작업 브랜치에는 옛 커밋이 남아, 같은 브랜치로 다음 PR을 올리려면 강제 푸시가 필요해진다(금지). 그래서 합친 브랜치는 다시 쓰지 않고 다음 순번으로 새로 만든다. 합친 브랜치는 자동으로 지우지 않는다(팀 결정).
- 새 브랜치는 항상 **최신 `main`에서** 만든다: 도구 "브랜치" 탭 → 새 브랜치 → 기준은 `origin/main`. 명령: `git fetch` → `git switch -c Develop/BotBalance2 origin/main`.
- 어떤 순번까지 썼는지는 도구 "브랜치" 탭의 원격 브랜치 목록이나 `git branch -r`로 본다.

### 8-2. worktree — 폴더를 하나 더 만들어 다른 브랜치를 동시에

**언제 쓰나**
- 에디터·빌드·측정이 원래 폴더에서 돌고 있는데 다른 브랜치를 봐야 할 때. 원래 폴더는 브랜치를 바꾸면 파일이 바뀌어(빌드 중 소스 편집 금지) 위험하다. worktree는 **다른 폴더**에 다른 브랜치를 펼쳐서 원래 폴더를 건드리지 않는다.
- 급한 수정(핫픽스)을 하던 작업을 그대로 둔 채 따로 하고 싶을 때.
- bisect를 오래 돌릴 때(8-4).

**도구로 (작업 폴더 · 복구 탭)**
1. "worktree 추가" → 세 칸을 채운다.
   - 새 폴더 전체 경로: 저장소 **밖**의 새 폴더 (예: `C:\DSFD\ProjectDSFD-wt-hotfix`). 이미 있는 폴더는 안 된다.
   - 새 브랜치 이름: 8-1 형식 (예: `Develop/HotFix2`). 비우면 기존 브랜치를 꺼낸다.
   - 기준 커밋: 보통 `origin/main`.
2. 목록에서 새 폴더를 고르고 "선택 폴더 관리" → 도구가 그 폴더를 관리 대상으로 연다. 이제 커밋·푸시·PR은 그 폴더 기준으로 한다.
3. 끝나면 위쪽 "저장소" 칸을 원래 폴더로 바꾸고 "새로고침".
4. 다 쓴 worktree는 목록에서 고르고 "선택 worktree 제거" (커밋하지 않은 변경이 있으면 Git이 거부한다. 브랜치는 남는다). 폴더를 직접 지웠다면 "worktree 정리".

**명령으로**
```bash
git fetch
git worktree add -b Develop/HotFix2 ../ProjectDSFD-wt-hotfix origin/main   # 만들기
git worktree list                                                          # 목록
git worktree remove ../ProjectDSFD-wt-hotfix                               # 지우기
```
- 문서만 고칠 때는 큰 에셋을 받지 않게: `GIT_LFS_SKIP_SMUDGE=1 git worktree add ...` (Git Bash). 이 폴더에서는 에디터를 열지 않는다.

**주의**
- 같은 브랜치를 두 폴더에 동시에 꺼낼 수 없다(Git이 막는다).
- 언리얼 프로젝트로 쓰려면 그 폴더에서 **따로 빌드**해야 한다(`Intermediate`·`Binaries`가 폴더마다 따로). 에셋도 LFS로 다시 받으므로 디스크가 수 GB 든다.
- 원래 폴더에서 측정·빌드가 도는 동안 worktree 폴더에서 또 빌드하면 CPU·메모리를 나눠 쓴다(측정이 흔들릴 수 있음). 측정 중에는 문서·코드 읽기·커밋 정도만 한다.

### 8-3. PR · 자동 검사 탭 버튼

| 버튼 | 하는 일 | 쓰는 법 |
|---|---|---|
| PR 새로고침 | 열린 PR 목록·검사·검토·병합 상태를 다시 읽는다 | 먼저 누른다. 위쪽에 로그인 계정·빌드 서버 상태도 보인다 |
| PR 만들기 | 지금 브랜치 → `main` PR | 브랜치를 먼저 push. 제목(영어)·설명(무엇을 왜, 확인한 빌드·테스트·측정)을 쓴다 |
| 충돌 미리 진단 | 목록에서 고른 PR(없으면 지금 브랜치)이 `main`보다 몇 커밋 뒤처졌는지, 합치면 충돌 나는 파일, 에셋 충돌 | 작업 폴더는 안 건드린다. 결과는 아래 칸에 |
| PR 웹으로 열기 | 브라우저로 PR 페이지 | 리뷰 댓글·라벨은 웹에서 |
| 변경 파일 보기 | PR의 전체 변경 내용 | 승인 전에 꼭 본다 |
| 검사 다시 실행 | 실패·취소된 검사만 다시 | 빌드 서버가 꺼져 있다 켜졌을 때 |
| 언리얼 빌드 수동 실행 | 그 PR 브랜치로 빌드·테스트 강제 실행 | 에셋만 바꿨지만 확인하고 싶을 때 |
| 검토 승인 | 팀원 PR 승인 | 자기 PR은 GitHub가 막는다. 근거 메모를 적는다 |
| 외부 기여자 실행 승인 | 외부인 PR의 검사 실행 허가 | **변경 내용을 먼저 본 뒤에만** (그 코드가 빌드 서버에서 돈다) |
| 병합 (Rebase and merge) | 합치기 | 모든 검사 통과·`main` 최신·충돌 없음·(팀원 PR은) 승인일 때만 된다. 안 되면 이유를 알려준다 |
| 빌드 서버 상태 / 켜기 | 빌드 서버(러너) 온라인 여부, 꺼져 있으면 켠다 | 언리얼 빌드가 오래 대기일 때 |

**라벨로 빌드 강제:** PR 웹 페이지 오른쪽 Labels → `unreal-build` 선택. 붙이는 순간 언리얼 빌드가 돈다.

### 8-4. 깃 보조 기능 탭

**bisect — 언제부터 고장났는지 찾기**
1. 먼저: 에디터·측정·빌드를 끄고, 커밋 안 한 변경을 정리한다(도구가 확인하고 막는다). 오래 걸릴 것 같으면 8-2 worktree 폴더에서 한다.
2. "bisect 시작" → 문제가 있는 커밋(보통 `HEAD`)과 정상이던 커밋(해시·태그·브랜치)을 넣는다.
3. 도구가 중간 커밋을 작업 폴더에 꺼낸다 → 그 상태에서 빌드·실행·테스트로 확인 → "이 커밋 정상" 또는 "이 커밋 문제" (확인할 수 없으면 "이 커밋 건너뛰기").
4. 몇 번 반복하면 아래 칸에 "원인 커밋을 찾았습니다"와 그 커밋이 나온다.
5. 반드시 "bisect 끝내기" → 원래 브랜치로 돌아간다. 진행 중 기록은 "bisect 기록 보기".

**rebase 전후 비교 (range-diff)**
- 브랜치를 최신 `main` 위로 옮긴(rebase) 뒤, **원격에 올라가 있던 버전과 지금 버전**을 커밋 단위로 비교한다. 내용이 그대로인지(옮기다 빠지거나 바뀐 것이 없는지) 확인할 때.
- 원격에 올라간 작업 브랜치에서 누른다.

**충돌 해결 기억 켜기 (rerere)**
- 한 번 켜 두면, 한 번 푼 충돌을 기억했다가 같은 충돌이 다시 나면 같은 해결을 넣어 준다. 이 저장소에만 켜고, 자동으로 스테이지하지 않으니 결과를 보고 스테이지한다.

**저장소 자동 정리 켜기 (maintenance)**
- 저장소를 백그라운드에서 정리해 fetch·status를 빠르게 한다. 전역 git 설정과 Windows 예약 작업이 생기므로 확인 창에서 한 번 더 묻는다. 끄기: "추가 Git 명령" 탭에 `maintenance stop`.

### 8-5. 에셋 잠그기 (LFS lock)

여럿이 같은 `.uasset`·`.umap`을 고칠 수 있으면, 고치기 전에 잠근다.
```bash
git lfs lock "Source Code/ProjectProject01/Content/MyProject/Level/PracticeLevel02.umap"   # 잠그기
git lfs locks                                                                              # 누가 무엇을 잠갔나
git lfs unlock "Source Code/ProjectProject01/Content/MyProject/Level/PracticeLevel02.umap" # PR이 합쳐진 뒤 풀기
```
다른 사람이 잠근 파일은 고치지 않는다(합칠 때 한쪽을 버려야 한다).

### 8-6. 관리자 예외로 합치기 (관리자만)

자기 PR은 승인할 사람이 자기뿐이라 "Merging is blocked"가 뜬다. 팀원 승인을 받거나, 관리자는:
- 웹: 병합 버튼 아래 "Merge without waiting for requirements to be met (bypass rules)" 체크 → Rebase and merge.
- 명령: `gh pr merge <번호> --rebase --admin --match-head-commit <PR 마지막 커밋 전체 40자>`.
- 예외로 합칠 때는 왜 그렇게 했는지 작업 기록에 남긴다.

---

### 8-7. 이슈 · 라벨 · 마일스톤 — 할 일 관리

> 설정을 어떻게 했는지, 새 저장소에 다시 설정하는 순서, 자동화 그림: 같은 폴더의 `GitHubCollabSetup.html`.

**흐름:** 이슈로 할 일 등록 → 브랜치 → PR 설명에 `Closes #이슈번호` → PR이 합쳐지면 이슈가 **자동으로 닫힘**.
닫는 말은 `close(s/d)`, `fix(es/ed)`, `resolve(s/d)` 중 아무거나. main으로 합쳐질 때만 동작한다.

| 무엇 | 어떻게 |
|---|---|
| 이슈 만들기 | 저장소 → Issues → New issue → **작업 이슈 / 버그 제보 / 밸런스 칸** 중 고르기(양식이 나옴). 빈 이슈도 됨 |
| 라벨 | GitHub 기본 10개(bug, enhancement, documentation …)는 그대로 쓰고, 영역은 **`영역: <브랜치의 영역>`** (Bots, Multiplay, LoginAndDB, Level, VFX, Art, Build, GitTool, WorkLog). PR에는 바뀐 파일을 보고 영역 라벨이 **자동으로** 붙는다(일부 영역만, 나머지는 직접) |
| 보드 | **ProjectDSFD 작업 보드** (https://github.com/users/maru3172/projects/2, 이 저장소 전용). 칸: **Backlog**(언젠가) → **Ready**(이번 주) → **In progress**(브랜치 작업 중) → **In review**(PR 검사·승인 대기) → **Done**(합쳐짐·닫힘). 양식으로 만든 이슈는 보드에 바로 들어가고, 닫히거나 PR이 합쳐지면 Done으로 저절로 옮겨진다. Priority(P0·P1·P2)·Size(XS–XL) 칸으로 우선순위와 크기를 적는다 |
| 마일스톤 | **주 단위** `Week 15`(12-07 ~ 12-13), `Week 16` … (매주 월요일 자동 생성) 이번 주에 끝낼 이슈와 PR에 붙인다. 마일스톤 화면에서 진행률(%)을 본다 |
| PR 양식 | PR을 열면 제목 형식(`<타입>(<영역>): <제목>`), "무엇을, 왜", "연결된 이슈", 확인 목록이 미리 채워진다. 확인 목록에는 맵 · 블루프린트(에셋)를 바꿨으면 그 파일을 적는 줄과, 에디터 플레이(PIE)로 직접 해 봤는지 체크가 있다 — 맵 · 블루프린트는 바이너리라 리뷰어가 바뀐 곳을 볼 수 없어서 PR에 적어야 한다(12-16). 버그 이슈는 **발생 환경**(에디터 플레이 · 패키지 빌드 · 데디케이티드 서버 · 모름)을 꼭 고른다 |
| 자동 병합 | Git 관리 도구로 올리면 자동으로 켜진다(GitHub Desktop · 웹은 PR 화면 **Enable auto-merge → Rebase and merge**). 자동 병합 토큰이 등록되면 Desktop · 웹으로 올려도 PR을 열고 몇 분 안에 서버가 켠다(초안 PR은 **Ready for review**를 누른 뒤). 누가 **Disable auto-merge**로 끈 PR은 서버가 다시 켜지 않는다. 한 PR만 저절로 합쳐지지 않게 하려면 초안으로 열거나 **Disable auto-merge**. 끄려면 **Disable auto-merge**. 승인과 검사가 다 끝나는 순간 저절로 합쳐진다(기다렸다 누를 필요 없음) |
| 뒤처진 PR | PR 화면에 **Update branch** 버튼이 항상 보인다 → 옆 ▼ → **Update with rebase** |


#### 이슈 쓰는 법 — 처음부터 끝까지 (예: "M5 승률이 낮다")

**① 이슈 만들기**
1. 저장소 → **Issues** 탭 → 초록 **New issue**.
2. 양식을 고른다. **작업 이슈**(만들기·고치기·정리) / **버그 제보**(잘못된 동작·크래시·빌드 실패) / **밸런스 칸**(승률표 칸). 양식이 안 맞으면 아래쪽 **Blank issue**.
3. 제목은 `[작업]`·`[버그]`·`[밸런스]` 뒤에 한 줄로. 예: `[밸런스] M5 생존자 승률 15.0%`.
4. 양식 칸을 채운다(빨간 * 은 꼭). 밸런스 칸은 측정 이름·결과·목표·오차·바꿀 손잡이와 이유.
5. 오른쪽 옆 칸을 고른다:
   - **Assignees**: 맡을 사람(나면 *assign yourself*).
   - **Labels**: 양식이 붙인 라벨에 **`영역: …`** 하나를 더한다(밸런스 양식은 `영역: Bots`가 이미 붙음).
   - **Projects**: 양식으로 만들면 **ProjectDSFD 작업 보드**가 이미 들어가 있다.
   - **Milestone**: 이번 주에 끝낼 거면 **Week 15**(다음 주면 Week 16), 언제 할지 모르면 비워 둔다.
6. **Create**. 이슈 번호(예: `#21`)가 생긴다.

**② 보드에서 순서 정하기**
- 보드(https://github.com/users/maru3172/projects/2)에서 새 카드는 **Backlog**에 들어간다.
- 이번 주에 할 거면 **Ready**로 끌어 놓고, 카드를 눌러 **Priority**(P0 급함 · P1 이번 주 · P2 여유)와 **Size**(XS 몇 분 ~ XL 며칠)를 고른다.

**③ 작업 시작**
- 카드를 **In progress**로 옮기고, 브랜치를 만든다(쉬운 작업 ② 또는 `git switch -c Develop/<영역><순번> origin/main`).
- 이슈에 진행 상황을 댓글로 남겨도 된다. 다른 이슈·PR은 `#번호`로 쓰면 링크가 된다.

**④ PR 열기**
- PR 설명의 **연결된 이슈** 칸에 `Closes #21`을 적는다(이슈가 여러 개면 줄마다 하나: `Closes #21` ↵ `Closes #22`).
- 이슈에 PR이 연결되면 보드 카드가 **In review**로 저절로 옮겨진다.

**⑤ 합치면 끝**
- PR이 main에 합쳐지면 이슈가 **자동으로 닫히고** 카드가 **Done**으로 간다. 손으로 닫을 필요 없다.
- 이슈만 닫고 싶을 때(하지 않기로 함·중복): 이슈 아래 **Close issue ▾ → Close as not planned**(또는 duplicate 라벨).

**자주 묻는 것**
| 질문 | 답 |
|---|---|
| PR 없이 끝난 일은? | 이슈에 결과를 댓글로 남기고 **Close issue** |
| 큰 일을 나누려면? | 큰 이슈 아래 **Create sub-issue**(하위 이슈)로 쪼갠다. 진행률이 부모 이슈에 보인다 |
| 다시 열어야 하면? | 닫힌 이슈의 **Reopen issue** → 보드 카드가 In progress로 돌아온다 |
| 이슈 번호를 커밋에도 쓰나? | 커밋 꼬리말에 `Refs: #21`(참고만) 또는 `Resolves: #21`(합쳐지면 닫힘)을 써도 된다. 보통은 PR 설명의 `Closes`로 충분 |
| 마일스톤 진행률은? | Issues → **Milestones** → Week 15: 이 주에 붙인 이슈·PR 중 닫힌 비율 |

#### 그 밖에 자동으로 되는 것
| 상황 | 어떻게 되나 / 할 일 |
|---|---|
| push가 **"Push cannot contain secrets"**로 막힘 | 비밀값(토큰·비밀번호·API 키)이 든 커밋을 GitHub이 올리기 전에 막은 것. 화면에 나온 파일·줄에서 비밀값을 지우고 다시 커밋(`git commit --amend` 또는 새 커밋, 막힌 커밋은 아직 안 올라갔음). 진짜 비밀값이 아니면 관리자에게 |
| **dependabot**이 올린 `ci(...)` PR | 워크플로에서 쓰는 Actions의 새 버전 알림(매주 월요일). **작은 버전(수정 · 부 버전)은 봇이 승인하고 검사가 통과하면 저절로 합쳐진다.** 큰 버전(예: v5 → v7)만 사람이 검사를 보고 승인 → 합치기. 깨지면 그대로 두고 관리자에게 |
| **dependabot**이 올린 `fix(...)` PR | 협업 도구 부품에 보안 구멍이 알려져 고친 버전으로 올리는 PR(경고가 뜨면 바로). 작은 버전은 **Tools build가 통과하면 봇이 승인 · 합치기**까지 하고, 관리자에게 "Daybook 배포본 다시 만들기" 이슈가 열린다. 큰 버전은 사람이 승인. 관리자가 새 Daybook 배포본을 나눠 주면, Daybook을 완전히 닫고 `Daybook.exe` · `runtime` · `app`만 교체한다(자료 폴더는 그대로) |
| dependabot PR이 "main보다 뒤처짐" | PR에 댓글 `@dependabot rebase`. dependabot PR에는 직접 커밋하지 않는다(하면 dependabot이 손을 뗌) |
| PR에 **Tools build** 검사가 붙음 | 협업 도구·Git 관리 도구 폴더를 바꾼 PR이면 GitHub 서버가 두 도구를 빌드해 본다. 실패하면 로그를 보고 고쳐 다시 push(필수 검사는 아님) |
| 마일스톤 `Week N`이 저절로 생김 | 매주 월요일 09:00에 이번 주·다음 주 마일스톤이 자동으로 만들어진다. 손으로 만들 필요 없음 |
| Releases에 **Draft**(초안)가 생기고 계속 바뀜 | PR이 main에 합쳐질 때마다 다음 버전 번호와 릴리스 노트 초안이 자동으로 갱신된다(8-8). 출시(Publish)는 관리자가 플레이 테스트·제출·시연 때만 누른다 |
| Git 관리 도구가 새로 바뀜(PR로 합쳐짐) | ① 최신 받기 → 도구 창을 닫고 `Start-GitManager.cmd`로 다시 켜기. 켤 때 바뀐 소스를 보고 스스로 새로 빌드한다(10–30초) |
| Security 탭 경고가 **Closed** | 이유를 본다: Fixed(고쳐짐) · Dismissed(사람이 닫음) · Auto-dismissed(개발용이라 위험 낮다고 GitHub이 닫음, 고친 건 아님). Open이 남은 문제 |

### 8-8. 버전 · 릴리스 — 초안은 자동, 출시는 버튼

PR이 main에 합쳐질 때마다 GitHub이 **다음 버전 번호**와 **릴리스 노트 초안**을 자동으로 고쳐 둔다(저장소 → Releases → **Draft**). 태그와 릴리스는 사람이 Publish를 눌러야 만들어진다. 팀원이 할 일은 **PR 제목을 커밋 메시지 형식으로 쓰는 것**뿐이다(3-2).

| PR 제목 타입 | 릴리스 노트 칸 | 다음 버전 (예: 지금 0.2.0) |
|---|---|---|
| `feat` | 새 기능 | 0.3.0 (부 버전) |
| `fix` | 버그 수정 · 밸런스 | 0.2.1 (수정 버전) |
| `perf` · `refactor` · `style` | 성능 · 구조 정리 | 0.2.1 |
| `build` · `ci` | 빌드 · 자동 검사 | 0.2.1 |
| `docs` | 문서 | 0.2.1 |
| 형식이 아닌 제목 | 그 밖 | 0.2.1 |
| 호환이 깨지는 변경(`feat!`, 꼬리말 `BREAKING CHANGE`) | 타입대로 | 0.3.0 — 출시 전(1.0 이전)이라 부 버전까지만 |

한 번 출시한 뒤 합쳐진 PR 가운데 가장 큰 것이 다음 번호를 정한다(`feat`가 하나라도 있으면 부 버전). 기준 릴리스는 **v0.1.0**(12-10, 그때까지의 전부)이라 그 뒤 첫 출시는 0.1.1 또는 0.2.0.

**출시하는 법 (관리자, 플레이 테스트 · 제출 · 시연 때만)**
1. 출시할 내용이 모두 main에 들어갔는지 확인한다.
2. 저장소 → **Releases** → 맨 위 **Draft**의 연필(Edit).
3. 버전(`v0.x.y`)과 노트를 훑어본다. 필요하면 노트에 한두 줄 설명을 덧붙인다.
4. 실행 파일을 나눠 줄 거면 패키징한 zip을 아래 칸에 끌어다 붙인다(패키징 자동화는 아직 없음).
5. **Publish release** → main 최신 커밋에 `v0.x.y` 태그가 붙고 릴리스가 공개된다.

| 상황 | 이렇게 |
|---|---|
| PR이 엉뚱한 칸("그 밖")에 들어감 | 합쳐진 PR의 제목을 형식에 맞게 고친 뒤 Actions → **Release draft** → Run workflow로 초안을 다시 만든다 |
| 출시할 일이 없다 | 아무것도 안 해도 된다. 초안은 계속 쌓이기만 하고 공개되지 않는다 |
| 잘못 출시함 | 지우지 말고 관리자에게. 태그를 지우면 그 버전을 받은 사람이 어느 코드인지 알 수 없게 된다 |

## 9. 관리자용 (빌드 서버 · 설정)

- 빌드 서버: `C:\actions-runner`, 이름 `MARU3172-unreal`, 라벨 `unreal`. Windows 로그인 때 작업 스케줄러 작업 `GitHub Actions Runner (ProjectDSFD unreal)`이 자동으로 켠다. 상태 확인·켜기는 도구의 "빌드 서버 상태 / 빌드 서버 켜기".
- `main` 보호: 필수 검사 `checks`·`build`, 최신 기준 필수, 승인 1명(새 커밋 시 무효), 대화 해결 필수, 선형 이력, 강제 푸시·삭제 금지, 관리자 예외.
- 저장소 병합 방식: Rebase and merge · Squash and merge만 허용 (병합 커밋 끔).
- 공개 저장소라 외부 기여자의 PR 검사는 모두 승인 뒤에 돈다(도구의 "외부 기여자 실행 승인" — 변경 내용을 먼저 확인).
- 워크플로: `.github/workflows/repo-checks.yml`, `.github/workflows/unreal-build.yml`. 도입 기록: `Docs/WorkLogs/2026-12-08_PR병합_자동빌드확인.md`.
