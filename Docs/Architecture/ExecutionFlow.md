# Client 실행 흐름과 객체 수명

엔진은 Win32·D3D12·입력·소리·프레임 루프를 소유하고, Client는 게임 설정과 Scene을 소유한다.
Scene 클래스와 수명 정책은 [전체 구조](Overview.md#화면scene), 플레이 안쪽은 [플레이 구조](Gameplay.md),
근거 코드는 [변경 영향 지도](../Contributing/ChangeImpactMap.md#구조-그림)다.

```mermaid
flowchart TD
    A["wWinMain"] --> B["내장 자산 준비"]
    B --> C["YOUMUGame 생성 · Option.ini"]
    C --> D["Run: 창 · D3D12 · Raw Input · 오디오"]
    D --> E["RegisterScenes"]
    E --> L["타이틀 YOUMULogoScene"]
    L -->|Game Start| S["곡 선택 MusicSelectScene"]
    S -->|Back| L
    L -->|Editor| ES["에디터 곡 선택 MusicSelectScene"]
    ES -->|Back| L
    ES -->|난이도 확정 · 새 난이도| ED["차트 에디터 EditorScene"]
    ED -->|Esc| ES
    S -->|"GO: worker가 세션 검증"| P["플레이 RhythmTestScene"]
    P -->|"모든 노트 처리 후 3초 · Retire · 남은 노트 없이 ESC"| R["결과 ResultScene"]
    P -->|"로딩 화면의 ESC"| S
    R -->|"Retry: 새 세션"| P
    R -->|"Back · Esc · Enter"| S
    L -->|Exit| X["종료: Scene → 오디오 → 렌더러"]
```

## 시작

1. `wWinMain`(`Client/App/Main.cpp`)이 이번 실행의 로그 파일(`Data/Logs`)을 열고([크래시 진단](../Features/CrashDiagnostics.md))
   EXE의 자산 팩을 `%LOCALAPPDATA%/YOUMU/BuiltInAssets/<pack hash>`에 푼다. 유효한 캐시가 있으면 다시 쓰지 않는다.
2. `YOUMUGame`이 EXE 옆 `Option.ini`를 읽는다. 없으면 기본 설정으로 시작하고(파일은 종료 때 쓴다), 스킨은 `Skins/skin.ini`에서 고른 것을 쓴다. 고른 폴더가 없으면 `Default Skin`이다
   ([TextManagement](../Features/TextManagement.md)).
3. `Run`이 창·렌더러·Raw Input·오디오를 초기화한다. 창 제목은 `GameWindowTitle`(게임 이름과 버전)이다.
4. `RegisterScenes`가 Scene 6개를 등록하고 `SceneManager`가 최초 Scene을 `Initialize`한다.
5. 첫 update 전에 저장된 오디오 드라이버를 현재 장치 목록에서 찾아 적용한다. 출력 방식이 fallback됐으면 다른 API의 장치
   번호를 쓰지 않는다.

| 소유자 | 소유하는 것 |
| --- | --- |
| `wWinMain` | `BuiltInAssets`. 게임 클라이언트보다 먼저 만들고 빌려준다 |
| 엔진 `SceneGameClient` | `SceneManager`, 공통 `AudioPlaybackManager`, `ScreenVisual2DManager` |
| `YOUMUGame`(값 멤버) | `TextCatalog`, `UiFonts`, `UiTheme`(UiFonts의 비소유 참조), `OptionSettings`, Logo·Lobby 공용 `SongLibrary`, EditorSongSelect용 `SongLibrary`, `GameplayLaunchStore`, `PlayResultSlot`, 기록 저장, 작업 스레드, 성능 띠 |
| Scene | 자기 Canvas handle·노드·voice, Controller·View |
| worker | 복사한 경로·데이터만. Scene·엔진을 참조하지 않는다 |

- 엔진이 `YOUMUGame` 소멸 전에 `Shutdown`으로 Scene을 먼저 지우므로 빌린 참조가 소유자보다 오래 남지 않는다.
- Scene이 보관하는 `EngineServices` 사본은 `Run` 소유 서비스의 비소유 참조다.
- 창 크기는 `EngineServices::window`에서 필요할 때 읽는다. 조회와 `OnResize` 알림의 계약은 엔진의
  [창 크기 제어](../../Dependencies/PhantomCore/Docs/WindowControl.md)다. View는 `Presentation/LiveWindow.h`로 Initialize 때 빌려
  Shutdown까지 쓰고, 시작이나 Initialize 때 크기 사본을 두지 않는다. 하위 부품(일시정지 메뉴, 로딩 설정, 필터 패널, 에디터 셸·메뉴
  막대)은 소유자의 `OnResize`·`Show`가 준 크기를 가질 수 있다.
- 현재 언어와 글꼴 profile은 Scene 전환과 무관하게 유지된다.
- 스킨은 외부 자산 루트의 `Skins/<스킨 폴더>`에서 같은 상대 경로 파일을 먼저 쓰고 없으면 내장 파일을 쓴다. 곡은 그
  루트의 `Songs`에서 읽는다. 개발 실행은 `Client/Assets`, 배포는 EXE 옆 `Asset`이다([자산](../Features/Assets.md)).

## Scene 흐름

전환은 위 그림과 같다. 아래는 그림에 없는 수명·소유 규칙이다.

곡 목록과 타이틀:

- `SongCatalogLoader`가 worker에서 준비하고 검증한 곡·패턴부터 점진 게시한다
  ([LOAD-01.7](../Design/Decisions.md#load-01-로딩과-캐시)). 읽힌 패턴은 탐색 중에도 플레이·에디터에 들어갈 수 있다([LOAD-01.8](../Design/Decisions.md#load-01-로딩과-캐시)).
- 탐색은 그 `SongLibrary`를 처음 Initialize한 Scene(보통 Logo)에서 시작하고 KeepAlive 재진입 때 이어받는다.
- 옵션의 Songs 폴더 목록이 바뀌면 활성 타이틀·곡 선택 Scene이 다시 탐색한다. 이전 작업은 취소하고 최신 목록의 결과만
  게시한다. 뺀 폴더의 곡을 듣고 있었으면 그 소리를 멈춘다.
- Logo ↔ Lobby 이동은 타이틀 플레이어의 곡과 소리를 유지한다. 그 밖의 출구는 `EndScene`에서 소리를 멈추고 곡 선택은
  남긴다([곡 선택](../Features/SongSelect.md#미리듣기와-타이틀-플레이어)).
- 옵션 패널의 언어 변경은 `TextCatalog` revision으로 활성 화면과 이후 Scene에 반영된다. 스킨은 이후 자산 로드부터,
  오디오 출력 방식·드라이버는 즉시 적용된다.

에디터([차트 에디터](../Features/ChartEditor.md)):

- EditorSongSelect는 Lobby와 같은 코드를 쓰되 기록 패널이 없고 자기 `SongLibrary`를 갖는다.
- 새 난이도는 진입 요청의 `editorNewDifficulty`로 같은 Editor 전환을 쓴다. 에디터의 Create가 새 YMP/YME를 쓴다.
- osu! 가져오기(`OsuImport`)는 백그라운드에서 `.osu`마다 변환기를 실행·검사하고 고른 난이도만 Songs에 배치한다.
  KeepAlive Scene이 future를 소유한다.
- `EditorWorkspace`가 문서(`IEditorDocument`)·모드(`IEditorMode`)·분석·재생의 수명을 소유한다. 모드는 `IEditorContext`,
  분석은 읽기 전용 `IEditorAudioSource`만 본다.
- 나갈 때 worker를 기다리지 않고 취소를 요청한다(worker는 프로세스 수명). 에디터 Voice를 먼저 멈추고, 취소된 비동기
  Clip은 I/O가 끝난 뒤 해제되도록 AudioSystem에 넘긴다.

플레이와 결과:

- Lobby의 GO/Enter는 선택 경로를 `PlaySessionLoader` worker에 넘긴다. 완료한 세션을 `GameplayLaunchStore::SetValidated`로
  기록하고 RhythmTest 전환을 요청한다. 이전 선택의 늦은 결과는 게시하지 않는다. Auto가 켜져 있으면 세션 대신
  [오토플레이](../Features/Gameplay/AutoPlay.md#시작과-끝)의 `ReplayLaunch`를 같은 길로 넘긴다.
- RhythmTest의 Controller가 검증된 세션을 한 번 인계받는다. 검증된 세션이 없는 Result Retry·직접 진입은 Controller가
  worker에서 만든다.
- 플레이·에디터 Scene은 생성될 때 store의 Snapshot(경로, 플레이 옵션, 선택 당시 Songs 루트, BG 경로·오프셋)을 복사한다.
  이후의 선택·옵션 변경은 보지 않는다.
- gameplay route는 factory만 등록해 두고 `ChangeScene` 때 객체를 만든다. 나갈 때는 update가 끝난 뒤
  `EndScene → Shutdown → delete` 순서로 파기되어 다음 곡·모드에 상태가 남지 않는다.
- 세션을 받은 뒤 그림과 오디오를 비동기로 준비한다. Gameplay가 시작되기 전에는 플레이 화면을 보이지 않는다
  ([상태 전이](Gameplay.md#상태-전이)).
- 결과 `unique_ptr`는 `PlayResultSlot`으로 옮겨지고 Result factory가 소비한다. 끝까지 마친 플레이의 음악(`ContinuingMusic`)도
  같은 슬롯으로 옮겨지고, Result가 매 프레임 갱신하며, 게임 곡 선택이 들어올 때 가져간다(Retry는 플레이가 들어올 때 멈춘다).
- Result가 맡긴 기록 저장의 상태(`RecordSave`)도 같은 슬롯에 두고, 게임 곡 선택이 들어올 때 가져가 그 기록의 쪽을 연다. 다음 플레이의
  저장이 앞의 것을 대신한다.
- Result는 카탈로그·채보를 다시 읽지 않고
  BG 경로·오프셋도 snapshot에서 값으로 받는다. `IResultView`가 모드별 표시를 맡는다.
- Retry는 snapshot을 복원해 새 세션을 만든다. Replay는 작업 스레드에서 리플레이를 열고 결과와 함께
  `GameplayLaunchStore::SetReplay`로 넘긴다. 플레이 Scene이 그 결과를 `PlayResultSlot`으로 돌려준다([리플레이](../Features/Gameplay/Replay.md#재생)).
- 플레이 옵션은 launch·session·result에 값으로 고정한다([PlayOptions](../Features/Gameplay/PlayOptions.md)).

## 프레임과 종료

- 엔진은 매 update에 timestamp가 보존된 Raw Input 이벤트를 Client에 넘긴다.
- Scene은 논리와 자기 Visual2D tree만 갱신한다. Canvas의 Update·resize·제출은 `ScreenVisual2DManager`, D3D12 기록과
  present는 엔진이 한다.
- Scene 전환은 공통 오디오 재생을 멈추지 않는다. `GameplayAudioRouter`는 자기 세션의 재생 ID만 관리한다.
- F7은 `YOUMUGame`이 받아 성능 띠(`Presentation/PerformanceBand`)를 켜고 끈다. 띠는 `YOUMUGame`의 Canvas(모든 Scene
  Canvas 위)에 있어 Scene 전환과 무관하다.
- 종료는 활성 Scene부터 `Shutdown`해 Canvas observer와 voice를 놓고, 남은 전역 재생을 멈춘 뒤 엔진 장치를 역순으로 닫는다.
  `YOUMUGame::OnClientShuttingDown`은 그 전에 이번 실행에서 바뀐 옵션을 `Option.ini`에 한 번 쓰고(UI-01.33), 엔진에서 빌린 창·렌더 속도 서비스를 놓고, 곡 선택 미리듣기는 `Shutdown`에서
  `AudioSystem`을 놓는다. 엔진의 `Run`이 그것들을 게임 클라이언트보다 먼저 없앤다([ARC-02.7](../Design/Decisions.md#arc-02-빌린-포인터-검사)).
- Windows가 세션을 끝내면 엔진이 main loop 도중에(메시지 처리 안에서) `YOUMUGame::OnSessionEnding`을 부른다. 옵션과 큐에 남은
  기록을 저장하고 돌아오며([옵션 저장](../Features/TextManagement.md#optionini)), Scene과 엔진 장치는 그대로 두고 loop가 이어진다.
- 엔진 루프에서 예외가 나면 GPU 대기를 시도한 뒤 Client를 먼저 `Shutdown`하고 오디오와 renderer를 정리한다.

## 플레이 한 프레임

엔진은 `Update`를 가능한 한 자주, `Render`는 주사율에 맞춰 부른다. 판정은 `Update` 안에서 입력 이벤트의 QPC 시각과
세션의 `RhythmTimer` 하나로만 한다([TIME-01.1](../Design/Decisions.md#time-01-시간과-입력), [TIME-01.2](../Design/Decisions.md#time-01-시간과-입력)).

`Update`의 순서(`GameplaySessionController`. 2와 3은 [`IPlayInputSource`](Gameplay.md#클래스)인 `KeyboardInputSource`가
한다. 리플레이는 `ReplayInputSource`가 2와 3 대신 그 시각까지의 기록된 단계를 넣고, 1은 없다):

1. 재시작 키와 ESC를 처리한다. ESC가 눌린 묶음에서는 ESC 시각에서 판정을 멈추고 그 뒤의 입력은 노트에 넣지 않는다.
2. 입력 이벤트를 시각 순서로 `PlaySession`에 넣는다. 입력 사이에 완전히 지나간 노트는 그 입력보다 먼저 처리한다
   ([Rules](../Features/Gameplay/Rules.md)). 히트사운드는 판정 직후 바로 울린다.
3. 현재 시각으로 세션을 갱신한다(지나간 노트의 MISS 등).
4. YME 자동화를 적용하고, 음악·메트로놈과 리플레이의 히트사운드처럼 미리 아는 소리를 DSP 시각으로 예약한다
   ([Audio](../Features/Gameplay/Audio.md#미리-아는-소리)).
5. Scene이 피드백을 Presenter에 넘기고 일시정지 메뉴·결과 전환을 확인한다.

`Render`는 Presenter가 현재 시각으로 HP와 화면을 갱신할 뿐 판정하지 않는다.
