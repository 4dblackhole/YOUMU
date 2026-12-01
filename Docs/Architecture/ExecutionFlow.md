# Client 실행 흐름과 객체 수명

엔진은 Win32, D3D12, 입력, FMOD와 프레임 루프를 소유하고 Client는
게임 설정과 Scene을 소유합니다.

곡 목록은 SongCatalogLoader가 복사 데이터의 worker 작업으로 준비하고 검증한 곡·패턴부터
점진 게시합니다(LOAD-01). 읽힌 패턴은 탐색 중에도 플레이/편집기에 진입할 수 있습니다.
같은 루트의 진행 중 탐색은 KeepAlive 재진입 때 이어받고, 새 난이도·가져오기는 완료 후 허용합니다.
플레이 진입에서는 Session을 worker에서 받은 뒤 PNG와 오디오를 함께 비동기 준비합니다.
Canvas를 구성한 후에도 실제 Gameplay 시작 전에는 플레이 화면을 표시하지 않습니다.
공통 GameplaySessionController의 Loading→Gameplay→Pause→Ending 상태로 실행합니다.
Clip/음악 탐색 준비가 끝나면 Controller가 같은 미래 QPC/DSP 시점에 타이머와 음악을 시작합니다.
Pause는 살아 있는 음악 Voice를 유지하고 복귀 시 위치를 재정렬합니다. transient 샘플은 정지하며
Ending은 모든 세션 음성을 정리하고 모드별 결과 소유권을 한 번 넘깁니다.
세부 전환과 Retry 자원 재사용은 [플레이 상태](../Features/Gameplay/Pause.md#모든-모드의-실행-상태)를 참고합니다.
대기 중 Scene이 보관하는 EngineServices 사본은 Run 소유 서비스의 비소유 참조이며,
OnResize에서 창 크기를 갱신하고 Shutdown에서 해제합니다. worker는 경로/데이터만 소유합니다.

```mermaid
flowchart TD
    A["wWinMain<br/>Client/App/Main.cpp"] --> B["내장 자산 묶음 준비<br/>%LOCALAPPDATA%/YOUMU/BuiltInAssets"]
    B --> C["YOUMUGame 생성<br/>Option.ini 읽기"]
    C --> D["Run<br/>창 · D3D12 · Raw Input · 오디오"]
    D --> E["RegisterScenes<br/>Scene 6개 등록"]
    E --> L["타이틀<br/>YOUMULogoScene"]
    L -->|Game Start| S["곡 선택<br/>MusicSelectScene"]
    S -->|Back| L
    L -->|Editor| ES["에디터 곡 선택<br/>MusicSelectScene"]
    ES -->|Back| L
    ES -->|난이도 확정 · 새 난이도| ED["차트 에디터<br/>EditorScene"]
    ED -->|Esc| ES
    S -->|"GO: worker가 세션 검증"| P["플레이<br/>RhythmTestScene"]
    P -->|"끝 · Retire · 남은 노트 없이 ESC"| R["결과<br/>ResultScene"]
    R -->|"Retry: 새 세션"| P
    R -->|Back| S
    L -->|Exit| X["종료<br/>Scene → 오디오 → 렌더러"]
```

근거: `Client/App/Main.cpp`, `Client/App/YOUMUGame.cpp`(`RegisterScenes`·`CreateResultScene`), 각 Scene의 `ChangeScene` 호출.
Scene 클래스와 수명 정책은 [전체 구조](Overview.md#화면scene), 플레이 안쪽은 [플레이 구조](Gameplay.md)에 있습니다.

## 시작

1. `wWinMain`이 Debug CRT 누수 검사를 켜고 이번 실행의 로그 파일(`Data/Logs`)을 엽니다. 그 뒤의 실패는 모두 이 파일에 남습니다
   ([크래시 진단 기록](../Features/CrashDiagnostics.md)). 이어서 EXE의 RCDATA 기본 자산 팩을
   `%LOCALAPPDATA%/YOUMU/BuiltInAssets/<pack hash>`에 준비합니다. 같은 팩의
   유효한 캐시가 있으면 다시 기록하지 않습니다.
2. 일반 실행과 YOUMU smoke는 `YOUMUGame`을 생성합니다. EXE 옆
   `Option.ini`에서 언어·스킨·오디오 미들웨어/출력 방식/드라이버·창 크기·모드별 키·글로벌 오프셋을 읽습니다.
   파일이 없으면 기본 설정을 저장합니다. 저장된 스킨
   폴더가 없으면 `Default Skin`을 사용합니다. 상세 형식은 [TextManagement](../Features/TextManagement.md)입니다.
3. `Run`이 `GetEngineConfig`를 읽어 창, 렌더러, Raw Input과 오디오를
   초기화합니다. 창 제목은 공통 `Texts/GameIdentity.h`의 `GameName`을 사용합니다.
4. `RegisterScenes`가 Logo, Lobby, EditorSongSelect, Editor, RhythmTest, Result route를 등록합니다.
   `YOUMUGame`은 Logo와 Lobby가 함께 쓸 `SongLibrary`(곡 목록·선택 상태·미리듣기)와 EditorSongSelect용
   `SongLibrary`, 다음 실행을 담는 `GameplayLaunchStore`를 값 멤버로 소유하고 Scene에는 참조로 빌려줍니다.
   엔진이 `YOUMUGame` 소멸 전에 `Shutdown`으로 Scene을 먼저 지우므로 빌린 참조가 소유자보다 오래 남지 않습니다.
   목록 탐색은 그 `SongLibrary`를 처음 Initialize한 Scene(보통 Logo, smoke는 Lobby/EditorSongSelect)에서 시작합니다.
5. `SceneManager`가 최초 Scene을 활성화하고 `Initialize`를 한 번 호출합니다.
   Client 초기화 hook은 첫 update/render 전에 현재 출력 장치 목록에서 저장된
   드라이버를 찾아 적용합니다. 출력 방식이 fallback됐으면 다른 API의 장치 번호를 사용하지 않습니다.

스킨은 선택한 외부 자산 루트의 `Skins/<선택한 스킨 폴더>`에서 같은 상대 경로 파일을
먼저 사용하고, 파일이 없을 때만 캐시의 내장 파일로 돌아갑니다. 곡 카탈로그는
선택한 루트의 `Songs`를 읽습니다. 개발 실행은 `Client/Assets`, 배포는 EXE 옆 `Asset`을
사용합니다. 기본 AngelDream 및 효과 테스트 파일은 외부 파일로 배포하며, 개발 폴더의
`Songs` 안에서 Git이 직접 추적합니다.
세부 계약은 [내장 자산](../Features/Assets.md)에 있습니다.

`SceneGameClient`는 SceneManager, 공통 AudioPlaybackManager와 화면
ScreenVisual2DManager를 함께 소유합니다. `YOUMUGame`은 여기에 Client 소유
`TextCatalog`와 `UiFonts`를 두고 Scene factory를 통해 View/Presenter에 전달합니다. 내장 자산(`BuiltInAssets`)은
`wWinMain`이 게임 클라이언트보다 먼저 만들어 소유하고 `YOUMUGame`에 빌려줍니다. 이 객체의
현재 언어와 글꼴 profile은 KeepAlive/DestroyOnExit Scene 전환과 관계없이 유지됩니다.

엔진 루프에서 예외가 발생하면 GPU 대기를 최선으로 시도한 뒤 Client를 먼저
Shutdown하고, 그 다음 Audio와 renderer 지역 객체를 정리합니다. 따라서 Scene이
보관한 Canvas·이미지·voice는 해당 서비스를 참조할 수 있는 동안 해제됩니다.
`YOUMUGame`은 gameplay factory에 `AudioPlayback()` 참조를 전달하고,
GameplayAudioRouter는 이를 통해 재생하며 세션에 속한 ID만 관리합니다.
Scene 전환 자체는 공통 재생을 중단하지 않습니다. Client 갱신 후 끝난 재생을
정리하고 종료 시에는 Scene의 세션 정리 후 남은 전역 재생을 모두 정지합니다.

## Scene 흐름

- Logo에서 Game Start를 누르면 Lobby로 이동합니다. 타이틀 플레이어의 곡이 선택된 채로 들어가며 소리가 끊기지 않고,
  Lobby의 Back으로 돌아올 때도 같습니다. 그 밖의 출구(Editor·Exit, 로딩·플레이·결과·에디터)는 `EndScene`에서
  소리를 멈추되 곡 선택은 남깁니다([곡 선택](../Features/SongSelect.md#미리듣기와-타이틀-플레이어)).
- Logo의 옵션 버튼 또는 Logo/Lobby의 `Ctrl+O`는 공통 왼쪽 옵션 패널을 열며,
  언어 변경은 `TextCatalog` revision을 통해 활성 화면과 이후 Scene에 반영됩니다.
  스킨 변경은 폴더 이름을 저장하고 이후 자산 로드에 적용합니다.
  공통 패널의 오디오 드롭다운 3개는 미들웨어(FMOD만 설치)·출력 방식·드라이버입니다.
  출력 방식/드라이버는 기존 오디오 객체를 유지하면서 즉시 적용하고 Option.ini에 저장합니다.
  같은 옵션 버튼이나 ESC로 닫습니다. Songs 폴더 변경은 OptionSettings가 저장하고,
  활성 타이틀·곡 선택 Scene은 루트 변경을 감지해 미리듣기를 정지하고 카탈로그를 다시 요청합니다.
  카탈로그는 이전 루트 작업에 취소를 요청하고 최신 루트의 부분/최종 결과만 게시합니다.
- Logo에서 Editor를 누르면 기록 패널이 없는 EditorSongSelect로 이동합니다.
  이 Scene은 Lobby와 같은 카탈로그·미리듣기·검색·정렬·곡/난이도 탐색 코드를 쓰되 자기 `SongLibrary`를 가지며,
  난이도를 확정하면 선택 경로를 기록하고 Editor Scene으로 이동합니다.
  카드의 +는 바로 New Difficulty이고, 왼쪽 열 위의 버튼이 Import osu! folder입니다. 전자는 곡 항목을 진입 snapshot의
  `editorNewDifficulty`에 넣어 같은 Editor 전환 경로를 쓰고, 에디터가 Metadata의 만들기 전 상태에서
  Create로 새 YMP/YME를 씁니다(EditorPatternCreation). 후자는 EditorOsuImport가 osu! 곡 폴더를 선택받아
  백그라운드에서 `.osu`마다 변환기를 실행·검사하고, 난이도 목록에서 고른 것만 Songs에 배치한 뒤 카탈로그를 갱신합니다. worker는 Scene/엔진을 참조하지
  않으며 KeepAlive Scene이 future를 소유합니다. 취소 시에는 선택 화면에 남습니다.
- EditorWorkspace는 진입 요청의 모드에 따라 `IEditorMode`를 조립하고,
  모드의 `OpenDocument`에서 `IEditorDocument`를 받습니다. 현재 Taiko 구현은
  YMP/YME를 `ChartEditor`로 읽고 유리수 누적합과 정수 us 캐시를 만듭니다.
  악보/실시간 뷰는 같은 모델을 편집하며 변경 시에만 캐시를 다시 계산합니다.
  모드는 도구 상태·좌표 해석·노트 그리기를, EditorAnalysisController는
  모드가 제공한 파일/marker의 PCM/FFT worker를, EditorView는 공통 Canvas와 탭(`IEditorTab`) 배열을 관리합니다.
  모드와 문서는 Workspace와 함께 파기되고 worker는 복사한 파일 경로만 참조합니다.
  Scene 종료 시 worker 완료를 기다리지 않고 취소를 요청합니다. worker 자체는 프로세스 수명입니다.
  Ctrl+S는 같은 폴더에 저장하며 Escape는 미저장 변경을 확인한 뒤 돌아갑니다.
- Lobby는 [곡 선택](../Features/SongSelect.md) 화면(UI-02 설계)을 Visual2D 트리로 구성합니다.
  `SongCatalog`가 외부 Songs의 곡 폴더마다 YMM과 그 폴더의 YMP(AngelDream은 5개)를
  묶어 표시합니다.
  포커스된 곡 카드만 난이도 목록을 펼치며 좌우키는 곡, 상하키는 난이도를
  이동합니다. 하단 BACK 버튼이나 Escape로 Logo에 돌아갑니다.
- Lobby의 GO/Enter는 선택 경로로 `PlaySessionLoader` worker에 검증/세션 구성을 요청합니다.
  완료한 세션을 `GameplayLaunchStore::SetValidated`로 기록한 뒤
  RhythmTest 전환을 요청합니다. RhythmTest의 Controller는 검증한 세션을 한 번 인계받고
  별도 검증 세션이 없는 실제 경로의 Result Retry/직접 진입도 Controller가 worker에서
  세션을 만듭니다. 파일을 쓰지 않는 테스트용 메모리 세션은 직접 구성합니다.
  한 개의 `RhythmTimer`로 입력, 판정, 스크롤, 음악과 히트사운드의 DSP
  예약 시각을 연결합니다.
  플레이/에디터 생성자는 store의 Snapshot을 복사하므로 활성 세션의 경로는
  다른 화면의 선택 변경으로 바뀌지 않습니다. 각 Scene의 Submodules 아래 Controller가
  논리/오디오를, View/Presenter가 Canvas/노드를 소유하고 Scene은 전환을 조립합니다.
  Snapshot에는 선택 당시 Songs 루트와 해결한 BG 경로/2D 오프셋도 포함됩니다.
  에디터 YMM 해석과 플레이 BG 로딩은 이 값을 사용하며 나중의 옵션 변경을 조회하지 않습니다.
- Logo와 Lobby는 `KeepAlive`, gameplay route는 `DestroyOnExit`입니다.
  gameplay 등록 시에는 factory만 보관하고 곡 선택 후 `ChangeScene`이 호출될
  때 해당 모드의 객체를 동적으로 생성합니다.
- gameplay에서 Escape는 타겟이 남아 있으면 [일시정지 메뉴](../Features/Gameplay/Pause.md)를 열고,
  모든 레인이 끝났으면 즉시 Result 전환을 요청합니다. Retire 또는 모든 노트 처리 후 3초에도
  Result로 이동합니다. update가 끝난 다음 `EndScene → Shutdown → delete` 순서로
  gameplay 객체가 파기되므로 다음 곡이나 모드의 상태가 남지 않습니다.
- `YOUMUGame`이 소유해 Scene에 빌려준 대기 슬롯(`PlayResultSlot`)으로 결과 unique_ptr를 이동하고 Result factory가 이를
  소비합니다. Result도 `DestroyOnExit`이며 `IResultView`가 모드별 표시를 맡습니다.
  결과 표시 context에는 플레이 선택 snapshot의 BG 경로·오프셋도 값으로 전달합니다.
  결과는 카탈로그/채보를 다시 읽거나 gameplay 객체를 유지하지 않고 같은 배경 이미지를 표시합니다.
  BACK·Escape·Enter는 Lobby로 돌아갑니다. Retry는 플레이 선택 snapshot을 복원하고
  RhythmTest factory에서 새 세션을 생성하며 Replay는 비활성입니다. 수집/정밀도/입력 로그는
  [플레이 결과](../Features/Gameplay/Results.md)가 기준입니다.

## 프레임과 종료

에디터 진입 시 Workspace의 EditorPlayback에 AudioSystem을 연결합니다.
Editor와 플레이 Scene은 계속 DestroyOnExit이며 Canvas·분석 작업·음성은 나갈 때 정리합니다.
Space가 재생 의도를 설정하면 mode/analysis의 revision별 파일·cue를 받아 준비하고,
매 update DSP 시각으로 음악·히트사운드 예약과 편집 cursor를 갱신합니다.
Scene은 연결/Update/Shutdown만 호출합니다. 종료 시 에디터 Voice를 먼저 정지하고
취소된 비동기 Clip을 AudioSystem에 넘겨 I/O가 끝난 뒤 해제하도록 합니다.

매 update에서 엔진은 timestamp가 보존된 Raw Input 이벤트를 Client에
전달합니다. 각 Scene은 논리와 관리자가 소유한 Visual2D tree만 갱신하며,
화면 Canvas의 Update·resize·제출은 `ScreenVisual2DManager`가 수행합니다.
D3D12 command 기록과 present는 엔진이 담당합니다. 종료 시 활성 Scene부터
`Shutdown`하여 Canvas observer와 오디오 voice를 먼저 해제한 후 엔진 장치를
역순으로 종료합니다.

`YOUMUGame`의 Client hook은 F7을 감지하고 `Presentation/PerformanceBand`의 성능 띠를 켜고 끕니다.
띠는 `YOUMUGame`이 초기화 때 만드는 자기 Canvas(모든 Scene Canvas 위 z 순서)에 있고, 측정이 새로 오면
값을 바꿉니다. 이 표시는 Scene이나 엔진 루프의 소유물이 아니므로 Scene 전환과 관계없이 유지됩니다.

플레이 옵션은 launch/session/result에 값으로 고정합니다. Accelerate는 공통 시계의 QPC/DSP 비율과 BGM/샘플 음정 정책을 함께 적용합니다. 결과의 비동기 기록 저장과 선택 화면의 비동기 조회는 [PlayOptions](../Features/Gameplay/PlayOptions.md)을 참고합니다.

## 플레이 한 프레임

엔진은 `Update`를 가능한 한 자주, `Render`는 주사율에 맞춰서만 부릅니다. 판정은 `Update` 안에서 입력 이벤트의
QPC 시각과 세션의 `RhythmTimer` 하나로만 하며, 그리기 시각은 판정에 쓰지 않습니다([TIME-01](../Design/Decisions.md#time-01-시간과-입력)).

```mermaid
sequenceDiagram
    participant En as 엔진(PhantomCore)
    participant Sc as RhythmTestScene
    participant Co as GameplaySessionController
    participant Ps as PlaySession
    participant Au as GameplayAudioSession
    participant Pr as GameplayPresenter
    En->>Sc: Update(Raw Input 이벤트와 QPC 시각)
    Sc->>Co: Update
    Co->>Co: 재시작 키 · ESC 처리
    loop 입력 이벤트마다(시각 순서)
        Co->>Ps: ProcessInput(키, 누름/뗌, 이벤트 시각)
        Ps-->>Co: NoteProcessResult
        Co->>Au: PlayNow(히트사운드 즉시 재생)
    end
    Co->>Ps: Update(현재 시각, 누르고 있는 키)
    Ps-->>Co: NoteProcessResult(지나간 노트 MISS 등)
    Co->>Au: YME 자동화 적용 · 메트로놈 예약(DSP 시각)
    Co-->>Sc: 피드백 목록
    Sc->>Pr: ApplyFeedback · AdvanceEffects · 입력 표시
    Sc->>Sc: 일시정지 메뉴 · 결과 전환 확인
    En->>Sc: Render
    Sc->>Pr: UpdateHp · UpdatePresentation(현재 시각)
    En->>En: Canvas 제출 · D3D12 기록 · Present
```

근거: `RhythmTestScene::Update`/`Render`, `GameplaySessionController::Update`/`UpdateGameplay`,
`Client/GameFlow/Submodules/GameplayInput.cpp`(`ProcessRhythmInput`), `GameplaySessionController.cpp`(`UpdateSession`·`ConsumeResult`).

- 한 입력 묶음의 첫 이벤트 전 키 상태는 Raw Input의 마지막 상태에서 거꾸로 계산합니다. 입력 사이에 완전히 지나간 노트는
  그 입력보다 먼저 처리합니다([Rules](../Features/Gameplay/Rules.md)).
- 히트사운드는 판정 직후 바로 울립니다. 음악·메트로놈처럼 미래 시각에 울릴 소리만 DSP 시각으로 예약합니다.
- ESC가 눌린 묶음에서는 ESC 시각에서 판정을 멈추고, 그 뒤의 입력은 노트에 넣지 않습니다.
