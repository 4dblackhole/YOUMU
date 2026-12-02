# 설계 결정

[설계 기준](Principles.md)의 판단 순서·상태·변경 규칙을 따릅니다. ID는 문서를 정리하거나
코드를 재배치해도 보존합니다. 아래의 구현 여부와 미정점을 하나의 상태로 합치지 않습니다.
수치·예시는 별도 표기가 없으면 현재 계약의 회귀 사례이며 새 기능 제안이 아닙니다.
검증 항목은 확인할 기존 검사 위치입니다. 문서 작성만으로 그 검사를 새로 실행했다는 뜻은 아닙니다.

## ID-01 제품과 이름

근거: 사용자 확정. 구현: 구현.

- 엔진은 PhantomCore, Client/프로젝트 식별자는 YOUMU입니다.
- 표시 이름과 EXE 이름의 원본은 `Client/Texts/GameIdentity.props`의 GameDisplayName입니다.
  현재 표시는 `Y's Orchestral Unison: Melodic Ultimatum`, EXE는 콜론을 치환한
  `Y's Orchestral Unison - Melodic Ultimatum.exe`입니다.
- YOUMU 제품/도메인 타입은 전역 이름을 사용합니다. 엔진 공개 이름은 `PhantomCore`에 둡니다.
  Client 헤더는 `PhantomCore::`를 명시하고 구현 파일은 include 뒤에서만
  `using namespace PhantomCore;`를 사용할 수 있습니다(사용자 D9 확정).
  내부 링크·충돌 방지 UI 상수·외부 라이브러리의 이름 범위는 허용합니다.
  이전 이름을 유지하는 호환 별칭/전달 헤더를 복원하지 않습니다.

상세: [TextManagement](../Features/TextManagement.md#게임-이름-변경). 검증: 빌드·네 smoke와 CheckArchitecture.

## ARC-01 구조와 소유권

근거: 프로젝트 계약. 구현: 구현.

- 저장소/도메인 경계는 [전체 구조](../Architecture/Overview.md#영역별-책임과-경계)를 따릅니다. 엔진 변경은 독립 저장소,
  Client는 단일 공개 SDK를 사용합니다. 노트·포맷·분석에 UI/엔진 역의존성을 넣지 않습니다.
- Scene은 수명/조립/전환, Controller는 세션/시계/오디오, Presenter는 Canvas/노드를 소유합니다.
  Controller의 오디오 등록·준비·메트로놈은 GameplayAudioSession, Presenter의 노트 표시는
  GameplayNoteView처럼 자기 상태를 가진 객체에 맡깁니다.
  gameplay Scene은 DestroyOnExit이며, 진입은 값 snapshot, 종료는 결과 데이터만 전달합니다.
- 노트는 INote/INoteRule/INoteSoundPolicy의 계약과 의미 이벤트로 확장합니다.
  새 모드는 IPlayGameMode, 에디터 모드는 IEditorMode와 별도 IEditorDocument를 사용합니다.
  모드 생성·지원 여부는 PlayGameModeFactory의 등록 표, 키 정책은 ModeInputLayout, Client의
  효과음 파일·키 편집 형태·바인딩 문구는 ModePresentation 데이터로 등록합니다. 공통 코드는
  이 등록 지점과 에디터·결과 화면 factory 밖에서 모드 이름으로 분기하지 않습니다.
  절차는 [AddingGameMode](../Contributing/AddingGameMode.md)입니다.
- 기능별 파일/물리 폴더/필터를 맞추며 큰 클래스의 함수만 여러 cpp로 옮기는 것을 책임 분리로
  간주하지 않습니다. 기존 소유권을 바꾸는 리팩터링은 별도의 설계 변경입니다.

상세: [ExecutionFlow](../Architecture/ExecutionFlow.md), [ChangeImpactMap](../Contributing/ChangeImpactMap.md).
검증: CheckArchitecture, SceneStateTests와 관련 Scene 회귀.

## TIME-01 시간과 입력

근거: 프로젝트 계약. 구현: 구현.

- 활성 세션당 RhythmTimer 하나로 QPC ↔ 차트 정수 us ↔ DSP 시각을 연결합니다.
  입력 판정은 Raw Input timestamp와 순서를 사용하고 렌더 시각/프레임 delta로 대체하지 않습니다.
- 입력 시각 이전 틱은 입력 직전 물리 상태로, 입력과 같은 시각의 틱은 전이 후 상태로 처리합니다.
  최종 프레임 snapshot을 과거 입력 상태로 그대로 사용하지 않습니다.
- 같은 action에 여러 물리 키가 있으면 마지막 키를 놓을 때 유지가 해제됩니다.
  수락되지 않은 mapped 입력도 물리 상태와 입력 기록에는 반영합니다.
- 모드의 각 행동은 한 레인으로 전달되며, 여러 행동은 한 레인을 공유할 수 있습니다.
  세션 준비에서 레인 번호를 검증합니다. 라이브 입력과 되감기는 레인 선택을 공유하고
  각 경로의 기존 물리 상태 반영 순서를 따릅니다. [모드 입력 계약](../Contributing/AddingGameMode.md#세션과-입력)
- 음악/미래 cue는 DSP로 예약하고, 입력 히트사운드는 판정 후 즉시 재생합니다.
  Pause/seek 후에는 새 DSP 기준을 잡습니다. BPM/박자/효과 시각은 로딩 시 컴파일합니다.
- DSP 기준점과 그 기준으로 읽는 재생 위치는 같은 clock snapshot 추정값을 쓰고,
  예약 시각을 mixer가 지났는지는 날 DSP clock과 비교합니다. [시계 구분](../Features/Gameplay/Rules.md#한-개의-타이머)

- 개별 오프셋(사용자 지시 2026-11-21, osu!와 같음): 패턴마다 저장하고 글로벌 오프셋에 더해 컴파일합니다. 첫 노트 시각 전에만
  `+`/`-`로 5 ms(Alt 1 ms, Shift 20 ms)씩 바꾸며, 재생 중인 음악은 건드리지 않고 차트 시계만 옮깁니다.

상세: [Rules](../Features/Gameplay/Rules.md#한-개의-타이머), [Audio](../Features/Gameplay/Audio.md).
검증: InputOrderingTests, PlayPauseTests, GameplayPauseTests와 전체 노트 replay.

## FMT-01 파일 형식과 편집 원본

근거: 프로젝트 계약. 구현: 구현.

- YMM은 음악 정보, YMP는 플레이 노트/타이밍, YME는 이펙트/히트사운드 표를 소유합니다.
  YMP의 Effect file과 각 상대경로 기준을 유지하며 효과 명령을 YMP에 섞지 않습니다.
- Songs는 곡 폴더 단위입니다(사용자 확정). `Songs/<곡 폴더>/Music`에 YMM 하나와 음원,
  `Chart/<차트 세트>`에 YMP/YME, `BG`에 배경을 둡니다. YMP는 YMM을 가리키는 항목을 갖지 않고
  자기가 놓인 곡 폴더의 `Music`에서 YMM을 찾으며, Songs 전체를 검색해 연결하지 않습니다.
  `BG:`는 그 곡 폴더의 `BG` 기준입니다. 예전 `Songs/Music`·`Songs/Patterns`·`Songs/BG` 배치는 읽지 않습니다.
- 음원(배경소리)은 선택 항목입니다(사용자 결정 2026-12-03, 음원이 없는 곡을 목록에서 빼던 계약을 대체).
  - YMM은 곡 정보만 나타내며, 음원이 없어도 플레이하고 편집할 수 있습니다.
  - 배경소리는 timer 0에서 재생하고, 일시정지해도 현재 재생 위치를 기억하는 히트사운드의 한 종류로 다룹니다.
  - 곡 길이는 timer 0부터 마지막 노트까지입니다. 플레이가 끝나는 때(마지막 노트 뒤 3초)는 바꾸지 않습니다.
  - 배경소리가 없으면 에디터 슬라이더는 마지막 노트가 있는 마디의 다음 마디에서 끝나고, 그리드는 마지막 노트의 마디 뒤로
    적어도 4마디까지 갈 수 있어야 합니다.
  - 노트 없이 울리는 자동 소리와 BMS 읽기는 넣지 않습니다(보류).
- 저장소의 Songs 폴더는 `Client/Assets/Songs` 하나입니다(사용자 확정). 내장 AngelDream도 그 안에서 Git이
  추적하며 빌드는 곡을 복사하지 않습니다. 그 음원(MP3)은 배포하지 않으므로 저장소와 데모에 넣지 않습니다(사용자 결정 2026-12-03). 다른 곡 폴더는 `.gitignore`로 제외합니다. 검사도 이 폴더를
  읽으므로 개발 PC에서는 사용자 곡까지 함께 검증합니다.
- 곡·YMM·YMP·YME 파일에 해시나 곡 ID를 적지 않습니다(사용자 확정). 폴더 이름은 뜻을 해석하지 않는
  관례이며 YMM은 `<첫 아티스트> - <첫 곡명>`, 차트 세트는 `<첫 제작자> - <난이도명>`으로 만듭니다.
  osu! 가져오기는 YMM·음원 이름에 로마자 표시 규칙의 곡명(`Title`), YMP·YME 이름에 `Title [난이도명]`을 씁니다
  (사용자 결정 2026-11-23). 긴 경로는 켜지 않고 경로가 Windows 한계를 넘을 이름은 줄여 끝에 `...`를 붙입니다(사용자 결정).
- osu! 가져오기가 새로 만드는 곡 폴더의 이름은 로마자 곡명의 앞 4자에 음원 파일 바이트의 SHA-256 64자리를 바로 이어 붙인
  것입니다(사용자 결정 2026-12-03, 해시 64자리만 쓰던 2026-11-23 결정을 대체. 그 결정은 `Artist - Title` 곡 폴더 이름을
  대체한 것). 이름이 이 규칙에 맞지 않는 곡 폴더도 그 안의 YMM·YMP·YME를 똑같이 읽습니다(사용자 확인 요청 2026-12-03). 전부터 있던 곡 폴더(사용자 곡, 내장 AngelDream)는 이름을 바꾸지 않고 계속 읽고,
  곡 선택에는 구분 표시를 두지 않습니다. 설계·단계·남는 한계는 [음원 식별](AudioIdentity.md)에 있습니다.
- YMM의 곡명·아티스트, YMP의 난이도명·제작자 묶음은 맨 윗줄에 로마자 전용 줄을 둡니다(사용자 확정:
  `Romanized Music Name`·`Romanized Artist`·`Romanized Pattern Name`·`Romanized Pattern Maker`).
  옵션에서 로마자 표시와 첫 표기 표시를 고르며, 로마자 줄이 비어 있으면 이미 로마자인 표기가 대신합니다
  (사용자 확정). 그래서 첫 표기가 이미 로마자인 곳은 줄을 비워 둡니다. 규칙은 [YMM](../Formats/Ymm.md#로마자-줄과-표시)에 있습니다.
- 원본 마디/박자는 정확한 유리수와 안정 ID로 보존하고 실행용 시간/구간/스크롤은 파생 데이터입니다.
  음수 delay로 무효화된 구간도 원본을 삭제하거나 끝점을 잘린 경계로 옮기지 않습니다.
- 파서·직접 DTO·편집 저장은 같은 의미 검증을 사용합니다. 실패한 수정/저장은 원본과 이력을 보존합니다.
- 원본 Version, 목록 parser revision, 캐시 schema, 기록 DB schema는 별도 계약입니다.
  문법/기본값/진단/목록 해석 변경은 parser revision, 캐시 배치 변경은 cache schema를 갱신합니다.

상세: [채보 형식](../Formats/README.md), [Timing](../Formats/Timing.md), [ResourceLoading](../Features/ResourceLoading.md),
[곡 폴더 배치](../Features/Assets.md#곡-폴더-배치).
검증: ChartParserTests, YmeEffectsTests, ChartReviewRegressionTests, SongCatalogTests(TestSongLayout 포함).

## LOAD-01 로딩과 캐시

근거: 사용자 확정 + 프로젝트 계약. 구현: 구현.

- 곡/패턴 목록과 실제 플레이 세션 구성은 worker에서 수행해 게임 Update를 막지 않습니다.
  목록은 메타데이터/노트 수/진단만 보관하고 실제 세션은 현재 원본으로 검증합니다.
- worker는 경로/데이터를 소유합니다. Scene/노드/엔진 observer를 캡처하지 않으며 최신 선택/루트의
  결과만 게시합니다. GPU/Canvas 등록은 Scene 스레드, 종료 시 작업 정리는 별도 수명 경계입니다.
- 첫 입력음 준비 전에 플레이 화면을 노출하지 않습니다. 샘플·음악·이미지 준비와 실제 Gameplay
  진입을 기다립니다. 준비 실패는 오류/Pause/Retry로 전달하며 시간만 먼저 진행하지 않습니다.
- 로딩 BG는 전체 플레이 자원 준비보다 먼저 시작합니다. 선곡에서 등록한 BG는 로딩 씬
  초기화 중 동일 handle을 연결해 첫 로딩 프레임부터 표시하며, 미등록 BG는 비동기로 준비합니다.
- 목록 디스크 캐시는 원본에서 재생성합니다. 영속 기록 DB는 같은 방식으로 삭제하지 않습니다.
- 곡 목록은 검증이 끝난 곡·패턴을 탐색 중 바로 추가하며 첫 로딩 전용 문구는 두지 않습니다.
  첫 탐색 중 곡이 아직 없거나 패턴이 추가되지 않은 곡은 `NO DIFFICULTIES`로 표시합니다.
  읽힌 패턴은 전체 탐색 중에도 선택·플레이/편집기 진입을 허용하고 나머지 탐색은 계속합니다.
  새 난이도 생성·가져오기는 전체 탐색 후 허용합니다. 최신 루트만 게시하고 부분/최종 갱신은
  선택 경로·검색·필터를 보존합니다. 로딩은 단계 사이에서 협력 취소하며(예외 없이, 취소된 결과는 버림) UI에서 join하지 않습니다.

상세: [ResourceLoading](../Features/ResourceLoading.md), [Audio](../Features/Gameplay/Audio.md).
검증: SongCatalogTests, MusicSelectViewTests, GameplayPauseTests의 cold-start/실패/Retry.

## CONV-01 변환과 검증

근거: 사용자 확정. 구현: 구현.

- 변환기는 파일 포맷과 Taiko 노트 계약만으로 동작해야 합니다. Client 전체·Scene·엔진·
  실제 플레이 세션을 변환기의 의존성으로 추가하지 않습니다. 구현은 기존 전용 채팅/독립 저장소가 담당합니다.
- 변환기는 `.osu` 하나를 같은 이름의 YMM·YMP·YME 세 파일로 바꾸는 일만 합니다(사용자 확정). `.osu` 옆이나
  지정한 폴더에 쓰고 기존 파일은 덮어쓰지 않으며, 음원·배경은 열지도 복사하지도 않고 `SongLayout`을 쓰지 않습니다.
- Client의 입력은 osu! 곡 폴더입니다(사용자 확정). 변환은 임시 폴더에서 하고, 가져올 난이도는 목록 창에서
  사용자가 고르며, 고른 것만 이름을 바꿔 Songs의 곡 폴더에 배치합니다. 음원·배경 복사, 같은 음원 재사용,
  Songs 잠금, 게시·되돌리기는 Client(`OsuSongPlacement`)가 맡습니다.
- 변환기는 직접 고칠 수 있는 외부 라이브러리처럼 다룹니다(사용자 확정): 독립 저장소로 두되 Client 솔루션이
  함께 빌드하고 EXE를 게임 옆에 복사합니다.
- 변환기는 입력/시간 계산·직렬화 왕복·참조 경로의 안전성을, Client OsuImportValidation은 변환 결과의
  참조·노트 행/원본 객체 수·모드 세션 생성·누락 여부를 Songs에 배치하기 전에 검증합니다.
- BPM 15 미만 구간은 BPM을 바꾸지 않고 노트 속도와 마디선을 원본에 맞추며, 원본과 다르게 변환되었을 수 있다는 알림창을 띄웁니다
  (사용자 결정 2026-12-03: "BPM15미만은 BPM변경을 적용하지않고 노트속도, 마디 등을 해당속도에 맞도록 변경하고 원본과 다르게 변환되었을 수
  있다는 알림창을 띄우도록", "태고의 경우 개별노트속도가 변경되어야하고 추후에 추가될 건반게임모드의 경우 스크롤속도가 변경되어야합니다").
  정확히 15는 BPM으로 적습니다. [OsuImport](../Features/OsuImport.md#bpm-15-미만-구간).
- BPM·스크롤 속도·볼륨은 유효숫자 12자리로 반올림합니다(사용자 결정 2026-12-03, 15자리를 대체).
- osu! 100/OK 폭과 YOUMU GOOD 폭을 맞추되 JudgeLevel은 0.01 정밀도를 유지하고 가장 가까운 값을
  선택합니다. 이 정밀도 때문에 생기는 오차를 없애려고 포맷 정밀도를 임의로 바꾸지 않습니다.
- 배경은 Client가 가져온 곡 폴더의 `BG`로 복사해 선곡/로딩/플레이에서 사용합니다. 기존/공유 파일의 충돌은 보존합니다.
  배치 결과는 [FMT-01](#fmt-01-파일-형식과-편집-원본)의 곡 폴더 배치를 따릅니다.
  +25ms 보정·격자·BG 좌표·지원 범위는 변환 문서의 현재 계약을 따릅니다.
- 같은 음원(바이트 동일)은 폴더 이름과 관계없이 그 곡 폴더에 합류하고, 새 음원은 `Songs/<Title 앞 4자><음원 SHA-256>`에 놓습니다.
  제목·아티스트가 같아도 음원이 다르면 다른 곡 폴더이므로 거절하지 않습니다(사용자 결정 2026-11-23, 같은 이름 폴더의
  다른 음원을 거절하던 이전 계약을 대체). 경로는 파일 이름의 `Title`(그다음 난이도명)을 줄여 폴더 247자·파일 259자 안에 맞추고,
  줄여도 넘으면(긴 Songs 경로, 긴 차트 세트 폴더·배경 이름) 그 난이도만 배치 전에 거절합니다.
  [음원 식별](AudioIdentity.md#가져오기).

상세: [osu! 가져오기](../Features/OsuImport.md), [EditorSongSelect](../Features/EditorSongSelect.md).
검증: 변환기 단위/CLI + Client OsuImportValidationTests(결과 검사·배치·잠금·되돌리기)/MusicSelectViewTests(실제 변환기 프로세스·난이도 목록).

## GAME-01 RPG 포커스

근거: 사용자 확정, RPG의 NoteUpdateTaikoMode/MoveTargetNote. 구현: 구현.

사용자 정정은 “입력이 있든 없든” 앞 노트가 LATE BAD이고 다음 노트가 GOOD 범위에
도달하면 앞 노트를 바로 MISS 처리한다는 것입니다. 입력이 있어야 전환한다는 해석으로 되돌리지 않습니다.

RPG 참조 위치는 Client 루트 기준 형제 경로 `../RPG/RPG/GameScene/PlayScene.cpp`입니다.
NoteUpdateTaikoMode는 키 검사 전에 MoveTargetNote(..., Good)를 호출합니다.
YOUMU의 적용 코드는 [Lane](../../YOUMU.Rhythm/Lane/Lane.cpp)의 ResolveFocus/GoodFocusIndex이며,
적용 근거 커밋은 [6786b9c](https://github.com/4dblackhole/YOUMU/commit/6786b9c416389a03c3bc5785fe12034a755b99f4)입니다.

- 시간순 첫 미처리 노트에 우선권을 줍니다. 현재 타이밍 노트가 LATE BAD이고 뒤에 GOOD 이상
  후보가 있으면 **입력 없이도** 그 첫 후보로 이동하고 건너뛴 미처리 노트를 MISS로 확정합니다.
- 후보 선택은 입력 유무/색과 독립적입니다. 입력이 들어오면 이미 선택한 노트가 그 색을 판정합니다.
- GOOD 후보가 없으면 현재 노트를 전체 판정 범위까지 유지합니다. 범위 끝은 포함하며,
  그 다음 us에 만료합니다. 확정 MISS는 반복하지 않습니다. EARLY BAD는 시도만 보고 포커스를 유지합니다.
  포커스만 유지할 뿐 그 노트는 BAD로 처리합니다([GAME-05](#game-05-bad-복귀-판정)).
- 성공 입력 하나는 노트 하나에만 전달합니다. 앞 MISS + 다음 HIT는 배드말림 방지의 정상 조합이며
  두 노트에 성공 입력을 중복 적용하는 동작과 구분합니다.
- 진행 중 롱노트 몸통/확정 헤드는 고유 테일·틱 규칙을 따릅니다. 후보의 실제 GOOD 프로필과
  Syncopation 확장을 사용합니다. 동일한 포커스 갱신을 일반 Update와 timestamp 입력에 적용합니다.

레벨 50, 일반 노트의 GOOD ±54.5ms/BAD ±90ms를 사용한 필수 사례:

| 앞/뒤 노트 시각 | 현재 시각·입력 | 결과 |
| --- | --- | --- |
| 0 / 100ms | 60ms, 입력 없음 | 앞 LATE BAD → MISS, 뒤 GOOD → 포커스만 이동, HIT 없음 |
| 0 / 100ms | 60ms, 뒤 노트에 맞는 키 | 앞 MISS + 뒤 HIT 하나 |
| 동 0 / 캇 100ms | 60ms, 동 입력 | 앞 MISS, 캇에 포커스, 그 입력은 캇에서 거부 |
| 0 / 200ms | 60ms, 입력 없음 | 뒤가 GOOD 후보가 아니므로 앞 노트 유지 |
| 0 / 200ms | 90ms / 90.001ms | 후보가 없다면 앞 유지 / 앞 MISS |
| 0 / 0ms | 0ms, 입력 하나 | 안정 순서의 첫 노트만 HIT, 다음은 별도 입력 대기 |

상세: [Rules](../Features/Gameplay/Rules.md#lane과-배드말림-방지).
검증: [TestLaneFocusRules](../../Tests/Rhythm/Submodules/RhythmCoreTests.cpp),
[TestExpiredInputOrdering](../../Tests/Rhythm/Submodules/InputOrderingTests.cpp),
[GameplayPauseTests.CheckAutomaticFocus](../../Tests/Presentation/GameplayPauseTests.cpp).

## GAME-02 판정과 정확도

근거: RPG 판정 기준 + 프로젝트 계약. 구현: 구현.

- JudgeLevel은 1.00~100.00/0.01 단위이며 기본 50입니다. 범위는 50/L 배율을 적용합니다.
  레벨 50의 반범위는 MAX 4.5, PERFECT 9.5, GREAT 23.5, GOOD 54.5, BAD 90ms입니다.
- 타이밍 점수는 판정 경계 사이를 보간합니다. 정확도는 0.000001%p 정수 단위이며
  입력/논리 노트/평균의 소수점 6자리 아래는 버립니다.
- 각 유효 논리 노트는 동일 가중치 1입니다. 큰/보라 노트는 두 입력을 각 1/2로 평균하고(한쪽을 놓치면 아래처럼 MISS·0),
  연타는 min(인정 입력/목표 입력, 1), 틱형은 성공 틱/전체 틱을 사용합니다.
- Buzz는 헤드 점수 1/2 + 몸통 성공률 1/2이며 몸통 틱이 없으면 헤드만 사용합니다.
  HUD는 확정된 노트 평균, 최종 결과는 미처리 0점을 포함한 전체 노트 평균입니다.
- 정확도 없는 연타 입력에 가상의 타이밍 등급/오차 표본을 만들지 않습니다.
- 큰 노트(BigDon/BigKat/Purple)는 판정 개수를 노트당 하나만 셉니다(사용자 결정: "큰노트의 판정카운트도 하나만 오르도록 해주세요
  두 입력의 평균정확도에 해당하는 판정을 올려주시고 POOR/BAD가 발생한 경우 평균정확도계산은 필요없고 해당 POOr/BAD카운트마
  올리면됩니다"). 두 타격의 평균 점수가 그 노트 판정 프로필의 경계 점수로 닿는 등급(`AccuracyRange::GradeForScore`)을 셉니다.
  평균은 정확도 점수의 평균이며 부호 있는 시간 오차의 평균이 아닙니다(-20 ms와 +20 ms가 0으로 상쇄되어 MAX가 되면 안 되고,
  노트 정확도와 같은 값). BAD가 있으면 BAD 하나, POOR가 있으면 POOR 하나만 셉니다. 한 노트에 둘 다 있으면 먼저 판정된 쪽 하나입니다
  (사용자 결정: "POOR/BAD중 먼저 판정된 쪽으로 해주세요"). early BAD 뒤 POOR는 BAD, POOR 뒤의 BAD 범위 누름은 세지 않으므로 POOR입니다.
  Retire도 같습니다. 다만 early BAD만 있고 그 뒤에 아무것도 없는 큰 노트는 일반 노트처럼 MISS입니다.
  일반 노트도 같은 기준입니다([GAME-03](#game-03-poor)).
  보라 노트는 큰 노트의 한 종류입니다(사용자 결정: "보라노트는 큰노트의 일종인거로해주세요").
  한쪽만 치고 다른 쪽을 놓친 큰 노트는 MISS입니다(사용자 결정: "해당 노트를 MISS처리한거로 해주세요 정확는 0 HP도 MISS감소"):
  MISS 하나, 노트 정확도 0, HP는 MISS만큼 감소. 점수·HP·콤보는 노트가 끝날 때 한 번만 반영하므로 먼저 친 쪽이 미리 얻은 것은
  없습니다. 친 쪽의 판정 글자와 타이밍 표본은 남습니다. Retire로 끝난 큰 노트도 MISS 하나입니다.
  판정 글자·타이밍 표본은 타격마다, 콤보는 노트마다 지금처럼 다룹니다.

상세: [Rules](../Features/Gameplay/Rules.md#노트별-정확도와-세션-집계), [Results](../Features/Gameplay/Results.md).
검증: RhythmCoreTests, AccuracyTests, PlayResultTests.

## GAME-03 POOR

근거: 사용자 확정. 구현: 정확도·HP 구현.

- BAD와 POOR는 둘 다 잘못된 노트 처리입니다. BAD는 타이밍이 맞지 않은 처리(맞는 동작이 BAD 범위에 들어옴, early BAD·늦은 BAD),
  POOR는 동작이 맞지 않은 처리(판정 범위 안에서 다른 색, 보라 노트에 같은 색 두 번, 큰 노트를 같은 키로 두 번 등)입니다
  (사용자 결정: "BAD는 타이밍이 맞지않은 처리, POOR은 동작이 맞지않은 처리를 의미하도록 해주세요").
  타이밍을 판정하지 않는 노트(롤·풍선·뎅뎅·틱롤, 머리를 친 뒤의 Buzz)는 머리 앞 누름을 BAD로도 POOR로도 처리하지 않습니다.
  큰 노트·보라 노트는 일반 노트처럼 BAD 범위 끝까지 기다립니다(만료 시각 = 노트 시각 + BAD 반폭, 예전에는 GOOD 반폭). 늦은 BAD 구간에서
  바로 뒤 노트가 GOOD 범위 안이면 포커스가 그 노트로 넘어가는 것도 일반 노트와 같습니다(사용자 결정: "큰노트도 동일하게 일반노트처럼 처리").
  큰 노트·보라·Buzz 머리(GOOD 이상만 받는 노트)를 늦은 BAD 범위에서 친 맞는 색은 타격으로 받지는 않지만 early BAD처럼 기록합니다.
  노트는 그때부터 BAD이며 놓쳐도 MISS가 아니라 BAD 하나로 끝납니다(사용자 결정: 세 가지 안 가운데 "1입니다"). 정확도 0, 콤보 0,
  HP 감소는 early BAD와 같습니다. 그 뒤의 POOR는 세지 않습니다(먼저 판정된 쪽).
- POOR는 거부 이벤트이며 즉시 노트를 소비하지 않습니다. 이후 올바른 입력을 기다려
  배드말림을 방지하되, 일반/큰/보라 노트의 최종 정확도는 전체 0입니다.
- 큰 노트는 개별 입력의 기본 가중치가 1/2이어도 POOR 패널티는 **노트 전체 0**입니다.
  POOR 뒤 두 타격 모두 MAX여도 최종 0입니다. RPG의 기존 1/2 패널티를 복사하지 않습니다.
- Buzz 헤드 POOR는 헤드만 0입니다. 몸통을 모두 성공하면 최종 50%입니다.
- POOR는 Good 이내에서 거부된 Press와, BAD 범위(노트 앞·뒤) 안에서 다른 색 키를 누른 입력입니다(사용자 결정:
  "다른색 키를 쳤으면 POOR입니다 early BAD가 아닙니다", early·늦은 BAD 구간 모두 POOR). 다른 색 누름은 early BAD가 아닙니다.
- 키 해제(InputEdge::Released)·판정 범위 밖 입력을 이 패널티로 취급하지 않습니다.
  이 키 해제는 Release 빌드라는 뜻이 아니며 판정 규칙은 Debug/Release 공통입니다.
- HP 설계에서는 POOR 발생 즉시 감소하지 않고 대상 판정이 확정될 때 감소를 반영합니다.
- POOR는 BAD의 한 종류이며 POOR가 된 노트의 결과는 POOR 하나입니다(사용자 결정: "POOR는 BAD의 아종인것으로 해주세요").
  - 다른 색을 연타해도 POOR 개수는 노트당 1이고, 적색 키빔과 POOR 글자는 누를 때마다 보입니다(사용자 결정).
  - POOR가 된 노트는 GOOD 이상으로만 처리됩니다(POOR 복귀). BAD 범위의 맞는 색 누름은 BAD를 세지 않고 노트는 계속 기다립니다(사용자 결정).
  - POOR 복귀는 등급 글자(보라)를 보이지만 더 세지 않습니다. 정확도 0, HP 감소, 콤보 0은 BAD 복귀와 같습니다.
  - POOR 뒤 놓치면 MISS가 아니라 POOR입니다(사용자 결정: "POOR를 치고 그대로 놓칠경우 MISS가 아니라 POOR로 하겠습니다").
  - 일반·큰·보라 노트 하나에 POOR와 BAD가 둘 다 있으면 먼저 판정된 쪽 하나만 셉니다(사용자 결정: 큰 노트에 "POOR/BAD중 먼저 판정된
    쪽으로 해주세요", 일반 노트도 같은 기준으로 바꾸는지에 "1입니다"). early BAD 뒤 POOR는 BAD 하나입니다. 그 POOR는 글자와 적색 키빔만
    보이고 세지 않으며, 노트가 끝나거나 Retire될 때 BAD를 셉니다. POOR가 먼저면 위대로 POOR 하나입니다. early BAD만 있고 Retire되면 MISS입니다.
    Buzz 머리도 같은 기준입니다(사용자 결정: Buzz 머리도 먼저 판정된 쪽으로 바꾸는지에 "1입니다"). 머리의 early BAD 뒤 POOR는 BAD 하나이고,
    그 BAD는 머리를 복귀 타격으로 받을 때가 아니라 Buzz가 끝나거나 Retire될 때 셉니다.
  - POOR는 그 순간 콤보를 바꾸지 않고 노트가 끝날 때 0이 됩니다.

상세: [Rules](../Features/Gameplay/Rules.md), [HP 설계](../Formats/Ymp.md#hp-게이지).
검증: [TestPoorSingleNoteAccuracy·TestPoorLargeNoteAccuracy·TestBuzzTickColorFocus](../../Tests/Rhythm/Submodules/AccuracyTests.cpp).

## GAME-04 Buzz와 틱

근거: 사용자 확정. 구현: 정확도/틱·HP 구현.

- 정상 처리한 헤드는 확정됩니다. 이후 입력은 몸통 틱을 대상으로 하며 헤드의 판정·POOR·
  정확도를 다시 바꾸지 않습니다. 반대 색을 유지하는 각 틱은 TickRejected로 확정하며 처리하지 못한 틱일 뿐입니다
  (사용자 결정: POOR 글자·개수·즉시 콤보 초기화 없음).
- 헤드가 BAD·POOR(복귀 포함)이면 헤드 점수만 0이고 BAD 1(POOR면 POOR 1)·HP 감소·콤보 0입니다. 헤드는 GOOD 이상이지만 몸통 틱을
  하나도 처리하지 못하면 헤드 점수는 남기고 MISS·HP 감소·콤보 0입니다(사용자 결정). 콤보는 Buzz 하나당 1이며 Buzz 처리가
  끝났을 때 계산합니다.
- 헤드 MAX, 몸통 9틱 중 1~3 성공·4~6 실패·7~9 성공이면
  정확도와 설계상 HP 회복률은 모두 `0.5*1 + 0.5*(6/9) = 83.333333…%`입니다.
- 잘못된 색을 놓고 올바른 색을 유지하면 이후 틱은 다시 성공할 수 있습니다.
  실패 틱 때문에 헤드·이전 성공 틱·몸통 전체를 0으로 만들지 않습니다.
- TickRoll/Buzz는 헤드 기준 유리수 격자를 사용하고 정확히 정렬된 유효 테일 틱을 포함합니다.
- TickRoll은 마지막 틱이 처리되거나 그 GOOD 범위(판정 폭 설정을 따름)가 끝나기 전에는 끝나지 않습니다(사용자 결정:
  "맨마지막 틱의 포커스가 끝나기 전 혹은 처리되기 전에 틱롤노트의 처리가 종료되면 안됩니다"). 범위 값은 그 노트의
  `AccuracyRange`에서 읽으며 상수로 두지 않습니다(사용자 지시).
- TickRoll은 틱을 칠 수 있는 동안에만 포커스를 쥡니다. 모든 틱이 정해지면 테일 전이라도 끝나고 다음 노트가 포커스를 받습니다
  (사용자 결정: "틱 바로뒤에 노트가 있더라도 여전히 키를 눌러서 틱을 처리가능한 상태에 있다면 틱에 포커스를 유지해야합니다").
  화면에는 테일까지 그립니다.
  Buzz 헤드는 몸통 틱에 중복 포함하지 않습니다. Buzz 틱과 같은 시각에 필요한 색의
  마지막 유지 키를 놓으면 그 틱은 실패합니다. 보조 키가 남아 있는 경우는 TIME-01을 따릅니다.
- 정상 진행에서 확정 틱을 소급 변경하지 않습니다. 명시적 Rewind의 이력 복원은 별도 계약입니다.

상세: [Rules](../Features/Gameplay/Rules.md), [Timing](../Formats/Timing.md).
검증: [AccuracyTests](../../Tests/Rhythm/Submodules/AccuracyTests.cpp),
[BuzzReplayTests](../../Tests/Rhythm/Submodules/BuzzReplayTests.cpp),
[InputOrderingTests](../../Tests/Rhythm/Submodules/InputOrderingTests.cpp),
[PlayPauseTests](../../Tests/Rhythm/Submodules/PlayPauseTests.cpp).

## GAME-05 BAD 복귀 판정

근거: 사용자 확정(TODOLIST "early BAD 처리된 노트를 다시 입력해서 GOOD 이상의 판정이 나왔을 경우에도 콤보가 끊겨야 함",
이어진 질문 답). 구현: 판정·정확도·HP·콤보·판정 글자 구현.

- early BAD는 배드말림을 막으려고 포커스를 유지할 뿐 기본적으로 BAD 처리입니다. 일반적인 BAD 처리는 BAD 1, 정확도 0
  (사실상 MISS 취급), HP 감소, 콤보 초기화입니다. 늦은 BAD도 같습니다.
- 콤보는 노트 처리가 완전히 끝났을 때 계산합니다. early BAD·POOR는 그 순간 콤보를 바꾸지 않습니다.
- early BAD 뒤 같은 노트를 다시 쳐 GOOD~MAX(BAD 복귀): 등급 글자의 아래가 보라로 물든 판정 글자, BAD 1(그 등급으로 세지 않음),
  정확도 0, HP 감소, 콤보 0. early BAD 상태로 놓치면 추가 글자 없이 BAD 1로 확정합니다(MISS 아님).
- POOR 입력은 노트당 POOR 1, HP 변화 없음. POOR 뒤 놓쳐도, 다시 쳐 GOOD~MAX가 나도(POOR 복귀) 더 세지 않습니다
  ([GAME-03](#game-03-poor)). POOR 복귀의 글자·정확도·HP·콤보는 BAD 복귀와 같습니다.
- 큰·보라 노트는 한 입력이라도 BAD(늦은 BAD·복귀)면 노트 전체를 BAD로 처리합니다. 판정 개수는 입력별로 셉니다.
- Buzz는 [GAME-04](#game-04-buzz와-틱)를 따릅니다. 결과·기록에 BAD 복귀 횟수를 따로 두지 않습니다.
- 이 규칙이 바뀌기 전에 저장한 기록의 정확도·콤보·HP는 예전 규칙의 값입니다. 기록을 다시 계산하지 않습니다.

상세: [Rules](../Features/Gameplay/Rules.md#bad-복귀-판정), [Presentation](../Features/Gameplay/Presentation.md#판정-인디케이터와-판정-글자).
검증: [TestBadPoorSequences](../../Tests/Rhythm/Submodules/JudgementSequenceTests.cpp)(순서별 개수·콤보·정확도·점수·HP),
[TestBadRecovery](../../Tests/Rhythm/Submodules/AccuracyTests.cpp), [PlayResultTests](../../Tests/Rhythm/Submodules/PlayResultTests.cpp),
[HpGaugeTests](../../Tests/Rhythm/Submodules/HpGaugeTests.cpp), [GameplayJudgementTests](../../Tests/Presentation/GameplayJudgementTests.cpp).

## GAME-06 한 레인의 롱노트 겹침

근거: 사용자 결정(2026-12-02, 원문 요지: "한 레인에서 롱노트가 겹치면 안 됩니다. ymp에 겹쳐 배치하는 텍스트가 있더라도
무시하거나 수정처리. 시간상 앞의 롱노트를 우선해서 표시, 그 롱노트와 겹친 롱노트는 삭제, 앞 롱노트의 끝부분과 뒤 롱노트의
시작부분이 겹치는 경우도 겹친 것으로 판단"). 구현: 플레이·미리듣기·에디터 구현.

- 롱노트는 Taiko의 길이 있는 노트 전부입니다(사용자 확정 "맞습니다": 연타·큰 연타·틱롤·큰 틱롤·풍선·뎅뎅·Buzz). YMP에서는 `ActionType`
  1(시작)·2(끝) 줄 한 쌍입니다. 일반 노트(`ActionType` 0)는 이 규칙이 건드리지 않습니다. 남은 롱노트 안의 일반 노트를 무시하는
  기존 규칙([Rules](../Features/Gameplay/Rules.md))은 그대로입니다.
- 같은 레인: Taiko는 레인이 하나입니다(`TaikoSessionBuilder`가 Lane 하나에 모든 노트를 넣음). 그래서 종류가 달라도 모든 롱노트가
  한 레인입니다. 레인이 여럿인 모드는 레인마다 따로 이 규칙을 적용합니다.
- 짝: 작성 순서(마디 위치, 같은 위치는 원본 순서)에서 끝 줄은 같은 `KeyType`의 열린 시작 줄 가운데 가장 먼저 열린 것을 닫습니다.
  겹친 롱노트도 자기 끝 줄과 짝지어지므로, 지워지는 롱노트의 끝 줄이 뒤 롱노트를 닫지 않습니다.
- 겹침: 시각순(같은 시각은 작성 순서)으로 가장 앞 롱노트를 남기고, 시작이 남은 롱노트의 끝 시각 이하인 롱노트를 끝 줄과 함께
  지웁니다. 앞 롱노트의 끝과 뒤 롱노트의 시작이 같은 시각이어도 겹침입니다. 지워진 롱노트와만 겹치고 남은 롱노트와는 겹치지 않는
  롱노트는 남깁니다(사용자 확정 "맞습니다"). 예: A 0~4초, B 3~6초, C 5~8초 → B만 삭제, C 유지(5~8초).
- 끝 줄이 없는 시작 줄은 예전처럼 플레이하지 않고 Warning을 남기며 채보 끝까지 레인을 차지합니다(뒤 롱노트는 겹침으로 지우고 뒤
  일반 노트는 무시). 음수 delay로 끝이 시작보다 앞서는 롱노트는 예전처럼 경고 없이 빠지고 레인을 차지하지 않습니다.
- 지운 롱노트마다 시작 줄을 가리키는 Warning 진단을 남기고(메시지에 끝 줄 번호) 로드는 막지 않습니다. osu! 가져오기는 진단이 하나라도
  있으면 그 난이도를 거절합니다([CONV-01](#conv-01-변환과-검증)). 그래서 변환기가 겹침을 만들지 않습니다(아래 변환기 규칙).
- 변환기 규칙: 사용자 결정(2026-12-02, 원문: "A입니다 노트를 생성할 위치에 이미 다른 노트가 점유중인경우 생성을 스킵해주세요").
  osu! 변환기는 격자에 맞춘 뒤 오브젝트를 시작 시각 순서(같으면 원본 순서)로 만들고, 시작이 이미 만든 오브젝트가 차지한 위치에
  있으면 그 오브젝트를 만들지 않습니다. 일반 노트는 자기 시각을, 롱노트(연타·큰 연타·뎅뎅)는 시작부터 끝까지를 끝 포함으로
  차지합니다. 그래서 롱노트 끝과 같은 시각에서 시작하는 롱노트·일반 노트, 롱노트 안에서 시작하는 일반 노트, 같은 틱의 두 번째
  노트를 건너뜁니다. 건너뛴 오브젝트는 아무것도 차지하지 않고, 앞 노트를 줄이지 않으며, 변환 결과에 진단을 남기지 않습니다.
  같은 위치는 기록할 YMP 위치를 `MusicalTimeline`으로 컴파일한 정수 마이크로초로 판단합니다(로더의 겹침 판단과 같은 시각,
  부동소수 비교 없음). 변환기 JSON v1의 `skippedObjects`가 건너뛴 수이고 `OsuImportValidation`은 실제 세션의 노트 수를
  `sourceObjects - skippedObjects`와 비교합니다. 가져오기의 진단 0 규칙은 그대로입니다.
- 로더 규칙과의 관계: 위 로더 규칙(겹친 롱노트를 지우고 Warning)은 손으로 쓴 YMP를 위해 그대로 둡니다. 변환기 규칙은 변환 결과가
  그 규칙에 걸리지 않게 미리 만들지 않는 것이고, 일반 노트도 건너뛴다는 점(로더는 롱노트 안의 일반 노트를 무시만 함)이 다릅니다.
  상세: [osu! 가져오기](../Features/OsuImport.md#차지된-위치의-노트),
  [변환기 README](https://github.com/4dblackhole/OsuTaikoConverter/blob/main/README.md#차지된-위치의-노트).
- 원본: 파일은 고치지 않습니다([FMT-01](#fmt-01-파일-형식과-편집-원본)의 원본 보존, 음수 delay로 가린 노트와 같은 방식). 에디터는 지운
  롱노트를 문서에 그대로 두고 저장해도 남깁니다. Compose의 악보·실시간·Preview 보기와 예상 히트사운드는 플레이처럼 그것을 빼고
  보여 줍니다. 문서의 짝(선택·삭제·구간 조회)도 같은 짝 규칙을 씁니다. 배치·속성 편집이 겹침(끝=시작 포함)을 만들면 거절하고,
  지운 롱노트 자리에 노트를 놓으면 [EDIT-01](#edit-01-에디터)의 대체 규칙대로 함께 지웁니다.
- 플레이·미리듣기·에디터는 한 함수(`YOUMU.Chart/Model/Submodules/LongNotePairing`의 `ResolveLongNotes`)로 짝과 겹침을 정합니다.
  무엇이 롱노트 끝점인지는 부르는 쪽(Taiko 모드, YMP 편집 문서)이 알려 줍니다. 목록 캐시의 parser revision을 7로 올렸습니다.

상세: [Rules](../Features/Gameplay/Rules.md), [YMP](../Formats/Ymp.md#일반-노트와-롱노트), [ChartEditor](../Features/ChartEditor.md).
검증: [TestLongNoteOverlapRule·TestLongNoteKeepsFirstHead](../../Tests/Rhythm/Submodules/TaikoModeTests.cpp),
[EditorModeTests](../../Tests/Presentation/EditorModeTests.cpp)(TestPlayableNotesMatchRangePairing·TestTaikoPlacementConflicts),
[TestJudgementRegression](../../Tests/Rhythm/Submodules/JudgementRegressionTests.cpp); 변환기 규칙은 변환기의 TestOccupiedPositionsSkipped·CLI 테스트와
[OsuImportValidationTests](../../Tests/Presentation/OsuImportValidationTests.cpp)·[MusicSelectViewTests](../../Tests/Presentation/MusicSelectViewTests.cpp)(실제 변환기로 끝=시작 채보 가져오기).

## PERF-01 밀집 틱의 표시와 소리

근거: 사용자 확정(밀집 Buzz의 낭비를 줄이되 결합도 최소화, 그리기 기준 2 화면 px,
소리는 믹서 주기 기준, 설정이 다르면 마지막 요청). 구현: 구현.

- 노트 규칙은 틱마다 `NoteEvent`와 `AudioCueRequest`를 그대로 냅니다. 판정·정확도·점수·콤보·HP
  규칙과 틱 수는 바꾸지 않습니다. 틱 소리는 즉시 재생이며 DSP 예약 재생으로 바꾸지 않습니다.
- 그리기: 노트 뷰는 한 노트의 틱을 노트 시각 기준 2 화면 픽셀 폭의 띠로 나누고 띠마다 처음
  보이는 틱 하나만 그립니다. 화면 픽셀은 Canvas 배율을 반영하므로 스크롤 속도·배속·창 크기에
  맞게 동작하며 노트 종류 이름을 보지 않습니다. 2px보다 넓게 떨어진 틱은 모두 그립니다.
  예: 180 BPM 1024분할 반 마디 Buzz(틱 512개, 스크롤 1배, 1280×720)는 약 290개를 그립니다.
- 소리: 오디오 라우터는 같은 Sample voice를 다시 시작하는 즉시 재생 요청이 믹서 시계(DSP
  clock)가 그대로인 동안 같은 버스·음량·음높이로 다시 오면 보내지 않습니다. 믹서는 다음 믹스
  때 voice를 읽으므로 들리는 결과는 같습니다. 버스·음량·음높이 중 하나라도 다르면 지금처럼
  다시 시작하여 마지막 요청이 남습니다. 시계를 모르면(0) 항상 보냅니다. 예약 재생은 대상이 아닙니다.
- 두 규칙은 노트 뷰와 오디오 라우터 아래의 일반 기능입니다. 게임플레이 Scene·Controller와
  Taiko 모드는 틱 밀도나 Buzz를 위한 분기·상수를 갖지 않습니다.

상세: [Presentation](../Features/Gameplay/Presentation.md#표시-객체의-생성과-재사용), [Audio](../Features/Gameplay/Audio.md).
검증: [SampleRestartGateTests](../../Tests/Rhythm/Submodules/SampleRestartGateTests.cpp),
[ScreenMarkThinningTests](../../Tests/Rhythm/Submodules/ScreenMarkThinningTests.cpp),
AllNotesGameplayTests, GameplayJudgementTests와 GameplayTimingProbe 전후 비교.

## PLAY-01 플레이 옵션

근거: 사용자 확정 + 채택한 옵션 계약. 구현: 구현.

| 옵션 | 유지할 의미 |
| --- | --- |
| Scroll Speed | x 또는 BPM 입력으로 스크롤 거리 배율 적용. Ignore scroll effects는 스크롤 자동화만 무시하며 음악/판정 시각을 바꾸지 않음 |
| Metronome | 활성/비활성, 컴파일한 4분음표 박과 마디 강조 |
| Mirror | 작은 동/캇, 큰 동/큰 캇, 동/캇 Buzz 반전; 보라·롤·풍선·뎅뎅 유지 |
| Random | 지정 그룹 안의 **재배치 시도 확률**. 100%도 반드시 다른 색이 되는 것은 아님. 같은 uint64 시드는 같은 결과, 롱노트는 한 번만 추첨 |
| Accelerate | 0.5~2.0x, 또는 목표 BPM(사용자 요청, 채보 Base BPM으로 나눈 배수를 0.5~2.0x로 맞춤). 실제 판정 폭은 기본/배속. 시계 배율 외에 판정 프로필을 다시 나눠 이중 축소하지 않음 |
| 음정 | BGM/HIT 음정 유지 여부를 독립 선택. 현재 HIT 유지는 원본 음정/길이, BGM은 준비 단계의 PCM 변환 사용 |
| JudgeLevel | 채보 기본값 또는 0.01 단위 덮어쓰기, 실제 사용 값을 결과/기록에 보존 |
| Max strokes | Taiko 열마다 쓰는 할당 키 수 1~4, 기본 2(사용자 요청). 슬롯 순서로 할당 키만 세고 넘는 키는 입력 없음. 판정·점수 규칙 불변 |

Mirror 다음 Random 순서입니다. 앱 실행 중 선택을 유지하고 시작 때 값으로 복사하며,
Retry는 방금 플레이한 옵션/시드를 다시 사용합니다. 원본 YMM/YMP/YME는 수정하지 않습니다.

사용자 승인에 따라 선곡의 Play options는 게임 내 세 열 창입니다. UI-02로 화면 가운데의 평평한 모달이 되었고
Difficulty / Layout / Assist 분류와 하위 설정 펼침을 사용하며, Difficulty 열 맨 아래에 HP gauge 선택(지금은 Default 하나)이 있습니다.
후속 지시로 Apply를 제외하며 `Done`/Esc(기존 Enter 확정 포함)에 전체 값을 검증·적용합니다.
오류 시에는 닫지 않고 마지막 적용값을 유지합니다. Reset은 전체 편집값을 기존 PlayOptions
기본값으로 복원하고 닫을 때 적용합니다. 별도 취소·파일 저장·새 플레이 옵션은 추가하지 않습니다.

상세: [PlayOptions](../Features/Gameplay/PlayOptions.md). 검증: PlayOptionsTests, MusicSelectViewTests의
PlayOptionsPanelTests(Done 적용·Reset·오류·HP gauge·배지·좁은 화면 축소·모달 격리·실 네이티브 입력), GameplayPauseTests.

## PAUSE-01 일시정지와 복원

근거: 프로젝트 계약 및 사용자 지정(마지막 타겟 처리 후 ESC). 구현: 구현. HP 연동 구현, 리플레이 재생은 미구현.

- 플레이 중 ESC는 해당 QPC 시각까지 판정합니다. 모든 레인에 다음 타겟이 없으면
  즉시 정상 종료 결과로 이동하고, 타겟이 남아 있으면 일시정지 메뉴를 엽니다.
  이후 입력과 held 전이는 판정에서 제외합니다. Resume은 판정 상태를 유지하며
  기본 0.5초(0~3초 선택, 0초는 멈춘 시각부터) 이전부터 재개합니다. 0초는 사용자 결정입니다:
  "뒤로가는 범위를 0.5초가아니라 0초부터 지정이 가능하도록 해주세요".
- Resume 값과 Rewind 마디 수는 마지막으로 고른 값을 Option.ini에 기억합니다(사용자 결정:
  "예 기억하게해주세요 Rewind 마디수도 기억하게해주세요"). 한국어 값 표시는 "n초 앞으로", "n마디 앞으로"입니다
  (사용자 결정: "n초 앞으로, n마디 앞으로 로 표시해주세요"). 저장 시점과 형식은 [Pause](../Features/Gameplay/Pause.md).
- Rewind는 기본 4마디(조절 가능) 전의 컴파일된 마디 시작으로 이동하고 대상 시각 **이상**의
  판정을 취소합니다. 이전 헤드/틱/물리 상태와 전체 입력·제어 마커는 보존합니다.
- Retry는 자산을 재사용하는 새 시도, Retire는 남은 논리 노트를 MISS·0점으로 확정합니다.
  Retire 전에 확정된 부분 점수는 바꾸지 않습니다.
- 재시작은 화면을 검게 페이드아웃합니다(사용자 지시, osu! 방식). 재시작 키를 누르는 동안 화면과 음악이
  누른 시간만큼 어두워지고 작아지며, 메뉴의 Retry는 0.3초 페이드 뒤 재시작합니다. 새 시도는 페이드인 없이 바로 보입니다.
- 음악만 paused Voice로 유지하고 지난 transient 샘플을 재개하지 않습니다.
  준비 완료 후 음악/시계를 같은 새 QPC/DSP 기준으로 시작합니다.
- ESC 메뉴 사용은 그 시도의 연습/클리어·HP 자격에 남으며 Resume/Rewind로 복구하지 않습니다.
  CanUseHp는 자격 정보이며 실제 종료 HP 합격 여부와 함께 클리어를 결정합니다.
- 일시정지 메뉴 또는 Rewind 사용 시 HP 처리를 비활성화하고 이전 값·이력은 보존합니다.
  Resume·Rewind·Retire는 이후 HP를 누적/재계산하지 않으며 Retry만 0%로 다시 활성화합니다.

상세: [Pause](../Features/Gameplay/Pause.md), [Audio](../Features/Gameplay/Audio.md).
검증: PlayPauseTests, GameplayPauseTests, ResultPresentationTests.

## DEBUG-01 디버그 조작

근거: 사용자 확정. 구현: 구현.

- Debug 빌드의 Space는 시간/노트 이동/음악을 정지해도 노트 입력·판정·히트사운드를 허용합니다.
  일반 곡에서도 사용하며 ESC 메뉴 정지와 구분합니다.
- 1/2 유지: 실제 1초당 차트 시간 -/+1초. Accelerate와 독립입니다.
  3/4 누름: -/+1ms 단발 이동. 현재 시각은 signed us와 소수점 3자리 ms로 표시합니다.
- 뒤로 이동하면 대상 시각 이상의 판정을 취소하고 이전 이력을 복원합니다.
  과거 MISS 피드백/오디오를 반복 출력하거나 세션 전체를 매번 새 시도로 초기화하지 않습니다.
- 공통 GOOD 우선 포커스는 정지 중 시간 탐색에도 적용합니다. Space 재개는 음악 준비와 시계를
  재정렬합니다. Space/1~4/타이머 표시 기능은 Release에 활성화하지 않습니다.

상세: [Debugging](../Features/Gameplay/Debugging.md).
검증: [GameplayPauseTests](../../Tests/Presentation/GameplayPauseTests.cpp),
[GameplayJudgementTests](../../Tests/Presentation/GameplayJudgementTests.cpp).

## EDIT-01 에디터

근거: 사용자 확정 + 프로젝트 계약. 구현: 구현.

- IEditorDocument의 원본은 안정 ID/유리수 위치 트리이며 게임플레이 INote 상태와 분리합니다.
  IEditorMode는 모드별 도구/배치/표시 정책, Workspace는 공통 명령과 수명을 소유합니다.
- 화면은 사용자 결정으로 탭 단위로 나눕니다. EditorView는 탭 바·아래 띠·공용 창(알림·곡선·찾기)과
  `EditorTab` 순서의 `IEditorTab` 배열을 갖고, 탭 본문(Compose·Audio·Metadata)은 탭마다 따로 둔 클래스·파일이
  그리기와 남은 입력을 맡습니다. 새 탭은 `IEditorTab`을 구현해 배열에 더합니다.
- 편집 전체 32동작 Undo/Redo, 선택/다중 선택·복사·붙여넣기를 유지합니다.
  Ctrl+V는 실제 겹침 교체, Ctrl+Shift+V는 복사 영역의 공백까지 교체합니다.
  클릭 배치도 사용자 결정으로 겹치는 노트(롱노트는 통째로)를 모두 대체하며 Undo 한 번으로 되돌립니다.
- 실패한 배치/수정/저장은 원본·ID·dirty·Undo/Redo를 보존합니다. 두 파일 staging/backup/
  설치 전에 YMP/YME/tmp/bak 경로의 정규화·대소문자·hardlink 별칭을 검사합니다.
- 빈/미지원 모드를 Taiko로 대신 열지 않습니다. 모드 context와 분석의 읽기 전용 계약을 분리합니다.
- 실시간 뷰는 컴파일 시각 차이를 Base BPM·시간축 줌으로 환산한 등속 시간축입니다.
  YME Whole·Separate 속도 효과를 노트·롱노트·마디선·그리드·선택·스냅에 적용하지 않습니다.
  같은 시간 차이는 BPM 변화 구간에서도 같은 거리입니다. 원본 효과는 보존하며 플레이에서 적용합니다.
- 실시간 뷰에서 선택 도구로 빈 레인을 클릭해도 재생 위치를 옮기지 않고 선택만 해제합니다.
  악보 뷰의 빈 그리드 클릭은 해당 시각으로 이동합니다.
- 저장한 채보의 Test 플레이 화면은 [UI-02](#ui-02-ui-리디자인)로 없앴습니다. 플레이 모습은 Compose의 Preview
  (읽기 전용, Whole·Separate·Bar lines 적용, 자동 연주 키 표시)로 확인합니다. 에디터 재생 배속(0.25~2.0, 음높이도 변경)은
  모든 탭에 공통이며 일반 Accelerate 범위와 YMP 형식은 그대로입니다.
- 실시간 레인의 Spacing은 25~400%의 노트 간격(처음 50%, 100%는 게임과 같은 간격)이며 그리드·스냅·채널이 함께 따릅니다.
- 새 난이도는 파일 없는 초안으로 에디터 Metadata에서 시작하고 Create가 처음 파일을 씁니다.
  파일은 고른 곡 폴더의 `Chart/<첫 제작자> - <난이도명>`에 만듭니다([FMT-01](#fmt-01-파일-형식과-편집-원본)).

상세: [ChartEditor](../Features/ChartEditor.md). 검증: ChartEditorTests, ChartReviewRegressionTests, EditorModeTests.

## EDIT-02 오디오 뷰

근거: 사용자 확정 + 채택한 분석 계약. 구현: 구현.

- 실시간/오디오 뷰는 공통 Space·휠 탐색을 사용합니다. 확대 파형/스펙트로그램은 저해상도
  개요 이미지를 늘리는 대신 원본 PCM을 조회/재분석합니다.
- 원본 min/max 파형 피라미드, 화면 구간/픽셀 해상도의 비동기 STFT 타일과 무효화 캐시를 사용합니다.
  호스트가 엔진 공통 PCM reader를 주입하고 YOUMU.Editor는 분석만 소유합니다.
- 스펙트로그램을 보고 offset을 1ms 단위로 맞출 수 있어야 합니다. 타일의 FFT 창은 보이는 범위를
  따라 줄이고(열의 약 4배, 32~2048점) 각 대역은 자기 주파수 4주기 이상을 유지합니다. 창 길이는
  분석이 요청받은 픽셀 격자에서 정하며 View와 컨트롤러는 알지 않습니다. 넓은 화면은 2048점
  분해능을 유지합니다. 색은 16단계이고 타일마다 픽셀 이미지 하나로 그립니다(슬롯이 없으면 사각형).
  화면 픽셀마다 사각형을 그리면 1920×1080에서 프레임이 25ms를 넘었기 때문입니다.
  완료한 타일은 8비트로 32MiB까지 보관합니다.
- 음악 재생과 분석은 같은 유효 PCM의 sample 0을 사용합니다. MP3 패딩은 공통 디코더에서 한 번
  제거하고 의도된 무음은 보존합니다. 분석 메모리/FFT 창 한계를 감추려고 시간 보정을 덧붙이지 않습니다.

상세: [ChartEditor](../Features/ChartEditor.md), [Audio](../Features/Gameplay/Audio.md).
검증: EditorAudioAnalysisTests, EditorAudioAnalysisIntegrationTests, EditorAudioViewTests.

## UI-01 화면과 키 설정

근거: 사용자 확정. 구현: 구현. Penpot의 추가 시안은 별도 상태.
확정된 다음 화면 설계는 [UI-02](#ui-02-ui-리디자인)이며 해당 묶음을 구현하기 전까지 아래 현재 계약을 유지합니다.

- 선곡 노트 수는 기본 플레이 세션의 실제 논리 노트 객체 수로 집계합니다. 롱노트의
  머리·꼬리 행이나 개별 입력/틱을 별도 노트로 세지 않습니다. 목록 표시와 노트 수 필터는
  같은 값을 사용하며 집계할 수 없으면 `—`로 표시하고 노트 수 범위 필터에서는 제외합니다.
- 선곡 상세에 JudgeLevel·HP 난이도·변속 BPM 범위·길이·실제 배경을 표시합니다. 목록 행은 제목/아티스트입니다.
  HP 난이도는 JudgeLevel 옆 칸에 소수 둘째 자리까지 표시하며 HP가 없는 채보는 기존 기본값 9.00입니다.
  Loading에는 화면 가로 띠에 곡명과 채보 줄(이름 · 난이도 값 · Chart by 제작자)을 표시하고 실제 자원이 준비된 뒤
  플레이 화면으로 전환합니다. 준비에는 측정할 진행률이 없어 막대의 조각이 좌우로 흐릅니다.
- 선택 채보의 정적 BG를 선곡·플레이·리절트 화면 전체의 배경으로 표시합니다.
  원본 비율과 채보 오프셋을 유지하며 리절트에는 플레이 선택 snapshot을 전달합니다.
  BG 미지정/읽기 실패는 기존 스킨 배경으로 복귀합니다. BGA·MP4 등 추가 그래픽 포맷은
  사용자가 추후 지정하므로 현재 이미지 참조 형식을 유지합니다.
- 사용자 정정으로 곡 목록의 BG 썸네일을 제거했습니다.
  선택 채보의 전체 BG와 상세 재킷은 유지하며, 곡 복귀는 기존처럼 첫 표시 채보입니다.
- 선곡의 세 열은 UI-02에 따라 감싸는 패널이 없습니다. 곡 정보와 곡 목록은 한 면(불투명도 0.65) 위에 놓이고
  기록 열 자리는 BG가 보이며 기록 줄마다 판을 둡니다(예전의 불투명도 90% 패널과 그 뒤의 양옆 막을 대체).
- 선곡 검색은 모든 곡명·아티스트 표기와 곡/패턴 태그를 대상으로 공백 단위 AND 부분 일치를
  사용합니다. 대소문자와 단어 순서는 무시하며 서로 다른 필드에 단어가 나뉘어 있어도 일치합니다.
  텍스트 검색 자체는 곡 단위로 적용하고 패턴 목록은 잘라내지 않습니다.
  단일 `angel` 검색도 `Angel Dream`을 포함합니다. 입력은 검색창 내부의 Windows Unicode 편집기를
  사용하며 한글/일본어 IME·커서/선택·삭제·붙여넣기를 처리합니다. 조합 중 Enter/Escape와
  검색 편집 중 방향키/공백은 Scene 명령으로 해석하지 않습니다.
- rhythmgameUI의 신규 타이틀 캐러셀 설계는 사용자 지시로 폐기했습니다. 타이틀은 UI-02의 하늘·메뉴 화면입니다.
  나머지 UI는 같은 화면·기능에 속한 요소를 묶어 구현 방식을 브리핑하고 질문합니다.
  사용자 답변을 받은 뒤 승인한 묶음부터 차례로 구현합니다.
- 전역 옵션은 General(설명 언어·Songs), Display(스킨·해상도·곡 표기), Audio(음량·출력·오프셋),
  Input(키 설정)으로 나눕니다(UI-02로 네 탭 전환을 분류 막대와 이어진 섹션으로 대체). 모션 속도 설정은 사용자 지시로 폐기합니다.
- 항목명·버튼·값/단위 표시는 영어, 설명·도움말·오류 안내는 선택한 영어/한국어/일본어입니다.
  첫 설정은 시스템 UI 언어를 따르고 미지원 언어는 영어입니다. 저장된 ko/en과 사용자 파일을
  보존하며 같은 INI Language 키에 ja를 추가합니다. 역할 분류는 TextCatalog가 소유합니다.
- 선곡의 Base BPM 정렬은 사용자 승인에 따라 각 곡의 첫 패턴 기본 BPM을 기준으로
  오름차순 정렬합니다. 동률은 catalog 순서, 기본 BPM이 없는 곡은 마지막이며 검색과 결합합니다.
  기존 정렬 선택기에 추가하고 선택 곡의 포커스를 보존합니다.
- 곡명·아티스트·제작자의 복수 표기는 사용자 정정에 따라 각 칸에서 등록 순서대로
  여러 줄로 표시합니다. 넘치는 내용은 칸 내부 스크롤로 읽고 곡 목록 스크롤과 분리합니다.
  구분자로 한 줄에 합치거나 자동 마키로 순환하는 이전 제안은 이 칸들에 적용하지 않습니다.
- 노트 종류 비율 그래프와 NPS(초당 노트 수) 그래프는 사용자 지시로 폐기했습니다.
  두 그래프와 이를 위한 패턴 분석 버튼/패널은 구현 범위에 포함하지 않습니다.
- 선곡 필터는 별도 창에서 모드와 노트 수·기본 BPM·JudgeLevel·난이도·HP·채보 길이 범위, 태그 하나를 고릅니다.
  줄마다 스위치가 있어 값을 남긴 채 끌 수 있습니다(UI-02, 직접 조건식은 사용자 결정으로 두지 않음).
  같은 패턴에서 모든 조건을 만족해야 하며 일치하는 패턴만 표시합니다. 빈 경계는 무제한,
  양 끝을 포함하고 적용 전 편집은 취소할 수 있습니다. 세부 동작과 회귀는 [선곡](../Features/SongSelect.md)에 있습니다.
  난이도는 향후 클라이언트에서 계산하며 현재 catalog 내부 optional 필드만 미계산으로 둡니다.
  YMP 형식과 디스크 인덱스는 유지하고 미계산을 0으로 해석하지 않습니다.
- 패턴별 즐겨찾기는 osu! 컬렉션과 같은 컬렉션입니다(화면 이름 Collections). 복수 소속을 지원하며 생성·이름 변경·삭제와 소속을 편집합니다.
  곡 목록 상단에 전체/컬렉션 탭을 두고 넘치면 가로 스크롤합니다. 검색·필터와 AND로 결합합니다. YMP는 유지합니다.
  관리 패널은 전체 편집을 적용/취소하며 파일 손상·저장 실패 시 사용자 파일을 보존합니다.
- 컬렉션은 유저끼리 공유하기 쉽게 사용자 Asset 폴더의 `Collections/<이름>.json`에 컬렉션마다 파일 하나로 두고,
  채보는 경로가 아니라 YMP 파일의 SHA-256으로 찾습니다. 관리 패널에 Import/Export가 있고 같은 이름을 가져오면 합칩니다
  (사용자 결정 2026-11-21: 채보 파일 해시, 컬렉션마다 파일 하나, 합치기).
  예전 `favorites.json`은 처음 읽을 때 옮기고 `favorites.v1.json`으로 보관합니다. 상세 계약은 [선곡](../Features/SongSelect.md#컬렉션즐겨찾기-폴더)에 있습니다.
- 게임·에디터 곡 선택의 곡 카드와 난이도 줄은 osu!처럼 우클릭 메뉴(New difficulty, Edit, 삭제, Open folder, Collections…)를 엽니다.
  삭제는 누른 곳에 따라 난이도 하나(YMP와 다른 차트가 쓰지 않는 YME) 또는 곡 폴더 전체이고, 늘 확인 창(Enter는 취소)을 거쳐
  Windows 휴지통으로 보냅니다. 게임 곡 선택의 New difficulty·Edit는 에디터로 갑니다(사용자 결정 2026-11-22: 누른 곳에 따라, 휴지통,
  Open folder·Collections…·Edit 추가, 게임 곡 선택의 새 난이도는 에디터로). 상세는 [선곡](../Features/SongSelect.md#우클릭-메뉴).
- 플레이 모드/플레이 옵션은 선곡 하단, 전역 설정은 별도 패널입니다.
- 기록은 사용자가 지정한 기존 왼쪽 기록 영역에서 표시하며 별도 넓은 열람 창으로 옮기지 않습니다.
  기록 필터만 별도 패널에서 편집합니다. 적용/닫기 뒤 검색·선택 곡/패턴·목록 스크롤을 유지합니다.
- 플레이 진행바는 화면 아래 끝 전체 폭의 띠입니다(UI-02로 아래 여백 16px 배치를 대체).
- 화면상 일시정지 진입 버튼은 사용자 지정으로 구현 범위에서 제외합니다. ESC 메뉴는 유지합니다.
- 현재 콤보는 키 레이아웃 안에 표시합니다. 일반·큰·보라 노트 GOOD 이상 완료/롱노트 OK(하나라도 처리)당
  1을 더하고 BAD·MISS·POOR에서 0으로 만듭니다. 최대 콤보는 같은 수집기에서 보존합니다.
  판정별 누적 횟수는 기존 리절트 집계와 같으며 Retry는 초기화, Rewind는 이력으로 복원합니다.
- 인게임 SCORE는 현재 정확도(0–1) × 100,000,000 × 처리한 논리 노트 비율입니다.
  확정 정확도 정수 단위의 합을 전체 유효 논리 노트 수로 한 번 나눠 버림합니다.
  리절트 SCORE에는 종료 시점의 인게임 점수값을 전달합니다.
- Taiko 키 변경은 카드 하나로 네 열 키 설정 창을 엽니다(UI-02로 열 머리를 Gameplay 키 그림으로 바꾸고 레이아웃 이미지는 뺌).
  각 열은 큰 메인 키 1개와 각각 비울 수 있는 보조 키 3개입니다. 같은 모드의 다른 칸이 쓰던 키를 지정하면
  그 칸(메인 키 포함)은 미지정이 되고 새 칸에 지정됩니다(사용자 지시로 중복 거부를 대체). 미지정 칸은 입력이 없습니다.
  기본 메인 D/C/M/K와 첫 보조 F/V/N/J를 사용자가 변경할 수 있습니다(열 순서: 왼쪽 캇·왼쪽 동·오른쪽 동·오른쪽 캇).
  키 설정 패널은 옵션 패널보다 앞에 표시되며 겹친 영역의 포인터 입력도 우선합니다.
- 에디터는 선택 도구로 시작합니다. 파일 메뉴는 저장/YMM·YMP·YME 폴더 열기,
  편집 메뉴는 Undo/Redo/Copy/Paste를 제공하고 기존 단축키와 같은 명령을 연결합니다.
- 실시간 마디선 최소 5px·틱 2px 요구와 4분 흰색/8분 빨강/16분 파랑/32분 노랑/
  64분 회색/12분 초록/24분 보라/나머지 주황색을 보존합니다. 선택 아이콘은 커서+지우개입니다.
- Lane 요소는 로컬 부모 Transform을 함께 회전합니다. UI/표시 변경은 판정 시각과 점수 규칙을 바꾸지 않습니다.
  시안의 모든 장식을 자동으로 기능 요구로 승격하지 않습니다.

상세: [SongSelect](../Features/SongSelect.md), [TextManagement](../Features/TextManagement.md), [ChartEditor](../Features/ChartEditor.md),
[Presentation](../Features/Gameplay/Presentation.md), [DesignReferences](References.md).
검증: MusicSelectViewTests, OptionsPanelTests, EditorMenuTests, GameplayJudgementTests와 해당 시각 검증.

## UI-02 UI 리디자인

근거: 사용자 확정(rhythmgameUI/redesign 시안 검토 결정과 이후 구현 지시). 구현: 구현(리플레이와 [UI 리디자인](UI.md)에 "미구현"으로 적은 항목 제외).

- 타이틀·곡 선택·에디터 곡 선택·플레이 옵션·옵션 패널·로딩·플레이 HUD·일시정지·결과·리플레이·
  차트 에디터와 공용 부품·경고 대화상자의 화면 설계를 확정했습니다. 세부는 [UI 리디자인](UI.md)입니다.
- 사용자가 설계 전체의 게임 적용을 지시했고 화면 묶음은 모두 구현했습니다. 현재 계약은 각 기능 문서이며,
  남은 항목을 구현하면 계약을 기능 문서로 옮기고 [진행 상황](../Status.md)을 고칩니다.
- 표시 규칙: 정확도 표시는 소수 둘째 자리 버림(계산·저장·랭크 판정은 0.000001% 단위 그대로),
  랭크 이름과 skin.ini 키·PNG는 X·SS·S·AA, 기록이 없는 패턴은 `NO RECORD`.
- 구현하면서 사용자가 시안과 다르게 정한 것(되돌리지 않음):
  - 타이밍 인디케이터: 판정원 아래 배치와 흰 마커를 판정 색 반투명 타격 막대(5초에 걸쳐 사라짐)로 대체.
    막대 높이 48(두 배)과 그만큼 아래 배치, 양쪽 날개의 EARLY/LATE와 아래 탭의 평균 오차를 담은 반투명 판 `Hud.TimingPanel`.
  - 판정원을 둘러싸던 판정 링을 없애고 판정 글자만 판정원 바로 위에 둡니다(글자 그림·색·200ms 페이드는 그대로).
  - 곡 선택: 곡 카드·난이도 행·곡 목록 스크롤바는 화면 오른쪽 끝까지(시안과 다름). BEST 칸은 두지 않습니다.
    면 배치는 구현 뒤 다시 정했습니다: 곡 정보·곡 목록은 불투명도 0.65의 한 면, 기록 열 자리는 BG가 보이고 기록 줄·기록 안내·
    페이지 표시는 화면 왼쪽 끝에서 같은 너비의 판. 곡 선택의 스킨 부품과 타이틀 메뉴 막대는 그림의 불투명도 그대로 그립니다.
  - 음량은 전체·음악·효과음 세 개이며 0–100%를 Option.ini `[Audio]`에 저장합니다. 음악은 플레이 음원·미리듣기·타이틀 플레이어·
    에디터의 곡, 효과음은 그 밖의 bus와 에디터 히트사운드·메트로놈에 곱하고 YME `#Volume`은 그 위에 곱합니다.
    osu!처럼 모든 화면(플레이 중 포함)에서 Alt+휠로 바꾸고 오른쪽 아래에 세 막대를 보입니다(사용자 결정). 그래서 플레이·에디터도
    실행 중 바뀐 음량을 따라갑니다.
  - F7 띠는 `FPS | UPS`이며 `Draws`는 Debug 빌드에서만 덧붙입니다.
  - 플레이 옵션·필터: 시안의 직접 조건식·조건식 편집 창은 두지 않습니다. 곡 필터에 HP·Length(채보 길이, 초)·Tag 줄을,
    기록 필터에 Completed·Cleared·Pause menu used 줄을 더했습니다. 값 줄은 스위치로 켜고 끄며, 빈 줄에 값을 넣으면 저절로 켜지고
    끈 줄은 값을 고쳐도 꺼진 채입니다.
  - 결과: 원 아래의 옵션 글자 칩을 osu! 모드 아이콘 같은 타일(맨 앞 모드, 그 뒤 기본과 다른 옵션의 아이콘 그림과 짧은 값)로
    바꿨습니다. 타일·아이콘은 스킨 `Result/Options` PNG이고 툴팁이 옵션 이름과 설정을 보여 줍니다.
  - 곡 선택 기록 줄(2026-11-22): osu! 랭킹처럼 점수 줄 오른쪽 끝에 플레이를 바꾸는 옵션만 대문자 두 글자로(`AC1.5x,JL,MR,RD,CS,SS2x`),
    상태는 글자 칩 대신 판의 비스듬한 오른쪽 끝의 상태 색 띠로 보입니다. 들어가지 않는 약어는 뒤에서부터 빼고 `…`를 붙입니다.
    상세는 [선곡](../Features/SongSelect.md#배치).
  - 로딩 화면: 오른쪽에 플레이 설정 판(배경 밝기·개별 오프셋)을 두고, 포인터를 올려 두는 동안 시작을 기다립니다
    (2026-11-21, osu!lazer와 같음).
  - 차트 에디터: 새 난이도는 입력 창 없이 Metadata의 만들기 전 상태로 엽니다. osu! 가져오기 완료 안내와 Test 플레이 화면은 없앴습니다.
- UI-02가 대체한 이전 계약:
  - UI-01: 옵션 네 탭 전환은 분류 막대와 이어진 섹션으로, 타이틀의 YOUMU 로고 띠는 하늘·메뉴로 대체했습니다(캐러셀 폐기는 유지).
    선곡 패널 바탕 90%·복수 이름 여러 줄 표시·상단 `ALL` 바는 곡 선택 묶음으로 대체했습니다.
  - 표시 규칙: 좁은 화면 축소 → 16:9 미만 레터박스·32:9 초과 좌우 띠(결과·곡 선택·타이틀 화면은 구현됨).
- 구현 범위에 대한 사용자 결정:
  - 내장 스킨 이름은 `Default Skin`을 유지하고 그림은 시안 부품으로 전체 교체합니다.
    시안에 없는 노트·레인·판정원·키·판정 문구 그림과 히트사운드·메트로놈은 기존 파일을 계속 씁니다.
  - 글꼴은 시안의 Nunito·Barlow Semi Condensed(SIL OFL 1.1)를 라이선스와 함께 내장합니다.
  - 크기의 기준은 창의 세로 길이입니다(논리 높이 720). 폭만 바뀌면 요소의 크기는 그대로이고 정렬된 요소의 위치만 바뀝니다.
    글자도 같아서, 창이 작아져도 논리 크기와 좌표가 같습니다(사용자 결정 2026-12-03). 화면 글자는 창 높이 1080 기준으로
    한 번 만들고 행렬로 맞추며, 1080보다 높은 창에서 글자가 부드러워지는 것은 감수합니다.
  - 글자 하나의 최대 크기는 120pt(창 높이 1080 기준)이고 더 큰 글자는 확대하거나 그림을 씁니다. atlas는 64장까지이며 넘는 글자는
    빈칸으로 둡니다. 라벨 하나는 앞 1,000자까지만 그립니다(사용자 결정 2026-12-03).
  - 타이틀 음악 플레이어는 썸네일·진행 막대·재생/일시정지·정지·다음 곡만 두고 주파수 시각화는 두지 않습니다.
  - 음량 조절 옵션을 추가합니다(전체·음악·효과음). 모션 속도·움직임 줄이기 설정은 두지 않습니다(UI-01의 모션 속도 폐기 유지).
  - 리플레이는 버튼만 두고 재생 기능은 DATA-01대로 미구현으로 남깁니다.
  - 한글·일본어 조합 글자의 전용 표시는 구현 범위에서 제외합니다(입력은 기존 Windows 편집기 유지).
  - 계산 난이도는 식이 정해질 때까지 모든 자리에 `—`를 표시하고 Difficulty 정렬은 catalog 순서를 유지합니다.
- 판정·정확도 계산·점수·HP 규칙은 바꾸지 않습니다. HP 게이지 선택 자리(Default 하나)는 구현했지만 추가 게이지는 HP-02대로 미정입니다.
- 미정점: 난이도 계산식·척도, 추가 HP 게이지, 영어·일본어 문구 길이, 새 부품의 skin.ini 키 이름.

상세: [UIRedesign](UI.md). 검증: 구현 묶음마다 해당 기능의 기존 회귀와 시각 검증을 정합니다. 표시 규칙은 ResultPresentationTests(정확도 버림·랭크 21개 경계),
GameplayJudgementTests, MusicSelectViewTests, LanguageFileTests. 결과 화면은 ResultPresentationTests(배치·판정 비율 원 계산·
그래프 영역·버튼)와 화면 캡처 확인. 곡 선택은 MusicSelectViewTests(열·면·기록 줄 판·레터박스·대표 이름·난이도 클릭·수치·재킷·기록 줄·하단 띠),
SceneStateTests(↑ 이동), SkinTests(스킨 그림 교체와 복귀)와 화면 캡처 확인. 타이틀은 SkinTests(하늘·메뉴 그림 교체와 복귀), TitlePlayerTests(플레이어 키·버튼·진행 막대 끌기·빈 목록·Space/Enter 분리), SceneStateTests(재생 상태·재생 목록 순환·재탐색 뒤 같은 곡 유지), EditorAudioViewTests(실제 미리듣기의 일시정지·이동·정지·곡 끝)와 화면 캡처 확인.

## DATA-01 결과와 기록

근거: 사용자 확정 + 프로젝트 계약. 구현: 결과/로컬 기록 구현, 리플레이 재생 미구현.

- 실제 시도의 정확도·판정·오차·그룹 통계·옵션을 결과로 전달하고 옵션 아이콘을 표시합니다.
  논리 노트 평균과 개별 입력 판정 개수를 같은 분모로 혼동하지 않습니다.
- 리절트는 HP 판정이 가능한 정상 종료 실패만 HP 그래프 내부에 표시합니다. 클리어·중도
  종료의 별도 표시는 제외합니다. Retire는 남은 노트를 MISS·0점으로 확정하는 기존 경로를
  유지하며 종료 사유나 실제 HP 곡선을 바꾸지 않습니다. HP 비활성화 완주는 실패로 표시하지 않습니다.
- 재실행 후에도 남는 SQLite 기록을 사용합니다. 조회 조건은 제한된 내부 조건 텍스트로 만들어 SQL 매개변수로
  바인딩하며 임의 SQL 실행으로 확장하지 않습니다.
- 기록 필터의 선택형 옵션·결과 상태(Completed·Cleared·Pause menu used)·포함 범위·시드는 지정한 항목만 AND로
  결합합니다. 미지정은 제한 없음입니다. 값 줄은 스위치로 끌 수 있고 끈 줄은 값을 남긴 채 조건에서 빠집니다.
  사용자 결정으로 AND/OR/NOT 직접 조건식 입력은 두지 않습니다(UI-02). 적용 전에는 기록 조건을 바꾸지 않고
  닫기/Escape/Scene 숨김은 편집을 취소합니다. 기존 저장 형식·페이지 조회는 유지합니다.
- 기록 DB는 게임 폴더의 `Data/Result/plays.sqlite3`에 둡니다(사용자 지시 2026-11-21).
- 기록에 SCORE·최대 콤보와 결과 상세를 저장해(스키마 2) 기록을 눌러 결과 화면을 다시 볼 수 있게 합니다(사용자 결정 2026-11-21:
  "앞으로 상세도 저장"). 기록 화면은 Back과 Retry를 둡니다(사용자 결정). 점수가 없는 스키마 1 기록은 이어받지 않습니다(사용자 결정: 옛 기록 전부 버림).
  그때 `plays.v1.sqlite3`로 이름만 바꿔 남긴 옛 DB 파일은 스키마 4에서 지웁니다(아래). 예전 `%LOCALAPPDATA%` 위치의 기록은 더 읽지 않습니다.
- 스키마 3은 Max strokes를 기록에 더했습니다. 스키마 4는 [GAME-05](#game-05-bad-복귀-판정) 규칙으로 판정한 기록만 담습니다:
  예전 규칙으로 만든 스키마 1~3 기록은 이어받지 않고 파일을 지웁니다(사용자 결정 "예전규칙기록 전부 삭제", 옆에 둔 파일도 실제로
  지울지 물음에 "예"). 이전 빌드가 옆에 둔 `plays.v<숫자>[ (<숫자>)].sqlite3`도 지웁니다. 기록 필터에 Max strokes(Any/1~4, 기본 Any = 다른 필터처럼 전체)를 두어
  개수별로 나눠 봅니다(사용자 결정 2026-11-22: "개수별로 나누거나 필터로 특정 스트로크 수만 보이도록").
- 스키마 5는 기록을 Taiko에서 떼어 냅니다(사용자 결정 2026-12-01: 지금 분리하고 기존 기록은 마이그레이션으로 보존). 모드에만 있는
  옵션은 모드가 `IPlayGameMode::OptionDefinitions`로 선언하고 공통 `PlayOptions::modeOptions`에 키로 담으며, 기록은 `Plays` 열 대신
  `PlayModeOptions` 줄로 저장합니다. 스키마 4 DB는 지우지 않고 열 때 한 트랜잭션으로 옮깁니다(스키마 1~3은 위대로 지움).
  Play options·기록 필터·기록 줄은 현재 모드의 정의로 줄을 만들고, Taiko에서는 예전과 같은 자리·문구·아이콘입니다.
  [모드 옵션](../Features/Gameplay/PlayOptions.md#모드-옵션)
- 롱노트 계열(롤·풍선·뎅뎅·틱롤·Buzz)은 타격·틱을 하나라도 처리하면 결과에 OK로 세고 콤보를 잇습니다. 하나도 처리하지 못했을 때만
  MISS입니다(사용자 결정 2026-11-21, 이전에는 전부 처리해야 OK). 정확도·점수·HP는 바꾸지 않습니다. 화면에는 처리 비율을 일반 판정의
  점수 경계(100% MAX, 99% PERFECT, 90% GREAT, 그 밖 GOOD)에 놓은 판정 글자를 띄웁니다.
- 기록 DB의 손상/미지원 버전(지우는 스키마 1~3 제외)은 오류로 알리고 보존합니다. 원본에서 재생성하는 목록 캐시와
  달리 삭제/재생성하지 않습니다. 원본 음원·곡·스킨·설정도 사용자 데이터로 보존합니다.
- 입력/제어 로그와 현재 가지의 최종 통계를 구분합니다. 취소된 입력도 로그에 남지만
  제어 마커를 무시한 전체 재판정으로 결과 통계를 재구성하지 않습니다.

상세: [Results](../Features/Gameplay/Results.md), [PlayOptions](../Features/Gameplay/PlayOptions.md#로컬-기록).
검증: PlayResultTests, PlayPauseTests, MusicSelectViewTests, ResultPresentationTests.

## HP-01 기본 HP 설계

근거: 사용자 확정 및 인게임 구현 재개 지시. 구현: **기본 게이지 구현**. 기본 체력 레벨은 9.00입니다.

- 기본 게이지는 시작 0%, TOTAL 120%p, 종료 60% 이상 합격, 0~100% 제한, 중도 실패 없음입니다.
  이전에 계산해 본 다른 시작값/TOTAL/합격선을 현재 기본안으로 재사용하지 않습니다.
- 여러 게이지를 동시에 계산하고 달성한 가장 높은 등급으로 판단하는 방향입니다.
  다른 게이지의 규칙·등급 순서는 아직 정해지지 않았습니다.
- N은 총 유효 논리 노트 수, 기본 증가량 g = 120%p/N입니다. 각 구성 요소 가중치 합은
  논리 노트당 1이며, timing MISS/BAD 감소는 g × 체력 레벨 × 해당 가중치입니다.
- MAX~GREAT의 회복률은 1입니다. GOOD은 GREAT 바깥 경계(1)에서 GOOD 바깥 경계, 즉 BAD 경계(0) 사이 위치로
  보간합니다(사용자 결정, 예전 GREAT 1→0·GOOD 0을 대체). 이는 GAME-02의 정확도 점수와 다른 회복 함수입니다.
  BAD·POOR·MISS는 정해진 양을 감소합니다([GAME-05](#game-05-bad-복귀-판정)).
- 등급 없는 성공 입력/틱은 자기 가중치의 100%를 회복합니다. 미처리 비타이밍 연타/틱은
  회복하지 않으며 별도 감소도 없습니다. 큰/롤 노트는 완료 후, 틱은 결과 확정 때 반영합니다.
- Buzz 회복량은 g × (0.5×헤드 회복률 + 0.5×몸통 성공률)입니다.
  GOOD 중간 헤드 회복률 0.5와 틱 40%이면 g×0.45입니다.
  몸통 틱이 모두 지나가도록 하나도 처리하지 못한 Buzz는 끝날 때 몸통 가중치만큼 감소합니다(Retire는 HP를 바꾸지 않음).
- POOR·early BAD는 발생 즉시 HP를 바꾸지 않습니다. 일반/큰/보라 노트는 최종 BAD(MISS와 같은 양) 감소(한쪽만 친 큰/보라 노트도 MISS 감소),
  Buzz 헤드는 헤드 가중치만 감소, 반대 색으로 처리하지 못한 몸통 틱은 해당 틱의 회복만 없습니다.
- 나쁜 판정 5%는 밸런스 참고값입니다. 별도 실패/합격 조건으로 추가하지 않습니다.

상세: [YMP HP 설계](../Formats/Ymp.md#hp-게이지).
검증: HpGaugeTests의 타이밍/구성요소/POOR/상한/되감기/종료 판정·빈 채보와 GameplayJudgementTests의 두 사각형 표시 회귀.

## HP-02 HP 구조와 미정점

근거: 사용자 제시 구조·구현 브리핑 승인. 구현: **기본 게이지 및 YMP 필드 구현**, 추가 게이지는 미정.

- Scene이 `unique_ptr<IHpGauge>` 배열을 소유하고 기본 게이지 하나를 생성합니다. 세션은
  비소유 포인터로 기존 판정 결과를 순서대로 전달하며 화면은 상태를 조회해 표시합니다.
- `[Difficulty]`의 `JudgeLevel` 아래 `HP:`를 저장합니다. 1.00~100.00, 0.01 단위,
  두 자리 고정 출력이며 누락 시 기본 9.00입니다. osu→YMP는 9.00을 출력합니다.
- 유효 논리 노트 N=0은 플레이 진입을 차단합니다. 에디터 Preview는 판정·HP 없이 그대로 보여 줍니다.
- 일시정지 메뉴 또는 Rewind가 HP를 비활성화합니다. 이전 값·곡선은 남기고 Resume·Rewind·
  Retire에서는 HP를 누적/재계산하지 않습니다. Retry만 0%·빈 이력·활성 상태로 시작합니다.
  기존 Debug 전용 예외는 유지하며 활성 HP의 Debug 역방향 탐색만 값·이력을 다시 계산합니다.
- 마지막 판정 이후 종료 HP로 클리어를 결정하며 기존 기록의 cleared 값을 사용합니다.
  HP 그래프는 실제 이력을 표시하고 사용한 조작만 내부에 요약으로 겹쳐 표시합니다.
  곡선은 비활성화 이후에도 유지합니다. 추가 게이지의 규칙과 등급 순서는 여전히 미정입니다.

상세: [YMP](../Formats/Ymp.md#hp-게이지). 검증: HpGaugeTests, GameplayJudgementTests, GameplayPauseTests.

## PLAN-01 제안과 미구현 범위

근거: 현재 범위와 검토 제안의 구분. 구현: 항목별 아래 상태.

| 항목 | 상태 |
| --- | --- |
| HP 기본 규칙·YMP HP 필드 | 기본 게이지 구현, 추가 플로팅 게이지는 미정 |
| HP 구조 | Scene 소유·세션 판정 전달·상태/이력 조회와 결과 곡선 구현. 일시정지/Rewind는 비활성화, 추가 게이지는 미정 |
| SCORE 계산 규칙 | 구현. 인게임 정확도 × 100,000,000 × 처리한 논리 노트 비율, 종료 점수를 리절트에 전달 |
| 리플레이 재생/파일 저장 | 미구현. 기존 메모리 입력/제어 로그와 영속 성적 DB는 구현 |
| 랭크 콘텐츠·서버/라이선스 인증·공용 미디어 ID/BGA | RankedContentProposal의 검토 제안, 미구현. 곡 파일 배치는 FMT-01의 곡 폴더가 확정이며 제안의 공용 미디어 저장소는 채택하지 않음 |
| 예전 배치 Songs의 이전 도구, 곡 이동 시 기록·즐겨찾기 연결 유지 | 미구현. 예전 배치 곡은 목록에 나오지 않고, 기록·즐겨찾기는 YMP 절대 경로로 이어져 곡 폴더를 옮기거나 이름을 바꾸면 끊김 |
| 음원·채보 해시 검증 | 미구현. 곡 파일에는 적지 않기로 확정했고 저장 위치(로컬 DB·서버)는 미정 |
| 현재 등록 모드/편집 형식 | Taiko와 YMP/YME. 확장 인터페이스가 있다는 이유로 다른 모드 구현을 추정하지 않음 |
| Penpot의 나머지 시안 요소 | 시안 상태. 해당 기능 요청·구현 여부는 기능 문서로 확인 |
| UI 리디자인(UI-02) | 사용자 확정 설계. 화면 묶음은 모두 구현했고, 남은 것은 리플레이와 UIRedesign 각 절에 "미구현"으로 적은 항목 |

제안을 채택하거나 보류를 해제할 때 사용자 요청과 영향 범위를 기록합니다.
현재 코드·문서에 이름이 등장한다는 이유만으로 구현 완료/채택 완료로 표시하지 않습니다.
