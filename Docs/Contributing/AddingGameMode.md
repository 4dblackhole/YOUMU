# 게임 모드 추가

판정·세션 구성은 `YOUMU.Modes`, 화면·음원·번역 연결은 `Client`에 둔다. 본보기는 Taiko(`YOUMU.Modes/Taiko`)다.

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
| [ModePresentation](../../Client/Presentation/ModePresentation.cpp) | 모드별 데이터 항목 하나: `HitSounds/<폴더>`의 기본 타격음 파일과 그것을 쓰는 사운드 ID, 선택적인 키 오버레이(노드 이름 접두사, 제목 문구 키, 바인딩별 키 이미지·색·위치), 바인딩 번역 키, 노트 종류별 색. 항목이 없으면 기본 타격음이 없고 노트 그림을 색 없이 그리며 옵션 Input은 줄 단위 키 편집과 레이아웃의 표시 이름을 쓴다. |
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
- `IScrollGearPresentation`(`ScrollGear.h`)은 선언만 있고 구현·호출이 없다. 새 모드의 필수 계약이 아니다.

검증([절차](Verification.md), 테스트 목록은 [변경 영향 지도](ChangeImpactMap.md)):

- 모드 도메인 테스트: 채보 로드, 대상 레인, 동시 입력, Hold·release, 되감기, 결과(본보기 `LaneRoutingTests`).
- `ModeRegistryTests`: 등록 표의 ID·레이아웃 정합, 미등록 모드 거부.
- `RunOptionsPanelTests`: 표현 등록부의 바인딩·문구 키·키 오버레이가 레이아웃과 맞는지.
- 옵션·키 설정, 플레이 화면, 결과, 에디터: 해당 Presentation 러너와 smoke.
