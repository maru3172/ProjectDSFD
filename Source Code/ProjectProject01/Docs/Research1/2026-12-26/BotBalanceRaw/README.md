# 봇 밸런스 · 추격 비교 원본 로그

측정의 **로그 전체**다. 결과 줄만 뽑지 않고 모든 줄을 남겼다. 공개 저장소라 개인 정보만 가렸다: Windows 사용자 이름 → `USER`, PC 이름 → `PC`, 집 안 네트워크 주소 → `192.168.x.x`, PC 로그인 식별값 → `ID` (`scripts/redact.js`). 줄 수와 측정 내용은 바뀌지 않았다.

- 풀기: `tar -xJf F1M.tar.xz`
- `F1M` ~ `F9_P3`, `G*`, `K4_K1`, `R5_Z25`: 2026-12-20 이후 밸런스 측정(새 조건).
- `F11` ~ `F20_*`: 마네킹 수를 난이도마다 다르게 한 뒤의 측정. `F18_P5`는 F18 빌드로 잰 P5 칸이다. 이름의 뜻과 회차마다 바꾼 것은 `Docs/WorkLogs/2026-12-20_밸런스_새조건_15칸_측정.md` 맨 위 표에 있다.
- `Old_*`: 그 전 밸런스 측정. 2026-12-19 스위치 수정 전이라 **새 조건과 비교하지 않는다**.
- `SimLogs`: 2026-12-18 추격 AI 비교(기존 AI · 연쇄형)와 파트너 측정 실행 로그.
- `SeedQA`: 싱글 셔터 시드 검사 로그. `JobOutputs`: 측정 대기열이 남긴 빌드 · 검사 · 판 수 기록.
- `D1P1`: 12-25 P1 접촉 진단(`2026-12-25_P1_접촉_진단.md`).
- `MANIFEST.tsv`: 파일마다 크기와 sha256, 그리고 가리기 전 원본의 크기와 sha256(원본은 측정한 PC에 있다). 다시 풀어 확인했다(`scripts/verify_raw.js`).
- `scripts/`: 측정 대기열, 분석 스크립트, 판정 줄(`queue.log`).
- 올리기 전에 비밀번호 · 토큰 · 키 · 이메일이 없는지 검사했다(`scripts/secretscan.js`).
- 설명과 판정은 `Docs/WorkLogs/2026-12-20_밸런스_새조건_15칸_측정.md`와 그 전 날짜의 밸런스 일지에 있다.
- 판정에 쓰지 않은 측정도 넣었다: `G6S4`(시작 직후 멈춤), `Z25S1` · `R5S4b`(메모리 부족으로 멈춤), `F9P1`(63판에서 멈춤), `K1S3`(1배속 6판).
- 작업일지에서 `Docs/Research1/2026-12-24/…` · `2026-12-25/BalanceF…`로 적은 F3 ~ F5 자료는 이 묶음의 `F3M` ~ `F5M`에 전체가 있다. 대기열 기록과 분석 결과표만 원래 위치에 남겼다.

## 2027-01-01에 더 넣은 스크립트
| 무엇 | 파일 |
|---|---|
| 측정 대기열 | `body2` ~ `body7_queue.sh`(마네킹 수 찾기), `final` ~ `final14_queue.sh`(F13 ~ F20 확인 경기) |
| 승률 세기 | `wins.js`, `losses.js`, `pool.js`, `by_bodies.js`(마네킹 수별), `p3_compare.js` |
| 다음 값 계산 | `share_fit.js`, `scount.js`, `scount2.js`, `park.js`, `joint.js`, `prior.js` |
| 이상한 판 찾기 | `timeout_place.js`(시간 초과가 난 곳), `stuck_scan.js`(길 밖에 갇힌 봇), `stall_view.js` |
| 빌드 · 값 바꾸기 | `f3_patch.js` ~ `f20_edit.js`, `f18_build.sh` ~ `f20_build.sh`, `regress.sh`(전체 검사) |
| 올리기 · 대조 | `upload_raw.sh`, `sync_log.sh`, `sync_code.sh`, `audit_raw.js`, `folders_audit.js`, `contained.js` |
| 메모리 지키기 | `memory_guard.ps1`, `memory_guard14.ps1` |

경로 속 사용자 이름은 `USER`로 가렸다. 그대로 실행하려면 자기 경로로 바꿔야 한다.
