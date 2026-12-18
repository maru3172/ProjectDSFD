# 2026-12-17 Development 게임 빌드 오류 수정

## 요약
| 항목 | 내용 |
|---|---|
| 상황 | 남은 확인 3번(패키지 CSV)을 위해 Development 클라이언트를 패키징했다(Shipping은 명령줄 맵을 무시해서). |
| 문제 | Development 게임 빌드가 컴파일 오류 15개로 실패했다(모두 `ProjectReactiveLightTests.cpp`, `ProjectLightVariation` 이름을 찾지 못함). |
| 원인 | 이 파일의 두 번째 테스트 묶음(`#if WITH_DEV_AUTOMATION_TESTS`, 조명 밝기 변화 테스트)은 에디터가 아닌 게임 빌드에서도 컴파일되는데, 그 묶음이 쓰는 `ProjectLightVariation.h`는 첫 번째 묶음(`#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR`) 안에서만 포함했다. 에디터 빌드는 첫 묶음이 켜져 있고, Shipping은 테스트가 꺼져 있어 둘 다 통과했으므로 Development 게임 빌드에서만 드러났다. |
| 결과 | 두 번째 묶음 안에 `Misc/AutomationTest.h` · `ProjectLightVariation.h`를 직접 포함. Development 패키징 성공(BuildCookRun `BUILD SUCCESSFUL`), 그 패키지로 3번 확인까지 마침. |
| 대처 | 게임 빌드에서도 켜지는 테스트 묶음은 자기 헤더를 직접 포함한다. 빌드 서버는 에디터 대상만 빌드하므로 이런 오류는 Development 게임 패키징 때만 보인다. |

## 이슈 · PR · 커밋 (12-19 로그 점검에서 보충)
- 이슈 #77 "[버그] Development 게임 빌드가 조명 테스트에서 컴파일 실패", PR #78 "fix(Build): Include light helpers in game builds"(병합)
- 커밋: 8ff9262 "fix(Build): Include light helpers in game builds"
