# 마네킹 몸 충돌 비용 개선 (2026-12-29) 원자료

작업일지: `Docs/WorkLogs/2026-12-29_마네킹_몸_충돌_비용_개선.md` (PR #171). PC 이름, Windows 사용자 이름, 내부 네트워크 주소는 가렸습니다.

| 묶음 | 내용 | 작업일지 |
|---|---|---|
| MannequinOverlapUse | 메시의 겹침을 듣는 곳 기록(싱글 · 멀티 1판씩) | 고치기 전 확인 |
| BodyOverlapFrame, BodyOverlapFrame2 | 겹침의 첫 결과(단계 이름을 모두 기록, 한 판씩). `old_DISCARDED_…`는 아침 파일을 다시 읽은 것이라 쓰지 않음 | 1-1절 |
| MannequinBoneCheck, MannequinBoneCheck2 | 늦은 뼈와 새 뼈의 시야 답 비교 | 2-1절 |
| GazeBatchCheck | 시야 검사를 한 번에 나눈 답과 예전 답 비교 | 3-1절 |
| GazeCostStudy | 넣지 않은 세 방법의 효과와 달라지는 답 | 3-2절 |
| IdleBodyStudy | 쉬게 할 수 있는 마네킹 세기 | 3-3절 |
| BodyFinalFrame | 최종 코드에 남은 비용(단계 이름을 모두 기록, 한 판씩) | 3-4절 |
| BodyStepsUsage | 단계별 시간과 점유율 60판. `*.frames.csv`는 프레임별 값(네 열만), `redone/`은 버린 세 판 | 0절 |
| BodyStepsSpread | 분산도 비교 480판 | 4절 |
| Checks | 자동 검사 로그(화면 끈 것 48개, 화면 켠 것 58개) | 진행 기록 |
| Scripts | 측정과 계산에 쓴 스크립트 | |

표를 다시 만들기: `node steps_report2.js BodyStepsUsage-20261229 main,s169,overlap,bones,gaze`
