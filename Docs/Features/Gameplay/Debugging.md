# 플레이 디버그와 테스트

설계 기준: [DEBUG-01](../../Design/Decisions.md#debug-01-디버그-조작).
포커스/판정은 [GAME-01~04](../../Design/Decisions.md#game-01-rpg-포커스)의 공통 규칙을 유지합니다.

## Debug 빌드의 정지·시간 탐색

일반 곡을 플레이하는 중에도 `Space`로 디버그 정지에 진입합니다. 타이머·노트 이동과
음악을 멈추지만 노트 키 입력·판정·히트사운드는 계속 처리합니다. 같은 프레임의 입력도
Raw Input 순서에 따라 Space 이전에는 원래 시각, 이후에는 정지 시각으로 판정합니다.

- `1` / `2`: 누르는 동안 뒤/앞으로 이동. 실제 1초에 채보 시간 1초이며 Accelerate와 무관
- `3` / `4`: 누를 때마다 정확히 -1ms / +1ms. 누르고 있어도 반복하지 않음
- `Space`: 정지 시각부터 음악과 타이머 재개. 음악 탐색 준비가 끝난 뒤 함께 시작
- `Escape`: 타겟이 남아 있으면 일시정지 메뉴, 모든 레인이 끝났으면 리절트로 이동. 메뉴 안에서는 디버그 탐색과 노트 판정을 하지 않음

시간 탐색은 디버그 정지 중에만 작동합니다. 뒤로 이동하면 이동 시각 이상의 판정을 취소하고
그 이전 입력·판정 이력을 복원합니다. 복원 중 과거 MISS를 화면 피드백으로 재전달하지 않으며
앞선 결과와 ESC 메뉴 사용 기록은 유지합니다. Release 빌드에서는 Space와
1~4번 키에 위 디버그 기능을 할당하지 않습니다.

## 롱노트 확인용 채보와 디버그 실행

외부 자산 루트의 AngelDream 곡 폴더(`Songs/Takahashi yoko - Angel Dream Handshaking`)에 둔
`Chart/Unknown - Long Notes Debug/angeldream [long notes test].ymp`는
엔젤드림 핸드셰이크 음원을 참조합니다. Roll, BigRoll, TickRoll, BigTickRoll,
Balloon, DengDeng, Don Buzz, Kat Buzz의 시작점을 2박 간격으로 배치했습니다.
사용자 추가 곡·YMM·YMP·YME는 Git 제외 대상이므로 이 테스트 파일은 작업 PC에만 남습니다.
예외로 `Client/Assets/Songs/Takahashi yoko - Angel Dream Handshaking`의 기본 AngelDream YMM·YMP/YME 5쌍은 Git에서 추적합니다(음원은 배포하지 않음). 파일이
없는 clean clone에서는 디버그 실행이 같은 배열의 내장 패턴을 사용합니다.

```powershell
& "Y's Orchestral Unison - Melodic Ultimatum.exe" --rhythm-debug
```

이 모드는 테스트 채보를 바로 엽니다. Debug 빌드에서는 -2초에서 디버그 정지하며,
위 조작을 사용합니다. Release 빌드에서는 자동으로 시간이 진행합니다.

- 재시작 키(기본 `` ` `` 백틱, 옵션에서 변경): 0.5초 동안 누르고 있으면 -2초로 초기화
- `D`, `K`: Kat, `C`, `M`: Don (보조 키 `F`, `J`: Kat, `V`, `N`: Don)
- `Escape`: 타겟이 남아 있으면 [일시정지 메뉴](Pause.md), 모든 레인이 끝났으면 리절트로 이동

화면 좌측 상단 DEBUG 텍스트는 노트 객체가 반환하는 ID·상태·시작·
종료·진행도와 정확도 상세를 표시합니다.

Debug 빌드에서는 실행 인자와 무관하게 좌측 상단에 현재 타이머의 정수 us와 소수점
3자리 ms를 표시합니다. 음수 pre-roll과 정지·1ms 탐색도 같은 세션 시각을 사용합니다.
시간만 탐색해도 [공통 포커스 규칙](Rules.md#lane과-배드말림-방지)에 따라 late Bad 앞 노트는
뒤의 첫 Good 후보가 열릴 때 MISS로 확정합니다. 같은 시각의 반복 갱신은 MISS를 재발생시키지 않습니다.
현재 포커스 노트의 ID,
상태, timing/expire(us), 개별 정확도와 마지막 확정 노트의 상세를 표시합니다.
큰 노트/보라 노트는 Hit1, Hit2, Final, Buzz는 시작 입력·유지 틱 비율·Final,
연타는 실제/목표 횟수·Final로 표시하여 최종값에 가려진 부분 항목도 확인할 수 있습니다.

상세 YMM, YMP와 롱노트 옵션은 [차트 문법](../../Formats/README.md)을 참고합니다.

순수 로직 회귀 테스트는 `YOUMU.Rhythm.Tests.exe`이며 판정 scaling,
보간 점수, Lane focus, 큰 노트 사운드, tick 중복 방지, YMP 타이밍과 YME를
검증합니다. `--catalog-root <Songs 경로>`를 붙이면 내장 AngelDream YMM/YMP와
그 폴더에 함께 있는 로컬 곡·패턴의 연관,
음악 파일 존재 여부와 모든 패턴의 단일-Lane 세션 생성까지 검증합니다.

같은 옵션에서 `TestJudgementRegression`은 판정 회귀를 검사합니다(`JudgementRegressionTests.cpp`).
- 내장 패턴 5개와 합성 채보 2개(밀집 혼합, 재생 중에만 깨지는 자동화 곡선)를 씁니다.
- 플레이 옵션 7가지 × 입력 열 6가지로 플레이합니다. 입력 열은 정타, 이른·늦은·틀린 색·놓침·연타 수 변화, 무작위 연타, 일시정지, Rewind, Retire입니다.
- 매 단계의 노트 이벤트, 히트사운드 큐, 정확도, 통계, HP, 자동화 값과 오류를 기록합니다. 끝의 결과 요약과 SaveDetail도 기록합니다.
- 이 기록의 hash가 채보마다 고정한 값과 같아야 합니다. 값은 Debug·Release가 같습니다.
- 판정·정확도·점수·HP·결과 코드를 정리할 때 동작이 그대로인지 확인하는 검사입니다. hash가 달라지면 상수를 고치지 말고 원인을 찾습니다.
- `--trace-dir <폴더>`를 붙이면 채보마다 전체 기록을 파일로 남깁니다. 두 빌드의 파일을 비교해 어디가 달라졌는지 봅니다.

## 전체 노트와 짧은 Buzz 틱 재현

`Client/Assets/Songs/Takahashi yoko - Angel Dream Handshaking/Chart/Unknown - All Notes Verification/angeldream [all notes test].ymp`는
기존 AngelDream Handshaking 음원을 참조하는 180 BPM, JudgeLevel 50 테스트 채보입니다.
Git이 추적하는 파일이며 빌드가 따로 복사하지 않습니다.
곡 선택에서 AngelDream의 `All Notes Verification` 패턴을 선택해 플레이합니다.

앞의 빈 두 마디 이후 Don, Kat, BigDon, BigKat, Purple, Roll, BigRoll,
TickRoll, BigTickRoll, Balloon, DengDeng, Don Buzz, Kat Buzz 순서로 등장합니다.
연타/풍선/뎅뎅은 목표 4회, TickRoll은 분할 16이며 모든 롱노트 길이는 반 마디입니다.
뒤의 여섯 마디는 Don/Kat Buzz를 각각 TickDivision 64, 256, 1024로 배치했습니다.

밀집 Buzz 헤드를 +50ms(GOOD 이내)에 누르고 끝까지 유지하면 이미 지난 틱은
실패로 확정되고 이후 틱만 성공합니다. 분할 64/256/1024의 결과는 각각
실패 2/9/38개와 성공 30/119/474개입니다. 헤드는 따로 판정하고 정렬된 테일을 포함하므로
전체 몸통 틱은 32/128/512개이며 헤드와 유지 비율을 50%씩 합산합니다.
실패한 틱에는 히트사운드가 나오지 않으며 이후 입력으로 소급 성공하지 않습니다.

`BuzzReplayTests.cpp`는 GOOD 경계와 틱 시각 ±1µs, Don/Kat, 프레임 분할을
63개 조건으로 검사합니다. `--catalog-root`는 실제 위 YMP의 19개 논리 노트를
플레이 세션에 입력하여 완료/정확도/틱 순서와 시각을 검사합니다.
[별도 실제 엔진 replay](../../../Tests/Presentation/README.md)는 같은 입력을 QPC 시간에
맞춰 기존 GameplayPresenter/GameplayAudioRouter로 D3D12/FMOD에서 실행합니다.
자동 입력 검사이며 실제 키보드 Raw Input, 픽셀 배치와 청음 수동 확인을 대체하지 않습니다.
