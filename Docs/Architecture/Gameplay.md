# 플레이 구조

플레이 화면(`RhythmTestScene`)을 이루는 클래스와 플레이 상태 전이다. 한 프레임의 순서는
[실행 흐름](ExecutionFlow.md#플레이-한-프레임), 동작 계약은 [Rules](../Features/Gameplay/Rules.md)·
[Pause](../Features/Gameplay/Pause.md)·[Presentation](../Features/Gameplay/Presentation.md)다.
근거 코드는 [변경 영향 지도](../Contributing/ChangeImpactMap.md#구조-그림)에 있고, 바뀌면 그림도 고친다.

## 클래스

```mermaid
classDiagram
    direction TB
    RhythmTestScene *-- GameplaySessionController : 논리 · 오디오
    RhythmTestScene *-- GameplayPresenter : 화면
    RhythmTestScene *-- PlayBackground : 로딩·플레이 BG
    RhythmTestScene *-- GameplayPauseMenu
    RhythmTestScene *-- ReplayStage : 리플레이일 때만
    RhythmTestScene *-- GameplayScreenFade
    RhythmTestScene *-- PlayHp : 게이지 소유
    PlayHp ..> IHpGaugeSet : 보일 것과 결과를 물음
    GameplaySessionController *-- PlaySession
    GameplaySessionController *-- AutomationPlayback
    AutomationPlayback o-- PlaySession : 효과를 빌림
    GameplaySessionController *-- RhythmTimer
    GameplaySessionController *-- IPlayInputSource
    IPlayInputSource <|.. KeyboardInputSource
    IPlayInputSource <|.. ReplayInputSource
    IPlayInputSource ..> PlaySession : 입력과 시계를 넣음
    GameplaySessionController *-- GameplayAudioSession
    GameplaySessionController *-- GameplaySessionFactory
    GameplayAudioSession *-- GameplayAudioRouter
    GameplaySessionFactory ..> IPlayGameMode : 모드 ID로 생성
    IPlayGameMode <|.. TaikoMode
    IPlayGameMode ..> TimedChart : 채보 파일을 읽음
    IPlayGameMode ..> PlaySession : TimedChart에서 만듦
    PlaySession *-- ChartTiming
    PlaySession *-- ScrollGear
    PlaySession *-- AccuracyRange
    PlaySession *-- AttemptLog : 끝나면 결과로 옮김
    PlaySession *-- IPlayResultCollector
    PlaySession o-- PlayHp : 비소유 참조
    IPlayResultCollector <|.. TaikoResultCollector
    TaikoResultCollector ..> TaikoPlayResult : Ending에서 한 번
    ScrollGear *-- Lane
    Lane *-- INote
    INote <|.. RuleBasedNote
    RuleBasedNote *-- INoteRule
    RuleBasedNote o-- AccuracyRange : 비소유 참조
    GameplayPresenter ..> PlaySession : 읽기만
    GameplayPresenter ..> AutomationPlayback : 그리는 동안 빌림
```

- Scene은 조립, 준비 순서, Result 전환만 맡는다.
- Controller는 모든 모드가 함께 쓰는 실행 상태(`PlayState`)와 시계·입력·오디오 연결을 맡는다. 노트 규칙은 모른다.
- `IPlayInputSource`(`Client/GameFlow/PlayInputSource.h`)가 플레이의 입력을 정한다. 흐르는 플레이를 판정하는 호출
  (`ProcessInput`, `UpdateHolding`)은 모두 여기서 나온다. Controller는 시계가 흐르는 동안 세션을 직접 갱신하지 않는다. 자기
  시계 단계를 가진 입력에 갱신이 하나 더 들어가면 기록된 입력보다 먼저 노트가 판정되기 때문이다. 구현은 플레이어의 키
  (`KeyboardInputSource`)와 [리플레이](../Features/Gameplay/Replay.md#재생)의 단계(`ReplayInputSource`)다. 리플레이는 끝나는 시각
  (`End`)을 알고 다른 시각으로 옮길 수 있다(`MoveTo`).
- Controller는 ESC·SKIP·재시작·개별 오프셋·Debug 정지 키를 맡고, 한 프레임의 입력을 SKIP·Debug 정지 자리에서 나눠 넘긴다.
- 화면에 켤 키(`PlayKeyState`)도 `IPlayInputSource`가 준다. 값은 키이고, 열과 칸은 같은 세션의 `InputLayout`에서 구한다.
- `PlaySession`은 모드가 채보로 만든 순수 상태다. 입력(키·QPC 시각)을 받아 `NoteProcessResult`(`NoteEvent`·
  `AudioCueRequest`·정확도)를 돌려준다. 화면·장치를 부르지 않는다.
- `AutomationPlayback`(`YOUMU.Modes/Mode/Submodules`)은 세션의 효과를 그 시도에서 평가한 상태(같은 시각의 값, 트랙마다 마지막
  정상 값, 첫 오류)다. Controller가 세션과 함께 만들어 소유하고, 화면은 그리는 동안(`UpdatePresentation`)만 빌린다. 세션이
  처음부터 다시 시작하면(재시작, Rewind, Debug 뒤로 이동, 리플레이의 뒤로 이동, 새 효과) `PlaySession::AutomationRevision`이
  바뀌고 다음 호출이 상태를 비운다. 일시정지와 재개는 상태를 남긴다.
- Presenter는 세션을 읽고 Controller가 넘긴 `GameplayFeedback`으로 연출을 시작한다. 노트·판정·Highlight·입력·키빔·진행·
  HP·통계 View를 소유한다(`Client/GameScene/RhythmTestScene/Submodules/Gameplay*View`, 에디터 Preview도 쓰는 기어·노트·Highlight·
  입력·통계 View는 `Client/Presentation/Gameplay`, 키빔은 `Client/Presentation/LaneKeyBeam`).
- 결과는 Ending에 들어갈 때 한 번 만들어져 `ResultScene`으로 옮겨진다. 플레이 객체는 결과 화면까지 살아남지 않는다.
  예외는 끝까지 마친 플레이의 음악 하나다: `EnterEnding(Completed)`가 voice를 멈추기 전에 `ContinuingMusic`으로 꺼내
  `PlayResultSlot`으로 옮긴다(Retire는 꺼내지 않음, [ARC-01.3](../Design/Decisions.md#arc-01-구조와-소유권)).

### 채보에서 세션까지

두 단계다. 가운데의 `TimedChart`(`YOUMU.Chart/Model/Submodules/TimedChart.h`)에는 박자 위치가 없고
플레이할 노트의 시각만 있다.

| 단계 | 하는 일 |
| --- | --- |
| YMP 읽기(`ReadTaikoChart`) | YMP·YME의 박자 위치를 시각으로 바꾼다: 롱노트 규칙, 틱·타격 수, Syncopation 구간, 효과, 메트로놈. 뺀 노트를 진단으로 알린다 |
| `.osu` 읽기(`IOsuChartReader`) | 원본의 시각 그대로 만든다. 규칙은 변환기 Core가 소유하고 Client의 `OsuChartReader`가 부른다 |
| 만들기(`TaikoSessionBuilder`) | `TimedChart`만 받는다: 판정 범위, Mirror·Random, 규칙·소리·모양, 마디선, 입력, 결과 |

- 채보 파일은 모두 `LoadChartSession`(`YOUMU.Modes/Mode/ChartLoading`)으로 연다: 플레이, 오토플레이, 리플레이와 그 확인, 영상.
  확장자로 형식을 고르고, 세션에 그 파일의 채보 버전을 적는다.
- 박자 위치가 필요한 계산은 읽기에만 둔다. 다른 형식의 채보는 읽기만 새로 만들고 만들기를 함께 쓴다.
- 플레이 중에 박자가 필요한 곳(되감기의 마디, Highlight 박동, 스크롤 기준 BPM)은 `PlaySession::Timing()`(`ChartTiming`)을 읽는다.

### 노트 규칙

노트는 `RuleBasedNote` 하나에 규칙(`INoteRule`, `YOUMU.Rhythm/Note/Submodules`)을 끼워 만든다. 새 노트는 대부분 규칙만 더한다.
규칙과 노트의 대응은 [Rules](../Features/Gameplay/Rules.md#교체-가능한-노트-규칙)의 표다.

노트 종류마다 `ITaikoNoteKind` 구현(`YOUMU.Modes/Taiko/Submodules/TaikoNoteKinds.cpp`)이 규칙·사운드·Mirror/Random·
미리듣기·결과 그룹을 정한다.

## 상태 전이

```mermaid
stateDiagram-v2
    [*] --> Loading: 세션 · 그림 · 오디오 준비
    Loading --> Gameplay: 음악과 타이머를 같은 미래 시각에 시작
    Loading --> Pause: ESC(세션 준비 후) · 오디오 준비 실패
    Gameplay --> Pause: ESC(남은 노트 있음)
    Gameplay --> Ending: 모든 노트 처리 후 3초 · 남은 노트 없이 ESC (실패가 아닐 때)
    Gameplay --> Failing: 실패(게이지 0% · 끝에서 클리어하지 못함)
    Failing --> Ending: 1.8초 뒤 · ESC · Enter
    Failing --> Loading: 재시작 키 0.5초 유지
    Failing --> Pause: 리플레이의 막대 이동
    Gameplay --> Loading: 재시작 키 0.5초 유지
    Pause --> Gameplay: Resume · Rewind(음악 준비 후)
    Pause --> RetryFade: Retry
    RetryFade --> Loading: 0.3초 검은 페이드 뒤 새 시도
    Pause --> Ending: Retire
    Ending --> [*]: 결과를 넘기고 ResultScene으로
```

- `PlayState` 값은 Loading·Gameplay·Pause·Ending 넷이다. `RetryFade`는 상태 값이 아니라 페이드가 끝날 때까지의 대기다
  (입력을 받지 않음).
- Loading 동안은 시각·판정이 흐르지 않고 로딩 화면을 보인다.
- Resume·Rewind를 고르면 메뉴는 바로 닫히지만 음악 탐색과 시작 예약이 끝날 때까지 상태는 Pause다.
- 재시작과 Retry는 불러온 채보·Clip을 다시 쓰고 노트·점수·기록만 새로 시작한다. 준비에 실패한 뒤의 Retry는 파일을 다시 읽는다.
- 상태별 작업과 복원 규칙은 [Pause의 실행 상태](../Features/Gameplay/Pause.md#모든-모드의-실행-상태)가 기준이다.
