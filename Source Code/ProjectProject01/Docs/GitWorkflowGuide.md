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
    C --> D[PR 만들기]
    D --> E[자동 검사<br/>저절로 돎]
    E --> F[팀원 1명 검토 · 승인]
    F --> G[병합<br/>Rebase and merge]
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

## 3. 사용 방법 — Git 관리 도구 하나로

`Source Code/ProjectProject01/Tools/ProjectProject01GitMerge/Start-GitManager.cmd` 더블클릭.
PR 관련 기능은 GitHub CLI 로그인이 필요하다(처음 한 번: `gh auth login`).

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

## 4. 자동 검사

| 검사 | 어디서 | 언제 | 무엇을 |
|---|---|---|---|
| `checks` (가벼운 검사) | GitHub 서버 | 모든 PR·푸시, 십수 초 | 에셋이 LFS로 올라갔는지, 100MB 넘는 파일, `Saved`·`Binaries` 등 빌드 폴더, 비밀값 흔적 |
| `build` (언리얼 빌드) | 빌드 서버(팀 PC 1대) | **필요할 때만** | 프로젝트 빌드 + 단위 테스트 |

**언리얼 빌드가 도는 경우:** `Source/`, `Plugins/`, `Config/`, `.uproject`, 빌드 스크립트, 빌드 워크플로가 바뀌었을 때 / PR에 `unreal-build` 라벨을 붙였을 때 / 도구의 "언리얼 빌드 수동 실행".
**안 도는 경우:** 에셋(`Content`)·문서만 바뀌었을 때 → "건너뜀"이 되고 통과로 친다. 빌드 서버가 꺼져 있어도 막히지 않는다.

**걸리는 시간:** 가벼운 검사 십수 초, 언리얼 빌드 약 3–6분(처음 한 번은 더 걸림).
빌드 서버에서 에디터·측정·다른 빌드가 돌고 있으면 끝날 때까지 기다렸다가 시작한다.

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

## 6. 상황별 대처

| 상황 | 이렇게 |
|---|---|
| 내 PR이 "Merging is blocked (승인 필요)" | 자기 PR은 GitHub가 자기 승인을 막는다 → 팀원에게 검토·승인 요청 (관리자는 예외로 합칠 수 있음) |
| 팀원 PR이 왔다 | 바뀐 파일·검사 결과를 보고 괜찮으면 "검토 승인" |
| 승인 뒤 새 커밋을 올렸다 | 이전 승인은 무효가 된다 → 다시 승인 받기 |
| 리뷰 댓글이 남아 있다 | 대화를 해결(Resolve)해야 합칠 수 있다 |
| 언리얼 빌드가 "대기"로 오래 있음 | 빌드 서버가 에디터·측정이 끝나기를 기다리는 중 → 기다리기 |
| 언리얼 빌드가 24시간 대기 후 실패 | 빌드 서버 PC가 꺼져 있었음 → 켠 뒤 "검사 다시 실행" |
| 언제부터 고장났는지 찾고 싶다 | "깃 보조 기능" 탭 → bisect 시작 (에디터·빌드 중에는 막힘, 길게 볼 땐 worktree에서) |
| rebase 뒤 내용이 그대로인지 보고 싶다 | "깃 보조 기능" → rebase 전후 비교 (range-diff) |
| 빌드·측정 중인데 다른 브랜치를 작업해야 한다 | "작업 폴더 · 복구" → worktree 추가 → 그 폴더에서 작업 (원래 폴더 파일은 그대로) |
| 검사가 "cancelled"·"The operation was canceled"로 끝남 | 같은 브랜치에 바로 다음 push가 와서 옛 실행이 자동 취소된 것(정상). 새 커밋으로 다시 돈 실행의 결과를 본다 |
| 작업 기록(WorkLog)만 올린다 | `Document/WorkLogUpload<순번>` 새 브랜치로 PR (8-1) |

---

## 7. 하지 않는 것

- `main`에 직접 푸시, 강제 푸시(`--force`)
- `git revert` (푸시한 변경을 물러야 하면 팀과 상의 후 고치는 새 커밋)
- 그냥 `git pull` (반드시 `--ff-only`, 2장 설정)
- `git add -A`로 한꺼번에 담기 (바꾼 파일만 골라 담기)
- `Saved`·`Binaries`·`Intermediate`·`DerivedDataCache` 커밋
- 에셋을 잠그지 않고 여럿이 동시에 고치기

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

## 9. 관리자용 (빌드 서버 · 설정)

- 빌드 서버: `C:\actions-runner`, 이름 `MARU3172-unreal`, 라벨 `unreal`. Windows 로그인 때 작업 스케줄러 작업 `GitHub Actions Runner (ProjectDSFD unreal)`이 자동으로 켠다. 상태 확인·켜기는 도구의 "빌드 서버 상태 / 빌드 서버 켜기".
- `main` 보호: 필수 검사 `checks`·`build`, 최신 기준 필수, 승인 1명(새 커밋 시 무효), 대화 해결 필수, 선형 이력, 강제 푸시·삭제 금지, 관리자 예외.
- 저장소 병합 방식: Rebase and merge · Squash and merge만 허용 (병합 커밋 끔).
- 공개 저장소라 외부 기여자의 PR 검사는 모두 승인 뒤에 돈다(도구의 "외부 기여자 실행 승인" — 변경 내용을 먼저 확인).
- 워크플로: `.github/workflows/repo-checks.yml`, `.github/workflows/unreal-build.yml`. 도입 기록: `Docs/WorkLogs/2026-12-08_PR병합_자동빌드확인.md`.
