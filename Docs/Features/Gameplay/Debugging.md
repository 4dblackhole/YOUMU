# 플레이 디버그와 테스트

Debug 빌드의 정지·시간 탐색, 디버그 실행, 확인용 채보, 판정 회귀 테스트다.
결정: [DEBUG-01](../../Design/Decisions.md#debug-01-디버그-조작). 포커스·판정은 [Rules](Rules.md)의 공통 규칙 그대로다.

## Debug 빌드의 정지·시간 탐색

일반 곡 플레이 중에도 쓴다. Release 빌드는 F9와 1~4에 이 기능을 할당하지 않는다. Space는 [SKIP](Presentation.md#skip) 키다.

| 키 | 동작 |
| --- | --- |
| `F9` | 디버그 정지 진입. 다시 누르면 정지 시각부터 음악과 타이머 재개(음악 탐색 준비가 끝난 뒤 함께 시작). 연주 키로 정하면 연주가 이긴다 |
| `1` / `2` | 누르는 동안 뒤/앞으로 이동. 실제 1초에 채보 시간 1초(Accelerate와 무관) |
| `3` / `4` | 누를 때마다 정확히 −1 ms / +1 ms. 누르고 있어도 반복하지 않음 |
| `Escape` | 타겟이 남아 있으면 [일시정지 메뉴](Pause.md), 모든 레인이 끝났으면 리절트. 메뉴 안에서는 디버그 탐색과 노트 판정 없음 |

- 디버그 정지는 타이머·노트 이동·음악을 멈추지만 노트 키 입력·판정·히트사운드는 계속 처리한다.
- 같은 프레임의 입력은 Raw Input 순서대로, F9 이전은 원래 시각, 이후는 정지 시각으로 판정한다.
- 시간 탐색(1~4)은 디버그 정지 중에만 작동한다.
- 뒤로 이동하면 이동 시각 이상의 판정을 취소하고 그 이전 입력·판정 이력을 복원한다. 복원 중 과거 MISS를 화면 피드백으로
  다시 보내지 않으며, 앞선 결과와 ESC 메뉴 사용 기록은 유지한다.
- 시간만 탐색해도 [포커스 규칙](Rules.md#lane과-배드말림-방지)대로 late Bad 앞 노트는 뒤의 첫 Good 후보가 열릴 때 MISS로 확정된다.
  같은 시각의 반복 갱신은 MISS를 되풀이하지 않는다.

좌측 상단 DEBUG 텍스트(Debug 빌드, 실행 인자와 무관):

- 현재 타이머의 정수 us와 소수 3자리 ms.
- 현재 포커스 노트의 ID, 상태, timing/expire(us), 진행도, 개별 정확도와 마지막 확정 노트의 상세.
- 부분 항목: 큰 노트/보라 노트는 Hit1, Hit2, Final. Buzz는 시작 입력·유지 틱 비율·Final. 연타는 실제/목표 횟수·Final.

## 롱노트 확인용 채보와 디버그 실행

```powershell
& "Y's Orchestral Unison - Melodic Ultimatum.exe" --rhythm-debug
```

- 테스트 채보를 바로 연다. Debug 빌드는 −2초에서 디버그 정지하고 위 조작을 쓴다. Release 빌드는 자동으로 진행한다.
- 채보: 외부 자산 루트의 `Songs/Takahashi yoko - Angel Dream Handshaking/Chart/Unknown - Long Notes Debug/angeldream [long notes test].ymp`.
  Roll, BigRoll, TickRoll, BigTickRoll, Balloon, DengDeng, Don Buzz, Kat Buzz의 시작점을 2박 간격으로 놓았다.
- Git이 추적하지 않는 파일이다. 없으면 같은 배열의 내장 패턴을 쓴다.

| 키 | 동작 |
| --- | --- |
| 재시작 키(기본 `` ` ``, 옵션에서 변경) | 0.5초 동안 누르고 있으면 −2초로 초기화 |
| `D` `C` `M` `K` (보조 `F` `V` `N` `J`) | 왼쪽 캇·왼쪽 동·오른쪽 동·오른쪽 캇(기본값, `TaikoInputBinding.h`. 옵션에서 변경) |

YMM, YMP, 롱노트 옵션은 [차트 문법](../../Formats/README.md)이다.

## 로직 회귀 테스트

`YOUMU.Rhythm.Tests.exe`가 판정 scaling, 보간 점수, Lane focus, 큰 노트 사운드, tick 중복 방지, YMP 타이밍, YME를 검증한다.

- `--catalog-root <Songs 경로>`: 시험 곡 AngelDream YMM/YMP와 그 폴더의 로컬 곡·패턴 연관, 음악 파일 존재,
  모든 패턴의 단일-Lane 세션 생성까지 검증한다.

`TestJudgementRegression`(`JudgementRegressionTests.cpp`, 같은 옵션에서 실행):

- 내장 패턴 5개와 합성 채보 2개(밀집 혼합, 재생 중에만 깨지는 자동화 곡선)를 쓴다.
- 플레이 옵션 7가지 × 입력 열 6가지로 플레이한다. 입력 열: 정타(모드의 [오토플레이](AutoPlay.md) 입력), 이른·늦은·틀린 색·놓침·연타 수 변화, 무작위 연타,
  일시정지, Rewind, Retire.
- 매 단계의 노트 이벤트, 히트사운드 큐, 정확도, 통계, HP, 자동화 값과 오류, 끝의 결과 요약과 SaveDetail을 기록한다.
- 기록의 hash가 채보마다 고정한 값과 같아야 한다(Debug·Release 동일). 달라지면 상수를 고치지 말고 원인을 찾는다.
- `--trace-dir <폴더>`: 채보마다 전체 기록을 파일로 남긴다. 두 빌드의 파일을 비교해 달라진 곳을 찾는다.

## 전체 노트와 짧은 Buzz 틱 재현

채보: `Client/Assets/Songs/Takahashi yoko - Angel Dream Handshaking/Chart/Unknown - All Notes Verification/angeldream [all notes test].ymp`
(180 BPM, JudgeLevel 50). Git이 추적하지 않고 빌드가 복사하지 않는다. 곡 선택에서 `All Notes Verification` 패턴으로 플레이한다.

- 빈 두 마디 뒤 Don, Kat, BigDon, BigKat, Purple, Roll, BigRoll, TickRoll, BigTickRoll, Balloon, DengDeng,
  Don Buzz, Kat Buzz 순서다.
- 연타/풍선/뎅뎅은 목표 4회, TickRoll은 분할 16, 모든 롱노트 길이는 반 마디다.
- 뒤의 여섯 마디는 Don/Kat Buzz를 각각 TickDivision 64, 256, 1024로 놓았다.

밀집 Buzz 헤드를 +50 ms(GOOD 이내)에 누르고 끝까지 유지할 때의 기대값:

| TickDivision | 전체 몸통 틱 | 실패(이미 지난 틱) | 성공 |
| ---: | ---: | ---: | ---: |
| 64 | 32 | 2 | 30 |
| 256 | 128 | 9 | 119 |
| 1024 | 512 | 38 | 474 |

- 전체 몸통 틱은 정렬된 테일을 포함한다(헤드 제외).
- 실패한 틱에는 히트사운드가 없고 이후 입력으로 소급 성공하지 않는다.

검증:

- `BuzzReplayTests.cpp`: GOOD 경계와 틱 시각 ±1 µs, Don/Kat, 프레임 분할을 63개 조건으로 검사한다.
  `--catalog-root`를 주면 위 YMP의 19개 논리 노트를 플레이 세션에 입력해 완료·정확도·틱 순서와 시각을 검사한다.
- [실제 엔진 replay](../../../Tests/Presentation/README.md): 같은 입력을 QPC 시간에 맞춰 `GameplayPresenter`/`GameplayAudioRouter`로
  D3D12와 소리 출력에서 실행한다. 자동 입력 검사이며 실제 키보드 Raw Input, 픽셀 배치, 청음 확인을 대체하지 않는다.
