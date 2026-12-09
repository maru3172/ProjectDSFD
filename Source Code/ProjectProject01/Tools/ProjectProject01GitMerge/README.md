# Git 관리 도구

`Start-GitManager.cmd`를 더블클릭하면 별도 창이 열립니다. 첫 실행이나 소스 변경 후에는 자동으로 빌드합니다. 실행 파일은 프로젝트의 `Saved/GitManager/ProjectDFSDGitManager.exe`입니다. Git·Git LFS·PowerShell 7·.NET 8 Desktop Runtime이 설치된 개발 PC용 도구입니다.

| 탭 | 기능 |
| --- | --- |
| 쉬운 작업 (첫 화면) | 작업 순서대로 큰 버튼 6개: ① 최신 받기(fetch, main이면 pull --ff-only) ② 새 작업 시작(최신 origin/main에서 새 이름 브랜치, 다음 순번 제안, 쓴 이름은 거부) ③ 저장하기(체크한 파일만 커밋, Saved·Binaries·Intermediate·DerivedDataCache는 체크 해제) ④ 올리기(강제 푸시 없음, main 거부) ⑤ PR 만들기(이미 있으면 안내) ⑥ 검사·승인·합치기(막힌 이유와 할 일을 알려 주고 조건이 되면 Rebase and merge). 지금 상태와 "다음 할 일" 표시, 팀원 PR 검토, 가이드 열기. "고급 기능 보기"를 체크해야 아래 10개 탭이 보인다(PC마다 기억). 쉬운 화면에서는 저장소 줄·경로 줄·탭 줄·로그 칸을 숨긴다("로그 보기"로 로그만 켤 수 있음). 고급 탭마다 맨 위에 "이 탭에서 하는 일" 한 줄, 자주 안 쓰는 버튼은 탭마다 "더 보기 ▾" 하나로 접힘. 변경 목록·커밋 이력·PR 목록은 아래 칸과의 경계를 끌어 크기를 바꿀 수 있다. 고급 화면은 위쪽 탭 줄 대신 왼쪽 메뉴(작업 · 기록 · 브랜치·원격 · 합치기·PR · 도구)로 고르고, 화면마다 버튼이 "보기 / 바꾸기 / 조심" 줄로 나뉜다(주된 일은 파랑, 지우거나 이력을 바꾸는 일은 빨강). 모든 버튼에 마우스를 올리면 하는 일이 뜬다 |
| 에셋 보호 병합 | 가져올 브랜치 → 대상 브랜치 선택, 에셋 판정, 버전별 선택, 독립 검토 폴더 생성 |
| 변경 · 커밋 | 파일별/전체 스테이지, 취소, 변경 비교, 작업 변경 버리기, 커밋, amend, 마지막 커밋 취소 |
| 커밋 이력 | 브랜치별 최신 100개, 커밋 상세, revert, cherry-pick, reset, 마지막 메시지 수정, 중간 커밋 삭제, 태그 |
| 브랜치 | 최신 해시·일시·내용, checkout, 생성·이름 변경·삭제, merge, rebase, 충돌 해결 후 계속·중단 |
| 스태시 | 임시 보관, 내용 확인, 적용, pop, 삭제 |
| 원격 · 태그 · LFS | fetch, pull, push, force-with-lease, 원격 설정, 원격 브랜치 삭제, 태그, LFS, 객체 검사 |
| 작업 폴더 · 복구 | worktree 생성·전환·제거, reflog, 미추적 파일 정리 |
| PR · 자동 검사 | 열린 PR 목록(자동 검사 통과·진행·실패, 검토 상태, 병합 가능 여부), 선택 PR의 검사·바뀐 파일, 변경 보기, 검사 다시 실행, 언리얼 빌드 수동 실행, 검토 승인(남의 PR), 외부 기여자 실행 승인, "Rebase and merge" PR 만들기(푸시된 현재 브랜치 → main), 충돌 미리 진단(뒤처진·앞선 커밋 수, merge-tree 충돌 파일·에셋 충돌, 작업 폴더 안 건드림), 병합(모든 검사 통과·main 최신·남의 PR은 승인 뒤에만, 병합 커밋 없음), 빌드 서버(셀프 호스트 러너) 상태 확인·켜기, 팀원 빌드 서버 등록 토큰 만들기(관리자만, 1시간 유효, 클립보드로만 전달). GitHub CLI(`gh`) 로그인이 필요하다 |
| 깃 보조 기능 | bisect(문제 커밋·정상 커밋 지정 → 정상/문제/건너뛰기로 원인 커밋 찾기, 기록 보기, 끝내기; 에디터·측정·빌드 중이거나 미커밋 변경이 있으면 막음), rebase 전후 비교(range-diff: 원격 버전 ↔ 지금 버전), 충돌 해결 기억(rerere, 이 저장소만, 자동 스테이지 안 함), 저장소 자동 정리(maintenance, 전역 설정·예약 작업이 바뀌어 확인 뒤) |
| 추가 Git 명령 | 버튼으로 제공하지 않은 Git 명령을 직접 실행. 별도 셸 명령이 아닌 Git 인수로 전달 |

현재 폴더의 브랜치와 무관하게 두 브랜치를 비교할 수 있습니다. 병합 대상은 로컬 브랜치이며 원격 브랜치는 로컬 추적 브랜치를 만든 후 대상으로 선택합니다. 원격의 최신 상태는 fetch로 갱신합니다.

일반 merge/rebase/reset 등은 상단에 표시된 **현재 작업 폴더**에 적용됩니다. 에셋 보호 병합은 **독립 검토 폴더**에만 준비합니다. 검토 폴더를 관리 대상으로 열어 충돌을 해결하고 커밋한 뒤 대상 브랜치에 병합하세요. 대상 브랜치에 자동 커밋하거나 자동 push하지 않습니다.

커밋 삭제는 현재 브랜치의 일반 커밋과 이후 선형 이력에서 지원합니다. 최초·병합 커밋 삭제와 별도 편집기가 필요한 대화형 명령은 외부 Git 도구를 사용합니다. 원격 인증은 기존 Git 자격 증명 설정을 사용합니다.

## 명령줄에서 에셋 보호 병합

PowerShell 7에서 실행합니다. 실제 작업 폴더와 대상 브랜치는 변경하지 않으며, 커밋하지 않은 작업은 가져오지 않습니다. `-TargetBranch`로 어느 로컬 브랜치든 대상으로 정할 수 있고, 생략할 때만 `main`을 사용합니다.

```powershell
pwsh -File "C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Tools\ProjectProject01GitMerge\Review-Merge.ps1" -SourceRef "가져올브랜치" -TargetBranch "대상브랜치"
```

출력된 `PlanFile`의 JSON 옆에 같은 이름의 Markdown 보고서가 생성됩니다.

| 에셋 상태 | 기본 선택 |
| --- | --- |
| 가져올 브랜치에서 새로 추가 | 가져오기 |
| 대상 브랜치의 마지막 에셋 변경을 포함한 후 수정 | 가져오기 |
| 대상 브랜치보다 이전 에셋 | 대상 유지 |
| 양쪽에서 별도로 수정, 삭제 충돌 | 대상 유지 + 직접 검토 표시 |

판별 기준은 Git 변경 이력입니다. 저장 시각·파일 수정 시각·엔진 버전으로 내용의 신구를 판단하지 않습니다. 새 커밋도 의도적으로 옛 내용을 저장할 수 있으므로 실제 내용의 적합성은 에디터에서 확인해야 합니다.

계획을 확인한 뒤 별도 폴더에서 병합을 준비합니다.

```powershell
pwsh -File "C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Tools\ProjectProject01GitMerge\Review-Merge.ps1" -Action Prepare -PlanFile "출력된 계획 JSON의 전체 경로"
```

검토 표시된 에셋 중 원본 버전을 가져오려면 저장소 기준 경로를 명시합니다.

```powershell
pwsh -File "C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Tools\ProjectProject01GitMerge\Review-Merge.ps1" -Action Prepare -PlanFile "계획 JSON 전체 경로" -SourceAsset "Source Code/ProjectProject01/Content/MyProject/Level/예시.umap"
```

`PreviewPath`에 독립된 worktree, `PreviewBranch`에 검토 브랜치를 만듭니다. 코드 충돌은 `CodeConflicts`에 남으며 직접 해결해야 합니다. 에셋의 `reviewRequired`가 남아 있어도 검토 폴더는 만들지만, 승인·병합 완료를 의미하지 않습니다.

LFS 파일은 이 폴더에서 포인터 상태로 준비합니다. 에디터로 열기 전 검토 폴더에서 `git lfs checkout`을 실행하세요. 로컬에 객체가 없으면 원격에서 가져와야 합니다. 원래 에디터를 이 검토 폴더로 바꾸지 말고 프로젝트 전체를 별도로 여세요.

검토·충돌 해결·실행 확인 후 검토 브랜치를 커밋하고 대상 브랜치에 병합합니다. 중간에 대상이나 원본 브랜치가 바뀌면 계획부터 다시 만드세요. 이 도구는 기존 GitHub Desktop의 일반 병합 버튼 동작을 바꾸지 않습니다.

브랜치 전환 때마다 에디터가 다른 버전의 에셋을 저장하는 일을 줄이려면 브랜치별 worktree를 따로 사용하고, 실행 중인 에디터·테스트가 사용하는 폴더에서는 브랜치를 전환하지 마세요.

회귀 검사는 같은 폴더의 `Test-ReviewMerge.ps1`로 실행합니다. 실제 프로젝트 브랜치 대신 `Saved/GitMergeTests` 아래 독립 저장소에서 검사합니다.
