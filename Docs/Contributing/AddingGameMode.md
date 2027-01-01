# 게임 모드 추가

판정·세션 구성은 `YOUMU.Modes`, 화면·음원·번역 연결은 `Client`에 둔다. 본보기는 Taiko(`YOUMU.Modes/Taiko`)다.

처음에는 [먼저 정할 것](#먼저-정할-것)으로 규칙을 정하고, [만들 것](#만들-것)의 "필수"부터 만든다. 코드를 잇는 순서는
[세션과 입력](#세션과-입력)과 [등록과 표현](#등록과-표현)이다.

## 먼저 정할 것

구현 전에 정한다. 답이 비면 코드가 아니라 설계가 남은 것이다.

| 항목 | 정할 것 | Taiko의 답 |
| --- | --- | --- |
| 모드 ID와 이름 | YMP의 `mode`에 적을 ID(기록·키 설정의 키라 나중에 바꾸지 않는다), 화면 이름 | `Taiko` |
| 레인 | 개수, 배치 방향, 노트가 어느 레인에 속하는지 | 하나, 가로. 동·캇이 한 레인을 쓴다 |
| 노트 종류 | 일반·롱노트의 종류, YMP `KeyType` 번호와 옵션 칸(`ExtraData`), 한 레인에서 롱노트가 겹칠 때 | [KeyType 표](../Formats/Ymp.md#일반-노트와-롱노트), [GAME-06](../Design/Decisions.md#game-06-한-레인의-롱노트-겹침) |
| 입력 | 행동의 종류, 행동마다 기본 키와 보조 키 수, 빈 칸 허용, 떼는 입력을 쓰는지 | 네 칸(왼쪽 캇·동, 오른쪽 동·캇) |
| 노트마다의 입력 규칙 | 몇 번, 어떤 순서로, 누르고 있는 동안 무엇을 보는지. 틀린 키의 처리 | [노트 규칙](../Features/Gameplay/Rules.md#교체-가능한-노트-규칙) |
| 판정 폭 | JudgeLevel에 따른 폭을 그대로 쓰는지, 종류마다 다른 폭을 쓰는지 | 공통 폭, Syncopation 구간만 다름 |
| 다음 노트로 넘어가는 규칙 | 이른 입력, 늦은 BAD, POOR 뒤에 노트가 기다리는지 | [배드말림 방지](../Features/Gameplay/Rules.md#lane과-배드말림-방지) |
| 정확도와 콤보 | 노트마다 정확도를 내는 법(타이밍, 횟수, 틱, 유지), 콤보가 오르는 때, 판정 개수를 세는 법 | [GAME-02](../Design/Decisions.md#game-02-판정과-정확도) |
| HP | 노트마다 회복·감소의 몫. 게이지의 종류와 수치는 모든 모드가 함께 쓴다 | [HP-01](../Design/Decisions.md#hp-01-hp-게이지) |
| 동점 기록 | 점수가 같을 때 가를 판정 | MAX 개수 |
| 플레이 옵션 | 이 모드에만 있는 정수 옵션, Mirror·Random이 노트를 바꾸는 규칙 | Max Stroke, 동·캇 바꾸기 |
| 소리 | 노트 종류와 입력마다의 기본 소리, 빈 입력의 소리 | `don`·`kat`·`bigdon`·`bigkat`·`pop` |
| 화면 | 노트·레인·판정선·키 표시의 모양과 색, 스크롤 방향, 롱노트의 몸통 | [Presentation](../Features/Gameplay/Presentation.md) |
| 결과 화면 | 보일 통계와 노트 묶음 | [Results](../Features/Gameplay/Results.md) |
| 에디터 | 편집 영역의 방향과 배치, 악보 보기의 모양, 도구와 단축키 | [ChartEditor](../Features/ChartEditor.md) |
| 오토플레이 | 어느 손·키로 치는지 | [AutoPlay](../Features/Gameplay/AutoPlay.md) |
| 난이도 | 측정기가 이 모드를 재는지, 타법의 종류 | [Difficulty](../Features/Difficulty.md) |

## 만들 것

| 요소 | 만드는 것 | 위치 | 없으면 |
| --- | --- | --- | --- |
| 모드 | `IPlayGameMode` 구현과 등록 | `YOUMU.Modes/<모드>`, `PlayGameModeFactory` | **필수.** 채보를 열 수 없다 |
| 키 배치 | `ModeInputLayout`: 바인딩, 기본 키, 레인 번호 | 모드의 `InputLayout` | **필수** |
| 레인 | `ScrollGear`에 레인을 더하고 노트를 넣음 | 모드의 세션 만들기 | **필수** |
| 채보 읽기 | `KeyType`과 옵션 칸을 노트로 바꾸고 틀린 값을 진단으로 알림 | 모드의 채보 읽기(본보기 `TaikoChartReading`, `TaikoNoteKinds`) | **필수** |
| 노트 규칙 | 있는 `INoteRule`을 골라 씀. 맞는 것이 없을 때만 새로 만들고 `PlanPerfectPlay`도 적음 | `YOUMU.Rhythm/Note` | **필수**(고르기) |
| 정확도 종류 | 있는 `NoteAccuracyKind`(타이밍, 횟수, 틱, 유지)를 고름. 새 종류면 `INoteAccuracyKind`와 `IHpNoteKind`를 함께 더함 | `NoteAccuracyKinds`, `Gauge/HpNoteKinds` | 고르면 정확도와 HP가 함께 정해진다 |
| 판정 폭 | 세션에 `AccuracyRange`를 더함 | 모드의 세션 만들기 | **필수** |
| 소리 정책 | `INoteSoundPolicy`, 빈 입력의 소리 | 모드, `ModePresentation`의 소리 표 | 소리가 나지 않는다 |
| 결과 | `IPlayResult`, `IPlayResultCollector`, 저장할 상세와 `LoadResult` | `YOUMU.Modes/<모드>/Results` | **필수.** 수집기가 없으면 플레이가 끝날 때 계약 위반으로 게임이 멈추고, `LoadResult`가 없으면 기록을 다시 열 수 없다 |
| 결과 화면 | `IResultView` 구현 | `ResultViewFactory` | **필수.** 결과로 넘어갈 때 계약 위반으로 게임이 멈춘다 |
| 플레이 화면 | 레인·노트·키 표시. 새 모양의 노트는 `NoteVisualKind`와 `INoteLook`, 노트 색은 `ModePresentation` | `Client/Presentation/Gameplay` | 레인이 하나면 지금 화면을 쓴다. 둘 이상이면 [현재 범위](#현재-범위와-검증)를 먼저 넓힌다 |
| 스킨 자리 | `skin.ini`에 자기 섹션, 그 요소의 자리와 묶음, 언어 파일 `[SkinPlaces]`에 묶음과 요소마다의 이름([스킨 조합](../Features/Assets.md#스킨-조합)) | `App/SkinTree.cpp`의 표, `Texts/Languages/en.ini` | 자기 섹션을 읽지 못한다. 이름이 없으면 SkinTests가 실패한다 |
| 스킨 | 노트·레인·키 그림, `skin.ini`의 `[HitSounds]` `<모드 ID>.<이름>` 키와 그 소리 | `YOUMU.Assets`의 `Default Skin` | 그림과 소리가 빈다 |
| 문구 | 모드 이름 `Modes.<ID>`, 바인딩, 옵션 문구 | `Client/Texts/Languages` | **필수**(이름) |
| 키 설정 화면 | 키 오버레이 | `ModePresentation` | 옵션 Input에 줄 단위로 나온다 |
| 모드 옵션 | `OptionDefinitions` | 모드 | 옵션이 없다 |
| 모드의 설정 | `Option.ini`의 `[Mode.<ID>]`와, 난이도에 관한 것이면 옵션 Visual의 난이도 아래에 오는 묶음(`OptionsModes`의 목록 한 줄) | 본보기 `App/TaikoSettings`, `OptionsTaiko` | 모드의 옵션이 없다 |
| 오토플레이 | `CreateAutoPlay`, `CanAutoPlay` | 모드 | Auto와 그 MP4를 쓸 수 없다 |
| 동점 판정 | `TieBreakJudgement` | 모드 | 늦게 한 기록이 위다 |
| 난이도 | `PlayedNotes`, 측정기(RhythmDifficulty 저장소)의 그 모드 계산 | 모드, `YOUMU.Difficulty` | 난이도가 `—`다 |
| 에디터 | `IEditorMode`, `IEditorDocument` 구현과 등록 | `EditorScene/Submodules/Modes/<모드>`, `EditorModeFactory` | 그 모드의 채보를 고칠 수 없다 |
| 채보 가져오기 | 다른 게임의 채보를 바꾸는 변환기, 바로 플레이하려면 `LoadOsuSession` | 변환기 저장소, 모드 | YMP를 직접 만들어야 한다 |
| 테스트 | 아래 [검증](#현재-범위와-검증) | `Tests` | **필수** |

모드를 더해도 만들지 않는 것(모든 모드가 함께 쓴다): 시계와 오프셋, 배속, 음악과 소리 재생, 일시정지·Rewind·Retry, SKIP, HP 게이지와 실패 연출,
점수 계산, 기록 DB와 필터, 리플레이와 MP4, YME의 속도·음량·효과, 곡 목록·검색·컬렉션.

## 세션과 입력

1. [IPlayGameMode](../../YOUMU.Modes/Mode/PlayGameMode.h)의 `Id`, `InputLayout`, `LoadSession`, `CreateSession`을 구현한다.
   - `LoadSession`은 채보·효과 데이터를 읽고 `CreateSession`은 세션을 만든다. `CreateSession`은 두 단계다: 박자 위치를
     시각으로 바꿔 `TimedChart`를 만들고(본보기 `ReadTaikoChart`), 그것만으로 세션을 만든다(본보기 `TaikoSessionBuilder`).
   - 둘 다 단계 사이에서 `std::stop_token`을 `ChartLoadStopped`로 확인하고, 멈췄으면 `ModeLoadResult::Cancelled()`를
     돌려준다(예외·진단 없음). 세션에는 취소 토큰을 보관하지 않는다([로딩 계약](../Features/ResourceLoading.md)).
2. `ScrollGear`에 레인과 노트를 구성하고, 레인을 확정한 뒤 `SetInputLayout`을 부른다
   ([ModeInputLayout](../../YOUMU.Modes/Mode/ModeInputLayout.h)).
   - `ModeInputBinding`마다 안정적인 바인딩 ID, 표시 이름, 행동, 물리 키, 0부터 세는 `laneIndex`를 준다.
   - 행동 하나는 레인 하나에 간다. 여러 행동이 한 레인을 쓸 수 있다.
   - 없는 레인, 한 행동의 상충하는 레인 지정은 세션이 준비 단계에서 거부한다.
3. `ResolveInputLayout`으로 저장된 키를 검증하고 `SetInputMapping`으로 물리 키와 행동을 잇는다.
   - 키 정책은 레이아웃에 선언한다. `allowUnassignedKeys`(Taiko)면 주 키까지 빈 슬롯을 허용하고, 아니면 주 키가 필수다.
   - 라이브 입력과 되감기(`PlaySessionSeeking.cpp`)는 같은 레인으로 간다.
4. 모드 전용 정수 플레이 옵션은 `IPlayGameMode::OptionDefinitions`를 재정의해 선언한다
   ([모드 옵션](../Features/Gameplay/PlayOptions.md#모드-옵션), 본보기 `TaikoModeOptions.h`).
   - `ModeOptionDefinition`: 키, 문구 키(`PlayOptions.<textKey>`·`PlayOptions.<textKey>Range`), 기록 툴팁 문구 키,
     Result 스킨 아이콘 키, 오류 문장의 이름, 최솟값·최댓값·기본값. 문구는 언어 파일, 아이콘은 스킨에 더한다.
   - 값은 `PlayOptions::modeOptions`에 키로 실린다. `CreateSession`은 `PrepareOptions`로 자기 키만 남기고 빠진 키를
     기본값으로 채운다. 범위 밖이면 오류 진단을 돌려준다.
   - 세션 코드는 키 문자열 대신 형식 있는 도우미(`TaikoMaxStrokes`)로 읽는다.
   - Play options·기록 필터·기록 줄·기록 DB·기록 조건식은 이 정의를 모드 분기 없이 읽는다. 따로 등록할 곳은 없다.
5. 노트 규칙과 사운드 정책(본보기 `TaikoSoundPolicy`)이 `NoteEvent`·`AudioCueRequest`를 낸다.
   - 기본 타격 사운드 ID와 자유 입력 cue는 세션에 연결한다.
   - 사운드 ID의 스킨 음원 파일은 아래 표현 등록부에 선언한다. 등록·디코딩·재생은 Client(`GameplayAudioSession`)가 한다.

6. 오토플레이를 하려면 `IPlayGameMode::CreateAutoPlay`와 `CanAutoPlay`를 함께 재정의한다([오토플레이](../Features/Gameplay/AutoPlay.md), 본보기
   `TaikoAutoPlay`). 새 노트 규칙은 `PlanPerfectPlay`에 100%가 되는 action과 시각을 함께 적는다. 재정의하지 않은 모드는 오토플레이가
   없고 Play options의 Auto가 눌리지 않는다.
7. 점수가 같은 기록을 가를 판정이 있으면 `IPlayGameMode::TieBreakJudgement`로 그 판정의 `JudgementCounts()` 키를 돌려준다
   (`GAME-02.15`, Taiko는 MAX). 재정의하지 않으면 점수가 같은 기록은 늦게 한 것이 위다.

## 등록과 표현

| 등록 위치 | 등록할 것 |
| --- | --- |
| [PlayGameModeFactory](../../YOUMU.Modes/Mode/PlayGameModeFactory.cpp) | 모드 ID와 생성 함수. 지원 여부와 설정 화면용 입력 레이아웃도 여기서 조회한다. |
| [ModePresentation](../../Client/Presentation/ModePresentation.cpp) | 모드별 데이터 항목 하나: 기본 타격음의 [`[HitSounds]` 키](../Features/Assets.md#히트사운드)와 그것을 쓰는 사운드 ID, 선택적인 키 오버레이(노드 이름 접두사, 제목 문구 키, 바인딩별 키 이미지·색·위치), 바인딩 번역 키, 노트 종류별 색. 항목이 없으면 기본 타격음이 없고 노트 그림을 색 없이 그리며 옵션 Input은 줄 단위 키 편집과 레이아웃의 표시 이름을 쓴다. |
| [EditorModeFactory](../../Client/EditorScene/Submodules/Modes/EditorModeFactory.cpp) | 에디터용 `IEditorMode` 구현. |
| [ResultViewFactory](../../Client/GameScene/ResultScene/Submodules/ResultViewFactory.cpp) | 결과 화면. `IPlayResult`·`IPlayResultCollector`(`YOUMU.Modes/Mode/Results`)를 구현한다. `JudgementCounts()`는 기록 툴팁의 판정 개수를 표시 순서대로, `SaveDetail()`은 기록에 남길 결과 상세를 돌려준다(모드의 `LoadResult`가 다시 읽는다). |

- 모드가 준비할 것: 레인 배치, 노트·키 입력 표시, 결과 화면, 에디터, 옵션 문구.
- 모드와 별개인 제품 정책: 선곡 기본 모드(`SongSelectionState.h`), 새 패턴 생성(`EditorPatternCreation`,
  `IEditorMode::NewDocument`·`CreateDocument`), 디버그 샘플 채보(`GameplaySessionFactory`).

## 현재 범위와 검증

지금 구현의 한계(다른 모드를 설계할 때 확장한다):

- 입력 라우팅은 여러 레인을 지원하지만 `GameplayLayout.cpp`는 Taiko용 단일 레인 루트만 배치하고 `GameplayNoteView`는
  레인 루트 하나를 소유한다. 4키·7키는 레인마다 루트·노트 뷰·키 표시가 필요하다.
- 판정 입력 이벤트(`NoteTypes.h`)는 시각·행동·물리 키·눌림/뗌이다. 커서·이동 위치(osu!standard·catch)는 별도 입력 계약이 필요하다.
- BMS는 파일 해석과 그 채보를 플레이할 모드가 각각 필요하다.
- `NoteVisualKind`는 모든 모드가 함께 쓰는 목록이다. 지금은 Taiko의 종류뿐이라 새 모양은 여기에 더하고 그리는 `INoteLook`을 만든다.
- YME의 `#HitSound`는 `KeyType` 1·2(동·캇)만 받는다(`EffectValidation`, `TaikoChartReading`). 다른 키의 소리를 중간에 바꾸려면 넓힌다.
- 측정기(RhythmDifficulty)와 `.osu` 읽기(`OsuChartMode`)는 Taiko만 다룬다.
- `IScrollGearPresentation`(`ScrollGear.h`)은 선언만 있고 구현·호출이 없다. 새 모드의 필수 계약이 아니다.

검증([절차](Verification.md), 테스트 목록은 [변경 영향 지도](ChangeImpactMap.md)):

- 모드 도메인 테스트: 채보 로드, 대상 레인, 동시 입력, Hold·release, 되감기, 결과(본보기 `LaneRoutingTests`).
- `ModeRegistryTests`: 등록 표의 ID·레이아웃 정합, 미등록 모드 거부.
- `RunOptionsPanelTests`: 표현 등록부의 바인딩·문구 키·키 오버레이가 레이아웃과 맞는지.
- 옵션·키 설정, 플레이 화면, 결과, 에디터: 해당 Presentation 러너와 smoke.
