# 플레이 화면·노트 표현

플레이 Scene의 화면(로딩, 기어·레인·노트, HUD, 판정 표시)과 표시 객체의 소유·수명 계약이다.
판정 규칙은 [Rules](Rules.md), 결과는 [Results](Results.md), 일시정지는 [Pause](Pause.md)가 소유한다.
스킨 그림의 파일 이름·크기·교체 규칙은 [Assets](../Assets.md), 시안(Penpot `Gameplay · Sky`)은 [디자인 참조](../../Design/References.md)다.

픽셀 좌표·크기·색·배율·노드 이름의 원본은 코드다: 소유 표의 각 `.cpp` 머리 상수와 `GameplaySupport.h`.

## Scene 흐름과 소유 코드

- 플레이 Scene은 `RhythmTestScene`(Scene id `YOUMU.RhythmTest`)이다. 곡 선택 `MusicSelectScene`(id `YOUMU.Lobby`)이 넘긴
  `GameplayLaunchRequest`의 YMP/YME로 모드가 세션을 만든다.
- `DestroyOnExit`이다. 플레이마다 새로 만들고, 나갈 때 Canvas·audio voice·session을 함께 지운다. Result로는 값 데이터만 간다.
- Result로 가는 때: 패턴 완료 3초 뒤(`--rhythm-debug`에서는 자동 이동 없음), 패턴이 끝난 뒤의 Esc, 일시정지 메뉴의 Retire.
- 패턴이 남아 있을 때 Esc는 [일시정지 메뉴](Pause.md)를 연다. 시도가 시작되기 전의 로딩 화면(채보 오류 화면 포함)에서 Esc는
  곡 선택으로 돌아간다([로딩 화면의 Esc](#로딩-화면)).

| 클래스 | 소유 |
| --- | --- |
| `GameplaySessionController`(`Client/GameFlow`) | 시간·입력·모드 공통 상태머신. 오디오는 `GameplayAudioSession`, 표시할 이벤트는 `GameplayFeedback`으로 넘김 |
| `GameplayPresenter` | 플레이 Canvas 소유, 아래 View에 초기화·갱신 위임 |
| `GameplayGearView` | 기어 띠·입력 패널·레인·키빔·판정원과 아래 기어 View. 플레이 화면과 에디터 Preview가 같이 쓴다 |
| `GameplayLayout` / `GameplayFeedbackVisuals` | 배치 / 판정 문구·정확도·오류 표시 연결 |
| `GameplayNoteView` | 노트·롱노트 몸통·tick·마디선·풍선/뎅뎅 처리 연출·남은 타수 배지 |
| `GameplayInputView` | 키 표시와 섬광 |
| `GameplayJudgementView` | 하단 타이밍 인디케이터와 판정 글자 |
| `GameplayComboView` / `GameplayStatisticsView` / `GameplayProgressView` / `GameplayHpView` / `GameplayHighlightView` | 콤보 / 점수·판정 수 / 진행바 / HP 게이지 / Highlight |
| `GameplayLoadingSettings`, `LoadingStartWait` | 로딩 화면의 플레이 설정 판, 시작 대기 |
| `GameplaySkipButton` | [SKIP](#skip) 버튼 그림과 클릭(이동 여부와 이동은 컨트롤러) |
| `ReplayStage` | [리플레이](Replay.md#재생)일 때만: 조작 부품의 명령을 컨트롤러에 넘기고, 기록된 HP를 갖고, 끝난 뒤 갈 곳을 정함 |
| `ReplayControls`, `ReplayMarks` | [리플레이 조작 부품](Replay.md#조작-부품) |
| `PlayBackground` | 로딩·플레이 화면이 함께 그리는 채보 BG의 읽기와 handle([로딩 배경](#로딩-화면)) |
| `LaneKeyBeam`, `UiErrorLine`(`Client/Presentation`) | 키빔, 화면 오류 줄 |

- View는 `Client/GameScene/RhythmTestScene/Submodules`에 있다. 에디터 Preview도 쓰는 기어·노트·BG 부품(`GameplayGearView`,
  `GameplayNoteView`, `NoteLooks/`, `PlayBackground` 등)은 `Client/Presentation/Gameplay`에 있다.
- Canvas가 노드를 소유하고 View는 비소유 포인터만 갖는다. `Shutdown`은 포인터를 놓은 뒤 Canvas handle을 반납한다.
- 표시가 관찰하는 `PlaySession`은 Presenter보다 오래 살아야 한다.
- Canvas 층: 리플레이 조작 7 < SKIP 8 < 플레이 설정 판 9 < 일시정지 메뉴 10 < 오류 줄 11.

## 키빔과 배경

키빔(`LaneKeyBeam`):

- 등록된 게임 키의 Pressed 입력을 판정한 뒤 Scene이 `OnKeyPressed(result)`를 넘긴다. 플레이어·[리플레이](Replay.md#재생)·[오토플레이](AutoPlay.md)의 누름만 빔을 켠다(자동 MISS·키 해제는 없음).
- 색: 빈 입력·범위 밖 입력·정확도 없는 Roll tick은 흰색, 판정 결과는 앞 등급의 색에서 자기 등급의 색까지 시간 오차로
  보간(MAX는 흰색, BAD는 자기 색), POOR(`IsPoor`)는 적색(`WrongInputColor`).
  - 보간 위치는 그 노트의 판정 범위 안의 위치다(`JudgementResult::windowPosition`: 앞 등급 범위의 끝에서 0, 자기 범위의 끝에서 1).
    판정이 넘기므로 JudgeLevel과 싱코페이션의 추가 범위를 따른다. PERFECT는 범위 안의 점수가 모두 같아 점수로는 알 수 없다.
- 200 ms 선형 알파 페이드. 재입력은 색·알파를 초기화한다. 표시용 `deltaSeconds`로 진행하며 판정 타이머와 무관하다.
- 불투명도 옵션(Display, 0~100%, 기본 100%, 모든 모드 공통)을 시작 알파와 페이드 전체에 곱한다. 시작 요청에 복사된 값을
  `GameplayPresenter::ConfigureKeyBeamOpacity`가 넘기며 모드 클래스는 다루지 않는다.

배경:

- YMP의 BG/offset은 그 YMP가 속한 곡 폴더의 `BG` 이미지와 화면 중심 기준 +Y 위쪽 좌표다(문법·실패 처리는 [YMP](../../Formats/Ymp.md)).
- 오프셋 없이 화면을 덮는 크기(비율 유지 cover)로 맞춘 뒤 오프셋만큼 옮긴다(osu!와 같음, `ChartBackgroundBounds`).
  크기는 오프셋과 무관하다. 오프셋은 높이 720 기준이라 화면 높이에 맞춰 늘리거나 줄인다.
- 옮겨서 드러난 가장자리는 BG 아래 화면 전체에 깐 검은 바탕(`CreateChartBackdrop`)이다.
- 선곡·로딩·플레이·리절트가 모두 `LayoutChartBackground` 하나로 BG와 검은 바탕을 함께 배치한다. 선곡은 오프셋을 적용하지
  않고 가운데에 둔다(로딩·플레이·리절트만 오프셋 적용).
- BG가 없거나 읽지 못하면 오프셋을 적용하지 않고, 검은 바탕은 보이지 않는다.

  | 화면 | BG가 없을 때 보이는 것 |
  | --- | --- |
  | 선곡 | 스킨 배경(검은 바탕도 숨음) |
  | 로딩·플레이 | 화면을 덮는 하늘색 판 |
  | 리절트 | 화면을 덮는 스킨 Sky |

- 에디터의 Preview와 Metadata BG 미리보기도 같은 규칙이다([ChartEditor](../ChartEditor.md)).
- 같은 정적 BG를 선곡·로딩·플레이·리절트가 쓴다. BGA·MP4 등 영상은 미정이다.
- 배경 밝기 옵션(Display, 0~100%, 기본 100%): `GameplayPresenter::ConfigureBackgroundBrightness`가 배경 그림(없으면 하늘색)의
  RGB에 곱한다. 0%는 검정, 알파는 그대로다. 로딩 배경도 같은 밝기다.

## 로딩 화면

세션·이미지·오디오를 준비하는 동안 별도 Canvas에 곡명, 패턴명, 곡 배경, 준비 막대를 보인다.
플레이 Canvas는 미리 구성하되 Gameplay 상태까지 숨긴다. 소유와 준비 순서는 [자원 로딩](../ResourceLoading.md)이다.

로딩 배경:

- 로딩·플레이 화면은 한 BG(`PlayBackground`, Scene 소유)를 함께 그린다. 다른 준비보다 먼저 시작한다.
- 창의 픽셀 크기(`ScreenImageFit`)로 읽는다. 창 크기는 곡 선택처럼 Canvas의 화면 크기(로딩 Canvas의 `ViewportSize`)에서 얻는다.
  이유: 엔진 서비스의 창 크기는 시작할 때 값이라 옵션에서 해상도를 바꾸면 달라진다.
  곡 선택과 같은 크기 단계라서 선곡에서 등록한 handle이 첫 프레임부터 보이고, 등록된 사본은 하나다.
  미등록 BG는 엔진의 worker 스레드가 읽고, 다 읽힌 뒤에 두 화면에 붙인다(`ScreenImageRead`가 그때까지 `ImageLease`를 쥐고 상태를 물음).
- 로딩·플레이 중 창이 커져 더 큰 단계가 필요하면 다음 Update에서 다시 읽는다. 새 그림이 읽힐 때까지 보이던 그림을 그대로 두고,
  읽힌 뒤 두 화면에 함께 붙인다. 창이 작아지면 다시 읽지 않는다.
- `PlayBackground`는 보이는 그림의 `ImageLease` 하나를 갖는다. 곡 선택의 그림이면 그 그림의 참조 카운트가 하나 늘 뿐이다.
  더 큰 단계로 바꿀 때와 Scene이 끝날 때 자기 `ImageLease`를 끝낸다. 곡 선택이 아직 참조하는 그림은 남는다.
  그래서 플레이 중 창을 키우면 곡 선택의 작은 그림과 Scene의 큰 그림이 함께 있고, 곡 선택은 돌아와서 큰 단계를 다시 읽는다.
  Scene은 두 화면(로딩·플레이 Canvas)을 놓은 뒤에 `ImageLease`를 끝낸다.
- Scene이 끝나면 읽는 중이던 `ImageLease`도 함께 끝나고, 엔진이 그 읽기를 취소한다. Retry는 같은 Scene이라 같은 BG를 그대로 쓴다.
- BG가 없거나 실패하면 기본 바탕을 유지하고, 플레이 화면이 준비되면 오류 줄에 이유를 보인다.
  더 큰 단계 읽기만 실패하면 보이던 그림을 그대로 쓰고 경고하지 않는다.

준비 막대(파일 수 기준, 왼쪽부터 채움):

- 채보 1, 플레이 화면 그림(스킨 그림과 곡 배경) 한 장마다 1, 소리 파일 하나마다 1. 같은 파일을 쓰는 여러 소리 id는 한 번만 센다.
- 채보를 읽기 전에는 비어 있다.
- 파일 하나 안의 진행(음악 디코드, Accelerate의 BGM 음정 유지 변환)은 세지 않는다.
- 준비가 끝나면 가득 찬 채 시작 대기가 끝날 때까지 남는다. 남은 시간 표시는 없다.
- `GameplayPresenter::PrepareAssets`가 첫 호출에서 플레이 화면의 스킨 그림을 모두 빌리고(`ImageLease`, `Shutdown`까지 가짐),
  요청한 순서대로 다 읽힌 그림(`GetImageStatus`)만 센다. 곡 배경은 첫 읽기가 끝나면(성공·실패) 센다.
  스킨 그림은 곡 배경의 첫 읽기가 끝난 뒤(또는 배경이 없을 때)에만 요청한다. 이유: 엔진의 worker는 요청한 순서로 읽고, 곡 배경이 맨 앞이다.
- 플레이 화면의 view는 그 뒤에 만들어져 같은 그림을 다시 빌리므로(읽기 없음), 플레이의 첫 프레임에는 읽는 중인 그림이 없다.
- 검증: GameplayPauseTests의 cold-start 경로(기다리는 동안 일부만 차고, 줄지 않고, 끝나면 가득 참).
- BG 크기 단계 검증: GameplayJudgementTests `TestPlayBackgroundScreenSteps`(handle 공유, 키움 재읽기, 크기 왕복 200회의 읽기·handle 수,
  읽는 중에 끝난 Scene, 재진입, 열리지 않는 파일과 읽다 실패한 파일, 처음 읽는 BG는 다 읽힌 뒤에 보임,
  소유: 곡 선택이 큰 창에서 읽은 뒤 줄인 경우와 플레이 중 키웠다 줄인 경우에 모두 놓으면 handle 0),
  GameplayPauseTests `--play-background`(실제 렌더러: 엔진 서비스가 다른 크기여도 곡 선택의 줄인 읽기가 첫 프레임에 보임, 플레이 중 키움,
  크기 바꾸기 스트레스 중 음악·프레임, Retry, 재진입, 끝에 BG handle 0).

플레이 설정 판(`GameplayLoadingSettings`, 화면 오른쪽):

- 배경 밝기: 이름 줄 아래 줄에 슬라이더와 값. 끄는 동안 플레이·로딩 배경에 바로 적용, 놓을 때 Option.ini
  `BackgroundBrightness`에 저장. 끄는 채로 화면을 나가면(Esc) 나갈 때 그 값을 저장한다.
  플레이 화면은 들어올 때 저장된 밝기를 읽으므로 Retry·Replay도 바꾼 밝기로 시작한다. MP4도 같은 밝기다.
- 개별 오프셋 −/+ 버튼: 5 ms(Ctrl 1 ms, Shift 20 ms). 키보드 `+`/`-`와 같은 규칙이다([개별 오프셋](Audio.md#개별-오프셋)).
- 판에는 설명 문장이 없다([UI-02](../../Design/Decisions.md#ui-02-ui-리디자인) 문구 최소화). 판 위에 포인터를 두면 시작을
  기다린다(아래 시작 대기). 판의 높이는 마지막 줄에 맞춘다.
- 시도의 시계가 처음 흐르기 전까지(Retry 뒤 로딩 포함) 보이고, 일시정지 메뉴가 열리면 숨는다.
  실제 곡이 아닌 데모·디버그 진입에는 없다.

시작 대기(`LoadingStartWait`가 정해 `GameplaySessionController::SetStartHeld`로 넘김):

- 준비가 끝나도 아무 동작 없이 1초(`LoadingStartWait::IdleSeconds`)가 지나야 시작한다. 음악은 준비된 채 기다린다.
- 동작: 마우스 이동·버튼·휠, 시작 키가 아닌 키(아래)의 누름. 놓는 것은 동작이 아니다.
- 계속 기다리는 동안: 마우스가 움직이는 동안, 포인터가 판 위에 있거나 슬라이더를 끄는 동안, 게임 창이 활성 창이 아닌 동안.
  멈추거나 판을 벗어나거나 창으로 돌아오면 1초를 다시 센다(포인터가 다른 화면으로 나가 멈춰도 같음).
- 시작 키: 아래를 뺀 모든 키와 플레이 키. 새로 누르면 판 위에서도 바로 시작하고, 준비 전에 눌렀으면 준비가 끝나는 즉시
  시작한다. 곡 선택에서 누른 채 들어온 키는 새로 누를 때만 센다.
- 시작 키가 아닌 키(`LoadingStartWait::KeepsWaiting`): 플레이 키로 지정되지 않은 것만 해당한다.
  - Esc(아래), 개별 오프셋 `+`/`-`(두 줄 모두)와 그 단계 키 Ctrl·Shift, Alt.
  - 도구 키 F7·F8·F9·F12.
  - 시스템·장치 키: Tab(Alt+Tab), Caps·Num·Scroll Lock, Pause, PrintScreen, Windows·메뉴 키, 한/영·한자 등 IME 키,
    볼륨·음소거·미디어·브라우저·실행 키, 절전 키.
- 1초는 로딩 화면이 뜬 때부터 센다. 준비가 1초 넘게 걸리는 동안 동작이 없었으면 준비가 끝나는 즉시 시작한다.
- 준비 실패로 일시정지 메뉴가 열리면 셈을 멈추고, 닫히면 1초를 다시 센다.
- 다시 뜬 로딩 화면은 시작 키를 새로 받는다(이전 로딩에서 누른 시작 키는 잊는다).
- 플레이한 시도의 Retry(일시정지 메뉴)와 재시작 키로 다시 뜬 로딩 화면은 1초를 기다리지 않는다(판 위 포인터와 시작 키만
  적용). 시작하지 못한 시도의 Retry(준비 실패 메뉴)와 결과 화면의 Retry(Scene을 새로 엶)는 처음처럼 1초를 기다린다.

로딩 화면의 Esc(`RhythmTestScene::LeaveLoadingOnEscape`):

- 시도의 시계가 처음 흐르기 전(Retry·재시작 키로 다시 뜬 로딩 포함)의 Esc는 곧바로 곡 선택으로 간다.
  일시정지 메뉴·결과·기록은 없다.
- 플레이 Scene이 끝나며 채보 읽기(작업 스레드의 취소), 음악·타격음, BG 읽기와 lease를 모두 놓는다.
- 곡 선택은 Retire 뒤와 같다: 선택한 곡·난이도가 남고 미리듣기는 시작 위치부터 재생한다.
- 준비 실패로 이미 열린 메뉴에서는 Esc가 메뉴의 규칙을 따른다. Retry의 페이드 동안에는 입력을 받지 않는다.
- 검증: GameplayPauseTests `CheckLoadingWait`(1초, 시작 키, 시작 키가 아닌 키, 플레이 키), `--loading-escape`(24회 반복:
  첫 프레임, 채보 읽기 중, 로딩이 보인 뒤, 준비 전 시작 키 뒤 Retry로 다시 뜬 로딩과 Retry 페이드 중 Esc 무시, BG 읽기·음악
  디코드 중(디코드 취소), 준비 실패 메뉴의 Retry 뒤 로딩이 처음처럼 기다림, 슬라이더를 끄는 중 Esc(값 저장). 곡 선택에서
  Canvas·image lease·voice·소리 파일이 들어가기 전 수로 돌아옴).

## 기어와 입력 패널 배치

- Lane은 로컬 `+Y`(미래 방향)로 진행하는 세로 노드다. Taiko는 이 부모 하나만 Z축 `-90°` 회전한다. 키빔·판정원·마디선·노트·
  롱노트 body/tail/tick이 모두 Lane의 자식이라 회전을 상속하고, 갱신은 Lane 로컬 Y만 바꾼다.
- 기어 전체의 이동은 `ScrollGear` 부모의 Transform 한 곳에서 한다. 레인 회전은 레인 하위에만 적용되어 입력 키 그림은 바로 선다.
- 기어 바깥 테두리 하단을 화면 중앙 가로선에 맞춘다. Lane과 기어 표면은 오른쪽 화면 끝까지 이어진다.
- `InGame` PNG는 1920×1080 제작 크기다(1280×720 논리 Canvas에서 2/3 배율). 노트·롱노트 파츠 크기는 PNG 메타데이터에서 계산한다.
- Canvas는 `FixedHeight`다. 넓은 창에서는 배경과 기어가 늘어난다.
- 판정 글자와 레인 위 풍선·뎅뎅 헤드는 레인 회전을 반대로 보정해 바로 선다.
- 그리는 순서는 키빔 → 판정원 → 노트다. 노트끼리는 시각이 빠른 노트가 앞, 같은 시각이면 ID가 작은 노트가 앞이다.
  보이는 목록만 정렬하므로 노트 속도 차이·되감기·재생성에도 생성 순서에 기대지 않는다.

키 표시:

- 누르는 동안 키 점등(`KeyLight`)을 노트와 같은 Ambient 색으로 켠다(Don 적색, Kat 청색). 키 얼굴도 같은 색이 되고 평소에는 기본 색이다.
- 주 키(첫 번째 할당 키)와 보조 키의 차이는 누를 때의 불빛이다. 주 키를 누를 때마다 흰색 십자광 `KeyPressFlash`가,
  보조 키(어느 것이든)를 누를 때마다 그보다 작고 약한 흰색 `KeySubPressFlash`(기본 스킨은 x자)가 다시 켜지고 0.1초 동안
  선형으로 사라진다.
- 둘을 같은 프레임에 누르면 둘 다 켜지고 십자광이 위에 그려져 8방향 별로 보인다. 주 키가 비어 있어도 보조 키는 작은 불빛을 켠다.
  누르고 있는 동안에는 점등만 남는다.

## 인게임 World 부모·자식 관계

- 플레이 Canvas 루트(화면 중앙 원점, +Y 위쪽) 아래에 배경, `ScrollGear`, 화면 기준 HUD를 둔다. 노드 이름은 `GameplayLayout.cpp`와 각 View가 원본이다.
- `ScrollGear` → Lane(레인 타일, 키빔, Highlight 빛, 마디선, 판정원 → 판정 글자, 노트 레이어 → 노트 → 헤드·몸통·테일·틱)과
  입력 패널(키 점등·섬광, 콤보).
- HUD(기어 밖): 진행바, 점수·정확도, 판정 수, HP 게이지, 타이밍 인디케이터, 풍선/뎅뎅 처리 그림, 남은 타격 배지.
- 별도 Canvas: 로딩 화면, 플레이 설정 판, 일시정지 메뉴, 화면 오류 줄(첫 진단 때 생성).

## 노트 스크롤과 자산

스크롤:

- 출현 위치는 고정 픽셀이 아니라 현재 Canvas 논리 폭의 Lane 길이와 가장 큰 노트 head의 반지름에서 계산한다.
  head 전체가 화면 밖에 있을 때부터 들어온다.
- Base BPM에서 16분음표 중심 간격은 기본 노트 그림 지름의 85%다. 스크롤 배율 효과가 없으면 속도는 곡 전체에서 일정하고,
  BPM 변경·delay는 노트 시각 차이로만 간격에 나타난다.
- YME `#NoteSpeed`는 노트/head 시각에서 정한 고정 배율, `#ScrollSpeed`는 현재 시각의 공통 배율을 적분한 거리,
  `#OverallSpeed`는 현재 시각의 배율로 화면의 모든 거리(롱노트 길이·틱 간격 포함)를 함께 늘이고 줄인다
  ([YME 속도](../../Formats/Yme.md#속도)). `#ScrollSpeed`가 바뀌어도 노트가 순간 이동하지 않고, `#OverallSpeed`의 순간 변경은
  보이는 노트 간격을 한 번에 바꾼다. 에디터 Preview도 같은 계산이다.
- 마디선도 시각과 노트 속도 배율을 가진 스크롤 오브젝트다. `TaikoSessionBuilder`가 표시 마디 시작 위치에서 배율을 고정하고,
  노트 헤드·마디선·틱이 같은 거리 계산(`GameplayNoteView::LaneObjectPosition`)을 쓴다.
  음수 delay로 잘린 마디는 살아남은 시작 위치를 쓴다.
- 노트 속도가 느린 미래 노트 하나가 다른 노트의 표시 범위를 넓히지 않고, 느린 마디선도 화면에 든 뒤 늦게 생기지 않는다.
- 노트를 미리 준비하는 범위는 채보의 가장 작은 `#OverallSpeed`로 잡고, 시작 대기는 첫 오브젝트 시각의 `#OverallSpeed`로 계산한다.
- 창 크기가 바뀌어도 노트·tick 간격은 그대로다.
- 시작 대기(pre-roll)는 최소 2초다. 첫 가시 구간의 진입 거리를 역산해, 낮은 BPM이나 넓은 화면에서 더 필요하면 늘린다.

자산([skin.ini](../Assets.md#skinini와-씬별-이미지)):

- 기본본은 `YOUMU.Assets/Assets/Skins/Default Skin/InGame`의 PNG다. 선택 스킨에 없는 파일만 내장본으로 대체한다.
  에디터도 같은 노트 이미지 키를 쓴다.
- 노트·롱노트 그림에 Don/Kat/Roll Ambient 색을 곱하고 대응하는 `*Overlay.png`를 흰색 그대로 위에 그린다.
- 일반/큰 롱노트는 body·tail이 다르고 Buzz tick은 마름모 자산이다.
- 기본 히트사운드: `don.wav`, `kat.wav`, `bigdon.wav`, `bigkat.wav`. 풍선 완료음은 같은 `HitSounds/TaikoMode`의 `pop.wav`.

오디오 준비·예약은 [Audio](Audio.md)와 [타이머](Rules.md#한-개의-타이머)가 소유한다. 오디오 오류는 오류 줄에 보이고 판정 시간축을 바꾸지 않는다.

풍선·뎅뎅([UI-02](../../Design/Decisions.md#ui-02-ui-리디자인)):

- 롱노트 body/tail 없이 전용 PNG만 쓴다. 원판 중심이 노트 위치다.
- 색은 PNG에 들어 있다(코드는 곱하지 않는다). 기본 스킨의 풍선(`Balloon`, `BalloonProcessing`)은 Don 노트가 화면에 보이는
  색(회색 노트 그림 × `DonRed`)이고, 뎅뎅은 롤과 같은 금색이다. 스킨을 바꾸면 그 스킨의 그림 색이 그대로 보인다.
- 시작~종료 시각에 입력이 없으면 판정원에 멈춘다. 첫 유효 입력부터 화면 가운데 처리 그림(`BalloonProcessing`·`DengDengProcessing`)으로 바뀐다.
- Balloon은 `accepted/required` 진행률만큼 0.72→1.10배로 커지고, 완료하면 1.40배까지 커지며 200 ms 동안 사라진다(터짐).
- DengDeng은 0.6초에 한 바퀴 시계 방향으로 돌고, 완료하면 200 ms 페이드아웃한다.
- 제한 시간 안에 못 끝낸 노트는 종료 시각부터 원래 Lane 속도로 판정원을 지나간다.

남은 타격이 하나인 노트([UI-02.31](../../Design/Decisions.md#ui-02-ui-리디자인)):

| 노트 | 첫 타격 | 보이는 그림 |
| --- | --- | --- |
| 큰 동 / 큰 캇 | 인정됨 | 작은 동 / 작은 캇 |
| 보라 | 동 | 작은 캇 |
| 보라 | 캇 | 작은 동 |

- 프레임마다 노트의 상태에서 정한다(`NotePresentationInfo::VisualNow`). Rewind·Retry·리플레이 이동 뒤에도 그 시점의 그림이다.
- 남은 입력은 `INoteRule::LastHitAction`, 그 입력의 노트 종류는 모드의 표(`TaikoLastHitVisuals`)다. 여러 번 치는 노트가 한 번만 남았을 때다.
- [Max Stroke 1](Rules.md#큰-노트와-max-stroke)의 큰 동·큰 캇은 한 번 치는 노트라 작은 그림으로 바뀌지 않는다.
- 인정되지 않은 입력은 그림을 바꾸지 않는다. 끝난 노트와 MISS가 된 노트는 다른 노트처럼 사라진다.
- 있던 노드의 그림·크기·색만 바꾼다(`INoteLook::ShowHead`). 노트 중심은 그대로다. 스킨의 `note`·`noteoverlay`를 쓴다.
- 플레이·리플레이·오토플레이·MP4·에디터 Preview가 같다. 롤·풍선·뎅뎅·Buzz와 에디터의 편집용 레인은 바뀌지 않는다.

남은 타격 배지:

- 풍선·뎅뎅은 처리 그림 아래, 롤·큰 롤은 판정원 오른쪽 위에 남은 수를 보인다. 롤은 `DrumRollInputRule::Progress`의 실제/요구 타격 수를 쓴다.
- 첫 유효 타격 뒤 나타나고, 요구 횟수를 넘겨도 0을 유지하며, 종료·실패·초기화 때 숨는다.

정확도 표시(형식은 `Presentation/AccuracyText.h`, 플레이·결과·기록·노트 그룹 공용, 언어 파일에 서식 키 없음):

- 노트별 평균을 소수 둘째 자리까지 보이고 그 아래는 버린다(99.999999% → `99.99%`, `100.00%`는 정확히 100%일 때만).
  확정된 노트가 없으면 `--.--%`다. 계산·저장·랭크 판정은 0.000001% 단위 값을 쓴다([UI-02](../../Design/Decisions.md#ui-02-ui-리디자인)).
- 오른쪽 위 판 안 점수 바로 아래 줄에 라벨 없이 숫자만 둔다.

HP 게이지([UI-02](../../Design/Decisions.md#ui-02-ui-리디자인)):

- 화면 왼쪽 끝, 기어 위에 놓인다. 채움은 HP만큼 왼쪽부터 잘라 보인다(늘이지 않음). 숫자는 없다.
- 채움은 지금 보이는 게이지가 정한다(`HpGaugeFillOf`: 클리어 선 아래와 선부터 각각, 색이 있으면 `Fill` 그림에 그 색을 입히고
  없으면 스킨 그림 `FillLow`·`FillClear`를 그대로 쓴다).

  | 게이지 | 클리어 선 아래 | 선부터 |
  | --- | --- | --- |
  | Easy | 초록(`theme::EasyGauge`) | 금색 `FillClear` |
  | Normal, 게이지 이전의 기록 | 파랑 `FillLow` | 금색 `FillClear` |
  | Hard | (선 없음) | 빨강(`theme::HardGauge`) |
  | Lunatic | (선 없음) | 보라(`theme::LunaticGauge`) |

  Floating에서 게이지가 바뀌면 채움도 바뀐다. 리플레이와 MP4는 그 시도가 보인 게이지와 값을 그대로 보인다.
- 보일 게이지와 그 뒤에 겹칠 게이지는 플레이가 정하고(`HpShown`, [HP-01.9](../../Design/Decisions.md#hp-01-hp-게이지)) `GameplayHpView`는
  그리기만 한다. 겹칠 게이지는 같은 채움 규칙으로 그 게이지의 값까지 그리고 45%(`HpGaugeBehindOpacity`)로 비친다. 보이는 게이지의 채움이
  그 위를 덮으므로 더 찬 부분만 보인다. Floating이 Normal로 내려온 동안 Easy가 이렇게 보인다.
- 마지막 노트가 확정되면 결과가 될 게이지 하나만 남는다. 결과로 넘어갈 때까지 그대로다.
- 클리어 선이 있는 게이지(Easy·Normal, 60%)는 `ClearMarker`를 그 자리에 둔다. Hard·Lunatic은 선이 없어 `ClearMarker`를 숨긴다.
- 일시정지 메뉴나 Rewind로 그 시도의 HP가 꺼지면 자물쇠(`Lock`)를 보이고 채움은 멈춘다. 겹친 채움도 멈춘 값으로 남는다.

Highlight(YME `#Highlight`, `AutomationPlayback::IsHighlightActive`):

- 판정원을 금빛으로 덧그리고 뒤에 호박색 빛, 바깥에 금빛 고리 한 겹을 둔다. 빛의 불투명도와 고리 크기는 박(4분음표)마다
  커졌다 줄어든다.
- 켜고 꺼질 때 곡 시간 250 ms로 페이드한다. 일시정지 중에는 그대로, 뒤로 이동하면 페이드 없이 새 상태다.
- 빛은 레인 크기로 잘려 입력 패널 위로 번지지 않는다.

화면 오류 줄(`UiErrorLine`, 플레이·로딩 공용, 일시정지 덮개 위):

- 화면 위쪽 가운데 한 줄에 종류, 파일 경로와 행(없으면 숨김), 원인을 둔다. 넘치는 원인은 오른쪽에서 잘린다. 오류가 비면 숨는다.

| 종류(영어 캡션) | 내용 |
| --- | --- |
| `Chart` | 채보 파일 이름과 원인 |
| `Effect file` | YME 경로와 행, `[대상] 원인`. 세션 Reset까지 유지하고 판정은 계속 |
| `Audio` | 오디오 초기화, 음악·히트사운드 준비 오류의 원인만 |
| `Background image` | BG 경로와 원인. 경고만 하고 로딩 배경은 단색으로 남음 |
| `Skin image` | 첫 그림의 파일 이름과 원인 |

- 스킨 그림 하나를 읽을 수 없으면(사용자 스킨의 깨진 파일, 백신이 가져간 내장 파일) 플레이를 멈추지 않는다.
  파일이 열리지 않는 경우와 열린 뒤 worker의 읽기에서 실패하는 경우 모두 같다.
  같은 이름의 `Default Skin` 그림을 쓰고, 그것도 안 되면 투명한 1×1 자리 그림을 쓴다.
  대체는 그 플레이 Scene 동안만이다(`ImageAliasLease`). 다음 플레이는 스킨 파일을 다시 시도한다. 자리 그림조차 만들 수 없으면
  (픽셀 칸이 다 참) 별칭을 두지 않고, 화면은 `LeaseSkinImage`에서 빈 그림을 받는다(게임 로그 한 줄).
- 플레이 Scene이 끝나면 빌린 그림을 모두 놓는다. 읽는 중이던 그림의 읽기는 취소된다.
- 채보를 열 수 없으면(파일 없음·깨짐, 없는 모드, 칠 노트 없음) 예외 없이 로딩 화면에 `Chart` 오류를 보이고 Esc가 곡 선택으로 돌아간다.
  곡 선택에서 시작한 플레이는 들어가기 전에 검사하므로, 이 화면은 검사 없이 들어오는 경로(`--rhythm-debug` 등)와
  검사 뒤 파일이 바뀐 때에만 나온다.
- 사용자 보간식의 트랙별 정상값 유지·복구는 [YME](../../Formats/Yme.md)의 보간 절이다.
- 검증: GameplayPauseTests `--broken-chart`·`--broken-skin-image`(파일이 열리지 않음)·`--broken-skin-read`(읽다 실패)·
  `--broken-chart-background`, `TestEmptyGameplayEntry`. cold-start 경로는 플레이의 첫 프레임이 읽는 중인 그림을 그리지 않는지도 본다.

## 콤보·점수·판정 누적 HUD

`GameplayStatisticsView`가 표시하고 값은 세션의 결과 수집기가 소유한다(UI는 `PlaySession::Statistics()`만 읽음).

- 콤보는 입력 패널의 키 그림 아래, 점수는 오른쪽 위 판의 윗줄(정확도는 아랫줄)이다.
- 판정 누적은 오른쪽 아래 판의 4열×2행(MAX·PERFECT·GREAT·GOOD / BAD·MISS·OK·POOR)이며 이름 앞에 판정 색 점을 둔다.

점수:

- `PlaySession::Score()` = 확정 노트의 정확도 정수 단위 합 ÷ 전체 유효 논리 노트 수(버림). 현재 정확도 × 100,000,000 × 처리한
  노트 비율과 같다. 예: 100개 중 50개를 MAX로 처리하면 정확도 100%, 점수 50,000,000.
- 완료나 MISS로 확정된 논리 노트만 든다. 확정 전이거나 빈 채보는 0점이다. 종료 시점의 점수가 리절트로 간다.

콤보(노트 처리가 완전히 끝났을 때 계산):

- 일반·큰·보라 노트: BAD·early BAD·POOR·[BAD 복귀](Rules.md#bad-복귀-판정) 없이 GOOD 이상으로 완료하면 논리 노트당 1.
- 롤 계열: OK(타격·틱을 하나라도 처리한 완료)면 1. Buzz는 헤드가 깨끗하고 몸통 틱을 하나 이상 처리해야 OK다.
- 큰 노트의 첫 입력, 롱노트의 개별 타격·틱은 콤보가 아니다. 그 밖의 완료·MISS는 콤보를 0으로 만든다.
- POOR나 early BAD는 그 순간 콤보를 바꾸지 않고 노트가 끝날 때 0이 된다.

누적 판정의 정의는 [리절트 집계](Results.md#점수와-판정-개수)와 같다. Retry/Reset은 콤보·최대 콤보·판정 횟수를 초기화하고,
Rewind·뒤로 탐색은 남은 판정 이력으로 다시 계산하며, Resume은 유지한다.

## 하단 플레이 진행바

`GameplayProgressView`가 소유하는 표시 전용 띠다(입력·탐색 없음, 판정·오디오·Result 전환과 무관).
화면 아래 끝의 전체 폭 띠이며 그림은 [진행 막대 그림](../Assets.md#진행-막대-그림)이다.

- 0 ms가 시작, 실제 생성된 노트의 마지막 시각(롱노트는 tail)이 100%다. 세션 진입 때 한 번 계산하며 BPM·delay·offset이
  적용된 정수 us 시각을 쓴다. 판정 유예·음원 길이·Result 전환 대기 3초는 포함하지 않는다.
- 음수 시작 대기에는 0%, 마지막 시각 뒤에는 100%. 노트가 없으면 0%. 마지막 시각이 0 ms 이하인 채보는 그 시각에 100%가 되고
  시간 문구는 음수 대신 `0:00`이다.
- 같은 `RhythmTimer` 시각을 쓴다(별도 진행 시계 없음).
- 현재/전체 시간은 `m:ss`이고 전체 시간은 마지막 노트 시각이다.

## 실패 연출

실패한 플레이가 Failing 상태인 동안 보인다([FAIL-01](../../Design/Decisions.md#fail-01-실패-연출)). `GameplayFailView`가 플레이
화면 위의 Canvas(순서 6: 플레이 화면 0 위, 리플레이 조작 띠 7 아래)에 그리고, 플레이·리플레이·MP4가 같은 뷰를 쓴다
(`play_presentation::PresentStep`). 그림은 실패한 뒤의 초(`GameplaySessionController::FailingSeconds`)만으로 정해진다.

| 시간(초) | 화면 |
| --- | --- |
| 0 ~ 0.06 | 화면이 18% 어두워진다 |
| 0.10 ~ 0.36 | 검광(`Fail.Slash`)이 선을 따라 왼쪽 아래에서 오른쪽 위로 지나간다. 머리가 0.18초에 닿고 꼬리가 0.33초에 따라온다 |
| 0.17 ~ 0.32 | 온 화면이 한 번 밝아진다(가장 밝을 때 16%) |
| 0.20 ~ | 선(`Fail.Line`)이 남는다. 0.36초까지는 가늘고, 0.40~1.30초에 사라진다 |
| 0.20 ~ 0.36 | 두 쪽이 선을 따라 3 단위만 어긋난다 |
| 0.36 ~ 1.20 | 두 쪽이 선을 따라 104 단위 더 미끄러지고 선에서 300 단위 벌어지며 절반까지 어두워진다. 처음 0.2초쯤 5 단위 안에서 흔들린다 |
| 0.36 ~ 1.21 | 조각 46개가 선에서 튀어 떨어지며 사라진다(하나의 수명 0.35~0.85초) |
| 0.68 ~ 0.96 | `FAILED`(`Fail.WordUpper`·`Fail.WordLower`)가 1.35배에서 줄며 선을 따라 46 단위 어긋난 채 나타나 맞춰진다 |
| 1.55 ~ 1.80 | 어두워진다 |

- 선은 화면 가운데를 지나고 가로 1280마다 430 오른다(`ScreenCutRise`). 단위는 1280×720 기준의 화면 단위다.
- 두 쪽은 플레이 화면이 실패한 순간의 그림이다(`ScreenCut`, FAIL-01.11). 그림을 찍는 것은 실패한 프레임을 그린 직후이고
  두 쪽은 그다음 Update부터 보인다. 그 전에는 멈춘 플레이 화면이 그대로 보인다. 화면의 효과(판정 글자, 키빔)는 Failing 동안
  멈춘다. 노트도 실패한 순간의 자리에 그대로 보인다: 세션은 남은 노트를 모두 MISS로 확정했지만 Failing 동안 기어를 갱신하지
  않는다. HP 게이지와 판정 개수는 확정된 값을 보인다.
- 연출 그림 네 장은 플레이를 시작하기 전에 다른 플레이 그림과 함께 읽는다.

## SKIP

osu!의 SKIP이다. 결정은 [PAUSE-01.6](../../Design/Decisions.md#pause-01-일시정지와-복원).

- 첫 노트(모든 레인의 첫 노트 중 가장 이른 것)가 채보 시각 3초 이상(3초 포함)이면 첫 노트 2초 전으로 옮길 수 있다.
- 3초와 2초는 채보 시간이다(`SkipSpans::MinimumFirstNote`·`LeadIn`). Accelerate 2.0이면 목표는 실제로 첫 노트 1초 전이다(osu!와 같다).
- 목표보다 늦은 시각에서 시작한 시도(중간 지점부터 시작)에는 SKIP이 없다. Retry로 새 시도가 시작 전부터 시작하면 다시 있다.
- 옮길 수 있는 때: Gameplay 상태이고 시계가 흐르며(Loading·일시정지·음악 준비 중·Debug 정지 아님) 현재 시각이 목표보다 앞.
  그동안만 버튼이 보인다. Rewind로 목표 앞으로 돌아가면 다시 보인다.
- 키: `Option.ini` `[Controls] SkipKey`(기본 Space, [옵션 파일](../TextManagement.md)). 같은 프레임의 앞선 입력은 원래 시각으로 판정하고
  SKIP 뒤의 입력은 이동이 끝날 때까지 받지 않는다(Resume 뒤와 같다). 한 프레임에 여러 번 눌러도 한 번만 옮긴다.
- 버튼: 레인 아래 오른쪽(그림의 위 352, 오른쪽 끝이 화면 오른쪽에서 41.5). 왼쪽 버튼을 누르면 그 프레임의 키 입력을 판정한 뒤
  그 프레임의 시계로 옮긴다.
- 그림: 스킨 `InGame` `Skip`을 1080p 크기 그대로 그린다. 반투명은 그림의 알파이고 코드는 색·알파를 바꾸지 않는다.
  포인터가 올라 있는 동안 `Skip.Hovered`를 쓰되, `Skip`과 같은 스킨에서 온 것만 쓴다(`SkinSetSelection::StateImage`).
  자기 `Skip`만 둔 스킨은 Default Skin의 `Skip.Hovered`를 빌리지 않고 `Skip`을 그대로 둔다. 모양은 [UI](../../Design/UI.md).
- 이동은 Resume·Rewind와 같은 `ContinueAt`이다: 시계 이동, 자동화 재평가, 음악 탐색과 QPC·DSP 시작 예약.
  그동안 상태는 메뉴 없는 Pause이고 ESC는 목표 시각에서 메뉴를 연다.
- 판정·점수·HP·클리어 자격은 바꾸지 않는다. `Skip` 제어 마커(출발·도착 시각, 메뉴 없음)를 남긴다.

### 간주 SKIP

노트 없는 긴 구간(간주)을 건너뛴다. 결정은 [PAUSE-01.12](../../Design/Decisions.md#pause-01-일시정지와-복원). 위의 키·버튼·이동·마커를
그대로 쓰고, 한 번 누르는 대신 누르고 있는다.

| 값 | 크기 | 단위 | 상수 |
| --- | --- | --- | --- |
| 누르는 시간 | 0.5초 | 실제 시간 | `SkipSpans::HoldTime` |
| 도착 | 다음 노트 2초 전 | 채보 시간 | `SkipSpans::LeadIn`(첫 SKIP과 같은 값) |
| 옮겨서 줄어드는 시간의 하한 | 2초 | 채보 시간 | `SkipSpans::MinimumGain` |

- 구간: 앞선 모든 노트(모든 레인)의 판정이 끝난 시각부터 다음 노트의 시각까지다. 판정이 끝난 시각은 `INote::ExpireTime`의
  최댓값이다(탭은 마지막 판정 범위의 끝, 롱노트는 꼬리).
- 구간 길이가 `누르는 시간 + 2초 + 2초`보다 길 때만 SKIP이 있다(같으면 없다). 누르는 0.5초 동안 채보는 0.5초 × Accelerate만큼
  흐르므로 이 길이는 채보 시간으로 Accelerate 1.0에서 4.5초, 2.0에서 5초, 0.5에서 4.25초다.
- 구간 안에서 새로 누른 것만 센다. 첫 SKIP 때부터, 또는 구간 전부터 누르고 있던 키는 세지 않는다. 0.5초가 되기 전에 떼면
  처음으로 돌아간다. 버튼은 왼쪽 버튼을 버튼 위에서 누르고 있는 동안이며, 포인터가 버튼을 벗어나도 끝난다.
  일시정지 메뉴·재시작·Debug 정지는 세던 것을 끝내고, 그 뒤에도 눌려 있는 키는 다시 세지 않는다.
- 0.5초가 찬 프레임에 그 프레임의 입력을 판정한 뒤 그 프레임의 시계에서 옮긴다. 그때 시계가 도착 시각 이상이면(프레임이 늦게 온
  경우) 옮기지 않는다. 어떤 Accelerate에서도 뒤로 가거나 제자리로 옮기지 않는다.
- 버튼이 보이는 때: 구간에 들어선 뒤부터, 지금 눌러도 0.5초를 채울 수 있는 동안(시계 + 누르는 시간 < 도착 시각)이다.
  그 뒤에는 새로 누를 수 없어 숨기고, 이미 세고 있는 것이 있으면 끝날 때까지 남는다. 마지막 노트 뒤에는 없다.
- 표시: 누르는 동안 버튼이 중심에서 조금 커지고(가득 찼을 때 5%, 처음에 빨리 커진다) 왼쪽부터 오른쪽으로 노란색이 찬다
  (0.5초에 가득). 찬 부분은 띠가 노란색(`theme::Sun`, 불투명), `›› SKIP` 글자가 남색(`theme::Ink`)이라 글자가 읽힌다.
  채움은 `Skip` 그림을 엔진의 두 색 그리기(`SpriteVisualComponent::SetDuotone`: 그림의 어두운 곳과 밝은 곳을 두 색으로, 모양은
  그림의 알파로)로 한 번 더 그려 왼쪽부터 자른 것이라, 스킨이 `Skip` 그림을 바꿔도 그 모양을 벗어나지 않는다.
  어두운 쪽이 노란색이 되므로 밝은 띠에 어두운 글자를 쓴 스킨은 띠가 남색, 글자가 노란색으로 찬다.
  값은 `GameplaySkipButton::HoldGrowth`·`HoldFill`이다.
- 구간 목록(`SkipSpans`: 첫 SKIP 구간과 간주들)은 세션을 열 때 한 번 만들고, 프레임은 시계로 찾기만 한다.
- 기록: 첫 SKIP과 같은 `Skip` 마커라서 [리플레이](Replay.md) 형식은 그대로다. 리플레이 재생·오토플레이·MP4 내보내기에는 첫 SKIP처럼
  SKIP이 없고, 재생 막대에 마커만 보인다.

## 판정 인디케이터와 판정 글자

`GameplayJudgementView`가 하단 인디케이터와 판정원 위 판정 글자의 상태를 소유한다. `NoteEvent`의 등급·오차만 읽고
점수·노트 처리·오디오를 바꾸지 않는다. 검증: `GameplayJudgementTests`.

인디케이터:

- 화면 가로 중앙, 기어 아래에 있고 0 기준선이 화면 중앙 x다. 반투명 판이 색 띠·타격 막대·EARLY/LATE·평균 오차를 감싼다.
  판은 PNG 그대로 그리며 날개와 탭은 두고 사이만 늘이거나 줄인다.
- 색 띠는 MAX/PERFECT/GREAT/GOOD/BAD 범위를 중심에 겹친 것이고 색은 `LaneKeyBeam::GradeColor`와 같다.
- 표시 범위는 BAD 범위에 양쪽 여유를 더한 것이다(판정레벨 50에서 ±90 ms + 10 ms씩 = ±100 ms). 다른 판정레벨은 기본 범위에
  비례한다. 세션 진입 때 정한 범위를 플레이 중 유지하고, 싱코페이션의 노트별 추가 범위로 바꾸지 않는다.
- 좁은 창이나 매우 넓은 범위에서는 판이 화면 안에 들도록 배율만 줄인다.

타격 막대:

- 실제 입력마다 signedError 위치(왼쪽 빠름·오른쪽 늦음)에 세로 막대를 찍는다. 범위를 넘으면 끝점에 둔다.
- 색은 그 입력의 판정 색, POOR는 `WrongInputColor`다.
- 100 ms 동안 나타나고 이어서 5초 동안 사라진다. 막대는 겹쳐 쌓이고 새 막대가 위다.
- 살아 있는 막대가 50개일 때 새 타격이 오면 가장 오래된 막대를 100 ms에 걸쳐 지운다.
- 시간은 플레이 표시 시간이다. 일시정지 중에는 멈추고, Retry·Rewind·재개 이동처럼 표시를 다시 시작할 때
  (`GameplayFeedback`의 `GameplayVisualReset`)와 종료 때 모두 지운다.
- 막대를 만들지 않는 것: 범위 밖 입력(백색 키빔만), 정확도 없는 Roll/count tick, 키 해제, 자동 MISS(입력 시각 없음, MISS 글자만).

평균 오차:

- **지금 그려진 타격 막대**의 signedError 산술 평균이다. 판정을 받은 타격과 POOR 막대가 모두 들고, 사라진 막대와
  50개 제한으로 밀려 지워지는 막대는 빠진다. 결과 화면 Mean(시도 전체의 판정 타격 평균)과 표본이 다르다.
- 막대가 없으면 `Gameplay.averageErrorEmpty`(`—`)다.
- 0.1 ms 단위로 반올림한 숫자(늦음 `+`, 빠름 `−`(U+2212), 0은 부호 없음)와 단위(`Gameplay.averageErrorUnit`)다.

판정 글자([판정 글자 그림](../Assets.md#판정-글자-그림)):

- MAX/PERFECT/GREAT/GOOD/BAD/MISS/POOR 7종과 복귀용 `Judgements.Recovery.<등급>` 4종(GOOD~MAX, 글자 아래가 보라)이다.
- 판정원 바로 위(Highlight 고리 바깥)에 바로 서서 뜬다. 최근 판정 하나를 200 ms 선형 페이드로 보이고 reset·되감기·종료 때 숨긴다.
- 어느 글자가 뜨는지는 [BAD 복귀 표](Rules.md#bad-복귀-판정)다. POOR 조건은 적색 키빔과 같은 `IsPoor`다.
- 한 입력에서 이전 노트의 MISS와 다음 노트의 성공이 함께 오면 실제 입력 응답이 우선이다.

롱노트 완료 글자:

- 롤·큰 롤·틱롤·큰 틱롤·풍선·뎅뎅·버즈는 끝날 때 처리 비율에 맞는 판정 글자를 같은 200 ms 수명으로 보인다.
- 처리 비율은 노트 정확도(`NoteAccuracy::ScoreRate`)다. 100% MAX, 99% 이상 PERFECT, 90% 이상 GREAT, 그 밖은 GOOD.
  타이밍 점수의 경계([Rules](Rules.md#판정과-점수))와 별개인 값이다(`CompletionBands`).
- MISS: 타격·틱을 하나도 처리하지 못함, 또는 헤드는 쳤지만 몸통 틱을 하나도 처리하지 못한 Buzz(`NoteAccuracy::CompletionGrade`).
- OK 글자 그림은 없다(결과의 OK 수는 [Results](Results.md)). 다른 노트의 실제 입력 판정이 동시에 있으면 입력이 우선이다.

틱 마커:

- 규칙의 `ProcessedTickCount`를 받아 처리된 prefix를 그리지 않는다. 수용·실패 틱 모두 숨기고, 조기 입력으로 처리된
  미래 틱도 즉시 숨긴다. 시각만으로 처리 여부를 추정하지 않는다.
- 표시 틱은 규칙과 같은 시간순으로 정렬한다(음수 delay나 같은 시각의 틱이 있어도 처리 인덱스가 맞음).
- 헤드 기준 틱 간격에 맞는 유효한 테일도 같은 마커로 보이고 처리 뒤 숨긴다. Reset은 처리 개수를 0으로 돌린다.

## 표시 객체의 생성과 재사용

- 스킨 이미지는 세션 진입 때 등록한다. 노트 출현 때 이미지 경로를 다시 찾거나 파일을 읽지 않는다.
- 노트의 표시 노드는 화면 snapshot에 처음 들 때 만든다. 화면 구간과 완료 연출을 벗어난 노드 subtree는 지운다.
  되돌아 탐색하면 같은 모델 ID와 등록된 이미지로 다시 만든다.
- 롱노트 tick과 마디선은 보이는 구간만 찾아 표시 객체를 재사용한다(tick 시각 배열과 판정 규칙은 그대로).
- 화면에서 겹치는 틱은 `ScreenMarkThinning`으로 솎는다([PERF-01.2](../../Design/Decisions.md#perf-01-밀집-틱의-표시와-소리)).
  노트 시각으로부터의 레인 거리를 화면 픽셀로 바꿔 2px 띠로 나누고, 띠마다 처음 보이는 틱 하나만 그린다.
  띠의 기준이 노트에 고정되어 스크롤 중에도 같은 틱이 뽑힌다. 기준은 화면 거리뿐이며 노트 종류·모드를 보지 않는다.
  검증: `ScreenMarkThinningTests`.
