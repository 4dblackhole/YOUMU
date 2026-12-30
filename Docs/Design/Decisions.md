# 설계 결정

확정된 결정을 카테고리 → ID(`ARC-02`) → 하위 ID(`ARC-02.3`)로 적는다. 각 항목은 **무엇을 정했는지**와 필요한 이유만 담고,
상세 동작은 "상세"의 기능 문서가 소유한다. 판단 순서와 변경 규칙은 [설계 기준](Principles.md)이다.

- ID와 하위 ID는 문서나 코드를 옮겨도 바꾸지 않는다. 지운 하위 ID의 번호는 다시 쓰지 않는다.
- 기능 문서와 코드는 사용자 결정을 다시 풀어 쓰지 않고 하위 ID로 인용한다(예: `ARC-02.3`).
  `Scripts/Verify/check_links.py`가 인용한 하위 ID가 이 문서나 엔진 설계 결정에 있는지 검사한다.
- 하위 ID는 사용자 결정이다. `(구현 선택)`이 붙은 것만 구현 선택이다(사용자가 따로 정하지 않은 이름·구조·수치·절차).
- 구현 상태: 구현 / 일부 / 미구현. 사용자 결정과 섞어 읽지 않는다.
- 바뀌기 전의 동작과 경위는 적지 않는다. Git 이력과 PR 설명에서 본다.
- 테스트 이름은 그 결정을 지키는 기존 검사다. 전체 대응표는 [변경 영향 지도](../Contributing/ChangeImpactMap.md)다.

| 카테고리 | ID |
| --- | --- |
| 1. 제품·구조·오류 | [ID-01](#id-01-제품과-이름) 제품과 이름, [ARC-01](#arc-01-구조와-소유권) 구조와 소유권, [ARC-02](#arc-02-빌린-포인터-검사) 빌린 포인터 검사, [ERR-01](#err-01-계약-위반) 계약 위반 |
| 2. 시간·파일·로딩·변환 | [TIME-01](#time-01-시간과-입력) 시간과 입력, [FMT-01](#fmt-01-파일-형식과-편집-원본) 파일 형식과 편집 원본, [LOAD-01](#load-01-로딩과-캐시) 로딩과 캐시, [CONV-01](#conv-01-변환과-검증) 변환과 검증 |
| 3. 판정·점수·HP | [GAME-01](#game-01-rpg-포커스) RPG 포커스, [GAME-02](#game-02-판정과-정확도) 판정과 정확도, [GAME-03](#game-03-poor) POOR, [GAME-04](#game-04-buzz와-틱) Buzz와 틱, [GAME-05](#game-05-bad-복귀-판정) BAD 복귀 판정, [GAME-06](#game-06-한-레인의-롱노트-겹침) 한 레인의 롱노트 겹침, [HP-01](#hp-01-hp-게이지) HP 게이지, [HP-02](#hp-02-hp-구조) HP 구조|
| 4. 플레이 기능 | [PLAY-01](#play-01-플레이-옵션) 플레이 옵션, [AUTO-01](#auto-01-오토플레이) 오토플레이, [PAUSE-01](#pause-01-일시정지와-복원) 일시정지와 복원, [FAIL-01](#fail-01-실패-연출) 실패 연출, [DEBUG-01](#debug-01-디버그-조작) 디버그 조작, [PERF-01](#perf-01-밀집-틱의-표시와-소리) 밀집 틱의 표시와 소리, [AUDIO-01](#audio-01-히트사운드-채널) 히트사운드 채널, [AUDIO-02](#audio-02-소리-라이브러리와-어긋남-로그) 소리 라이브러리와 어긋남 로그 |
| 5. 결과·기록 | [DATA-01](#data-01-결과와-기록) 결과와 기록 |
| 6. 에디터 | [EDIT-01](#edit-01-에디터) 에디터, [EDIT-02](#edit-02-오디오-뷰) 오디오 뷰 |
| 7. 화면·UI | [UI-01](#ui-01-화면과-키-설정) 화면과 키 설정, [UI-02](#ui-02-ui-리디자인) UI 리디자인 |
| 8. 계획·미정 | [PLAN-01](#plan-01-제안과-미구현-범위) 제안과 미구현 범위 |
| 9. 엔진 | [엔진 설계 결정](../../Dependencies/PhantomCore/Docs/Decisions.md) ENG-01~07 |

## 1. 제품·구조·오류

### ID-01 제품과 이름

구현: 구현.

- **ID-01.1** 엔진은 PhantomCore, Client와 프로젝트 식별자는 YOUMU다.
- **ID-01.2** (구현 선택) 표시 이름과 EXE 이름의 원본은 `Client/Texts/GameIdentity.props`의 `GameDisplayName`이다.
  표시는 `Y's Orchestral Unison: Melodic Ultimatum`, EXE는 콜론을 ` -`로 바꾼 이름이다.
- **ID-01.3** YOUMU 타입은 전역 이름, 엔진 공개 이름은 `PhantomCore` 범위다. 헤더는 `PhantomCore::`를 적고,
  구현 파일은 include 뒤에서만 `using namespace PhantomCore;`를 쓴다.
- **ID-01.4** (구현 선택) 내부 링크, 충돌 방지 UI 상수, 외부 라이브러리의 이름 범위는 허용한다.
- **ID-01.5** 옛 이름용 호환 별칭·전달 헤더를 만들지 않는다. 이유: 정식 버전을 확정하기 전이라 이름이 바뀌면 모두 고친다.
  채보 파일은 형식 버전을 올리고 변환한다(`FMT-01.24`).
- **ID-01.6** 게임 버전은 창 제목에서 게임 이름 바로 뒤에 보인다.
- **ID-01.7** (구현 선택) 버전의 원본은 `GameIdentity.props`의 `GameVersion`이다. 로그 첫 줄에도 적는다. 이유: 받은 로그가 어느
  버전의 것인지 안다. `GameDisplayName`(오류 창 제목, EXE 이름)에는 버전을 넣지 않는다.

상세: [TextManagement](../Features/TextManagement.md). 검증: 빌드, smoke 4종, CheckArchitecture.

### ARC-01 구조와 소유권

구현: 구현.

- **ARC-01.1** 저장소·도메인 경계는 [전체 구조](../Architecture/Overview.md#영역별-책임과-경계)다. 엔진 변경은 독립 저장소에서 하고
  Client는 단일 공개 SDK만 쓴다. 노트·포맷·분석 코드는 UI와 엔진에 의존하지 않는다.
- **ARC-01.2** Scene은 수명·조립·전환, Controller는 세션·시계·오디오, Presenter는 Canvas·노드를 소유한다.
  자기 상태가 있는 일은 전용 객체에 맡긴다(예: `GameplayAudioSession`, `GameplayNoteView`).
- **ARC-01.3** 플레이 Scene은 `DestroyOnExit`다. 들어갈 때는 값 snapshot, 나올 때는 결과 데이터와, 끝까지 마친 플레이라면 아직 재생 중인
  음악 객체(`ContinuingMusic`: voice·clip·Music bus와 그 효과) 하나만 넘긴다. 음악은 소유자가 하나이고 move로 넘어간다
  (플레이 router → `PlayResultSlot` → 곡 선택 재생기). 이유: 결과 화면과 곡 선택에서 남은 곡을 끊지 않고 이어 듣는다
  (osu!와 같음). Retire한 플레이와 실패한 플레이(FAIL-01.9)는 넘기지 않는다. 동작: [플레이 결과](../Features/Gameplay/Results.md#음악),
  [곡 선택](../Features/SongSelect.md#미리듣기와-타이틀-플레이어).
- **ARC-01.4** 노트는 `INote`/`INoteRule`/`INoteSoundPolicy`와 의미 이벤트로 확장한다.
- **ARC-01.5** 새 모드는 `IPlayGameMode`, 에디터 모드는 `IEditorMode`와 `IEditorDocument`를 구현한다.
  모드 생성은 `PlayGameModeFactory`의 등록 표, 키 정책은 `ModeInputLayout`, 효과음 파일·키 편집 형태·문구는
  `ModePresentation` 데이터로 등록한다. 공통 코드는 이 등록 지점 밖에서 모드 이름으로 분기하지 않는다.
  절차는 [AddingGameMode](../Contributing/AddingGameMode.md)다.
- **ARC-01.6** 기능별 파일·실제 폴더·필터를 맞춘다. 큰 클래스의 함수를 여러 cpp로 옮기는 것은 책임 분리가 아니다.
  기존 소유를 바꾸는 리팩터링은 별도의 설계 변경이다.
- **ARC-01.7** 화면 그림은 엔진의 `ImageLease`로 소유하고, 마지막 참조가 끝나면 놓는다. 이유: 여러 화면이 한 handle을 쓰므로,
  한 곳이 놓으면 남의 그림이 사라지고 아무도 놓지 않으면 엔진 이미지 칸이 찬다.
- **ARC-01.8** 그림을 그리는 클래스가 자기 `ImageLease`를 값 멤버로 갖는다. 이유: 그림의 소유가 그리는 코드 옆에 있어 수명을 따로
  추적하지 않는다. 규칙(선언 순서, 부품과 하위 view)은 [Visual2D 가이드](../Features/Visual2DGuide.md)다.
- **ARC-01.9** UTF-8과 UTF-16·경로의 변환은 `YOUMU.Text/Utf8/Utf8.h` 한 곳이다. 표준 라이브러리만 include하고 모든 층이 include 경로로
  쓴다(`ProjectReference` 없음). 변환 결과는 Win32 `CP_UTF8` 변환과 같다(엄격: 잘못된 입력은 `nullopt`, `Lossy`: U+FFFD).
  화면 글자의 시스템 코드 페이지 재시도는 Client `Texts/Utf8Text.h`가 맡는다. 같은 변환을 따로 만들지 않는다.
  이유: 변환마다 오류 처리(엄격·치환·길이 한도)가 달라지고, 도메인 라이브러리는 Win32 없이 변환해야 한다.
  경로를 메시지·파일에 쓸 때는 `PathToUtf8Lossy`·`GenericPathToUtf8`를 쓴다(`path::u8string()`은 짝 없는 surrogate에서 던진다).
- **ARC-01.10** 1280×720 논리 화면은 `ui_canvas::ReferenceSize`(`Presentation/UiCanvas.h`) 한 곳이다. Canvas를 만드는 코드와 화면 배치는
  숫자를 다시 쓰지 않고 이것을 쓴다. 차트 BG offset의 기준 높이(`ChartBackgroundReferenceHeight`)는 차트 형식의 값이라
  따로 둔다.
- **ARC-01.11** 게임이 바꿔 쓰는 파일(YMP·YME, 목록 캐시, 개별 오프셋, `Option.ini`, 컬렉션)은 `YOUMU.Chart/Utility/SharedFile.h`로만
  읽고 바꾼다. 이유: Windows는 다른 스레드가 읽는 파일의 교체를 거절한다. 읽는 쪽이 삭제를 공유하고 바꾸는 쪽이 POSIX 이름
  바꾸기를 써야 하므로 한쪽만 고쳐서는 되지 않는다.
  - 읽던 쪽은 연 파일을 끝까지 읽고, 그 뒤에 여는 쪽은 새 파일을 읽는다. 그래서 채보의 해시와 내용이 함께 필요하면 파일을
    한 번만 읽어 같은 바이트에서 둘 다 얻는다(목록·플레이는 `YOUMU.Chart/Catalog/HashedChartFile.h`).
  - 새 내용은 옆의 임시 파일에 쓰고 디스크까지 내린 뒤 이름을 바꾼다. 실패하면 옛 파일이 그대로이고 임시 파일은 남지 않는다.
    에디터 저장은 YMP·YME를 함께 바꾸므로 자기 임시 파일과 백업을 쓰고, 이름 바꾸기만 `MoveFileOver`를 쓴다.
  - 다른 프로그램이 잡고 있으면 10 ms 간격으로 3번까지 하고 오류를 돌려준다. 메인 스레드에서도 부르기 때문이다.
  - 읽기 전용 파일은 바꾸지 않는다. POSIX 이름 바꾸기가 없는 드라이브(FAT 등)에서는 `MoveFileExW`를 쓴다.
  - 기록 DB(SQLite)와 로그는 이 규칙의 대상이 아니다.

상세: [ExecutionFlow](../Architecture/ExecutionFlow.md). 검증: CheckArchitecture, SceneStateTests.

### ARC-02 빌린 포인터 검사

구현: 구현(엔진 대상, Client의 객체·노드·Canvas·서비스 빌림 멤버 전부. 새 raw pointer 멤버는 style 검사의
엄격 `raw-pointer-member`가 막는다).

- **ARC-02.1** 호출보다 오래 남는 빌림(멤버, 저장한 콜백의 대상)은 엔진의 `Borrowed<T>`로 둔다. 빌려 주는 객체는 `BorrowAnchor`를 갖는다
  (계약: 엔진 `Docs/BorrowedPointers.md`). 이유: "빌린 것은 소유자보다 오래 살지 않는다"를 주석이 아니라 실행으로 검사한다.
- **ARC-02.2** 검사는 Debug(검사 구성)에서 엄격하다: 빌림이 남은 채 객체가 소멸하는 순간 객체와 빌린 자리를 보고하고 멈춘다. 이유: 쓰지 않는
  댕글링도 가장 일찍 잡고, 대상마다 추가 할당이 없다. 그래서 빌림을 먼저 끝내고(`Reset`, 빌림을 든 구조체 제거) 객체를 없앤다.
- **ARC-02.3** Release는 `Borrowed<T>`가 `T*`와 같고 검사하지 않는다. Debug 테스트와 smoke가 지나간 경로만 보장한다.
- **ARC-02.4** QA 구성(Release 최적화 + 검사 켬)을 따로 둔다. 보통 배포 exe(Release)는 검사하지 않고, QA exe는 인자 없이 언제나 감시 모드로
  돈다. 위반하면 멈추고 덤프와 로그에 객체와 빌린 자리를 남긴다. 이유: 사람이 Debug로는 견딜 수 없는 긴 플레이에서도 수명 위반을 잡되,
  보통 실행의 비용과 동작은 바꾸지 않는다([CrashDiagnostics](../Features/CrashDiagnostics.md#일반-실행과-감시-모드)).
- **ARC-02.5** (구현 선택) 세대 번호 핸들(노드 id로 다시 찾기)은 쓰지 않는다. 이유: Release에도 조회 비용이 있고 노드가 아닌 객체(`AudioSystem` 등)는 막지
  못하며, null을 건너뛰는 코드가 늘면 버그가 숨는다.
- **ARC-02.6** 소유자를 가리키는 위쪽 참조(부모 노드, 컴포넌트의 주인, 대화상자의 scrim)도 `Borrowed<T>`로 둔다. 소유자는 소멸할 때
  컴포넌트와 자식을 먼저 정리해 검사 순서를 맞춘다(바깥에서 보이는 파괴 순서는 같다).
- **ARC-02.7** (구현 선택) `YOUMUGame`이 빌린 엔진 서비스(창, 렌더 속도)는 `OnClientShuttingDown`에서 놓는다. 엔진의 `Run`이 그것을 게임 클라이언트보다 먼저
  없애기 때문이다. Scene과 그 하위 객체의 빌림은 Scene의 `Shutdown`이 놓는다.

상세: [ExecutionFlow](../Architecture/ExecutionFlow.md). 검증: 엔진 `BorrowedTests`, `GameplayAudioRetirementTests`(곡 선택 미리듣기가 `Shutdown`에서 `AudioSystem`을 놓음), Debug smoke·러너, QA smoke와 `CrashDiagnosticsTests`의 `--crash-test=borrow`, `check_style.py`.

### ERR-01 계약 위반

구현: 엔진의 `Shared/Contract/ContractFailure.h`(엔진과 함께 쓰려고 엔진 기능으로 옮겼고, 헤더 하나다),
`Client/Diagnostics/ContractFailureReport.cpp`,
`YOUMU.Diagnostics/GameLog`(기존 throw를 옮기는 것은 각 영역의 정리 작업).

- **ERR-01.1** 전제 조건 위반(이 프로그램의 버그)은 `FailContract(what)`으로 즉시 기록하고 crash 덤프를 남긴 뒤 `std::terminate`로 끝낸다.
  이유: 버그가 난 자리의 스택이 덤프에 남고, 예외로 풀려 나가며 엉뚱한 곳에서 잡히거나 정상 흐름처럼 보이지 않는다.
- **ERR-01.2** 예상할 수 있는 실패(없는 파일, 사용자 입력·파일의 형식 오류, 취소)는 계약 위반이 아니다. 값으로 돌려준다.
- **ERR-01.3** `ContractFailure.h`는 표준 라이브러리만 include하고, 모든 층이 include 경로로 쓴다(`ProjectReference` 없음). 이유: 도메인
  라이브러리도 Client·엔진에 의존하지 않고 쓰며, 나중에 폴더를 그대로 정적 라이브러리로 만들 수 있다.
- **ERR-01.4** 게임 로그도 같은 방식으로 둔다: 자기 안에서 끝나는 폴더(`YOUMU.Diagnostics/GameLog`, 표준 라이브러리와 Win32만), Client 값은
  `Session` 인자. 로그의 프로세스 상태(파일 핸들, 숨길 폴더 이름, 현재 파일)는 구현 파일 하나의 한 묶음에 둔 전역이다. 이유:
  crash 처리기가 맥락·할당 없이 써야 하므로 C 런타임 덤프·HRESULT처럼 어디서든 닿아야 한다(전역 상태 금지의 유일한 예외).
- **ERR-01.5** 기록은 링크 때 붙는 보고 함수 `ReportContractFailure`가 한다. 실행 파일마다 하나를 정의하고 런타임 등록은 없다. 이유: 전역
  가변 상태 없이 기록 방법을 프로그램이 정한다. 게임은 stderr·디버거와 엔진 `NoteCrashCause`에 넘겨, 덤프 comment와 로그의
  `crash cause:` 줄에 남긴다(빌림 검사 실패와 같은 경로).

상세: [CrashDiagnostics](../Features/CrashDiagnostics.md#덤프-파일). 검증: `TestContractReport`, `CrashDiagnosticsTests`의 `--crash-test=contract`(Debug·Release·QA).

## 2. 시간·파일·로딩·변환

### TIME-01 시간과 입력

구현: 구현.

- **TIME-01.1** 세션마다 `RhythmTimer` 하나가 QPC ↔ 차트 정수 us ↔ DSP 시각을 잇는다.
- **TIME-01.2** 판정은 Raw Input의 timestamp와 순서를 쓴다. 렌더 시각이나 프레임 delta로 대신하지 않는다.
- **TIME-01.3** 입력 시각 이전의 틱은 입력 직전 물리 상태로, 같은 시각의 틱은 입력 뒤 상태로 처리한다.
  프레임 끝의 snapshot을 과거 입력의 상태로 쓰지 않는다.
- **TIME-01.4** 한 action에 물리 키가 여럿이면 마지막 키를 놓을 때 유지가 풀린다.
  수락되지 않은 mapped 입력도 물리 상태와 입력 기록에 반영한다.
- **TIME-01.5** 각 action은 한 레인으로 가고, 여러 action이 한 레인을 나눠 쓸 수 있다. 세션 준비에서 레인 번호를 검증한다.
  라이브 입력과 되감기는 같은 레인 선택을 쓴다.
- **TIME-01.6** 음악과 미래 cue는 DSP로 예약하고, 직접 친 히트사운드는 판정 뒤 즉시 재생한다. 리플레이와 오토플레이의 히트사운드는
  미래 cue다([AUTO-01.12](#auto-01-오토플레이)).
- **TIME-01.7** Pause·seek 뒤에는 DSP 기준을 새로 잡는다. BPM·박자·효과 시각은 로딩 때 컴파일한다.
- **TIME-01.8** (구현 선택) DSP 기준점과 재생 위치는 같은 clock snapshot 추정값으로 읽는다. 예약 시각이 지났는지는 날 DSP clock과 비교한다.
- **TIME-01.9** 개별 오프셋은 패턴마다 저장하고 글로벌 오프셋에 더해 컴파일한다(osu!와 같음). 첫 노트 전에만 `+`/`-`로
  5 ms(Ctrl 1 ms, Shift 20 ms)씩 바꾼다. 재생 중인 음악은 두고 차트 시계만 옮긴다.
  - (사용자 결정) 채보 내용으로 찾는다. 채보를 다른 폴더로 옮기거나 복사해도 그 오프셋을 쓴다. 이유: Songs 폴더를 여러 개 쓰면 곡을 옮기는 일이 잦다.
  - (구현 선택) 채보를 고치면 같은 위치의 오프셋을 이어받는다.

상세: [Rules](../Features/Gameplay/Rules.md), [Audio](../Features/Gameplay/Audio.md).
검증: InputOrderingTests, PlayPauseTests, GameplayPauseTests.

### FMT-01 파일 형식과 편집 원본

구현: 구현(변환 도구 `FMT-01.24` 제외. 아직 옛 버전이 없다).

**형식**

- **FMT-01.1** YMM은 음악 정보, YMP는 플레이 노트·타이밍, YME는 이펙트·히트사운드를 소유한다. 효과 명령을 YMP에 섞지 않는다.
- **FMT-01.2** 원본의 마디·박자는 정확한 유리수와 안정 ID로 보존한다. 실행용 시간·구간·스크롤은 파생 데이터다.
  음수 delay로 가려진 구간도 원본을 지우거나 끝점을 옮기지 않는다.
- **FMT-01.3** 파서, 직접 DTO, 편집 저장은 같은 의미 검증을 쓴다. 실패한 수정·저장은 원본과 이력을 보존한다.
- **FMT-01.4** (구현 선택) 원본 Version, 목록 parser revision, 캐시 schema, 기록 DB schema는 별개다.
  문법·기본값·진단·목록 해석이 바뀌면 parser revision을, 캐시 배치가 바뀌면 cache schema를 올린다.
- **FMT-01.5** 곡·YMM·YMP·YME 파일에 해시나 곡 ID를 적지 않는다.
- **FMT-01.6** 곡 선택 미리듣기의 시작 위치는 YMP(난이도 단위) `Preview Time`이다. 없으면 처음부터다. 이미 가져온 곡은 그대로 두고
  채우는 도구는 만들지 않는다. 타이틀 플레이어는 쓰지 않는다. 이유: osu!처럼 난이도마다 미리듣기 지점을 가진다.
  동작: [곡 선택](../Features/SongSelect.md#미리듣기와-타이틀-플레이어).
- **FMT-01.23** YMM·YMP·YME의 형식 버전(`Version`)은 지금 셋 모두 1이다.
- **FMT-01.24** 형식은 계속 바뀔 수 있다. 형식을 바꾸는 PR은 그 형식의 버전을 올리고, 옛 버전 파일을 새 버전으로 바꾸는 변환 도구를
  함께 넣는다. 게임은 옛 버전 파일을 감지하면 바로 변환을 시작한다.
- **FMT-01.25** (구현 선택) 게임은 지금 버전만 읽는다. 버전이 다른 파일은 그 버전을 적은 오류로 거부한다.
  `Version`이 없으면 1로 본다.
- **FMT-01.7** YMM의 곡명·아티스트와 YMP의 난이도명·제작자에는 로마자 전용 줄이 있고 원어 바로 밑에 둔다
  (`Romanized Music Name`·`Romanized Artist`·`Romanized Pattern Name`·`Romanized Pattern Maker`).
  곡명·아티스트는 묶음에 한 줄이고 첫 원어 줄 밑이다. 제작자는 서로 다른 사람이라 저마다 한 줄이다.
  화면의 입력칸과 이름 목록도 원어 다음에 로마자다.
  옵션에서 로마자 표시와 첫 표기 표시를 고른다. 로마자 줄이 비면 이미 로마자인 표기가 대신한다.

**곡 폴더**

- **FMT-01.8** Songs는 곡 폴더 단위다. `Songs/<곡 폴더>/Music`에 YMM 하나와 음원, `Chart/<차트 세트>`에 YMP·YME, `BG`에 배경.
- **FMT-01.9** YMP는 YMM을 가리키는 항목이 없고 자기 곡 폴더의 `Music`에서 YMM을 찾는다. Songs 전체를 검색하지 않는다.
  `BG:`는 그 곡 폴더의 `BG` 기준이다. 예전 `Songs/Music`·`Songs/Patterns`·`Songs/BG` 배치는 읽지 않는다.
- **FMT-01.10** (구현 선택) 폴더 이름은 뜻을 해석하지 않는 관례다. YMM은 `<첫 아티스트> - <첫 곡명>`, 차트 세트는 `<첫 제작자> - <난이도명>`.
- **FMT-01.11** osu! 가져오기: YMM·음원 이름은 로마자 곡명(`Title`), YMP·YME 이름은 `Title [난이도명]`.
  새 곡 폴더 이름은 로마자 곡명 앞 4자 + 음원 바이트의 SHA-256 64자리다.
  이름이 규칙에 맞지 않는 곡 폴더도 똑같이 읽고, 기존 폴더의 이름은 바꾸지 않는다. [음원 식별](AudioIdentity.md)
- **FMT-01.12** 긴 경로는 켜지 않는다. Windows 한계를 넘을 이름은 줄이고 끝에 `...`를 붙인다.
- **FMT-01.13** 저장소의 Songs 폴더는 `Client/Assets/Songs` 하나다. Git은 폴더만 추적하고 안의 파일은 추적하지 않는다.
  빌드는 곡을 복사하지 않는다. 테스트는 AngelDream Handshaking의 실제 음원을 쓰고, 없으면 주 체크아웃에서 복사한다.
  도메인 CI에는 곡이 없어 곡이 필요한 시험을 돌리지 않는다.

**Songs 폴더**

- **FMT-01.26** Songs 폴더는 여러 개 둘 수 있다. 하나마다 이름과 경로 한 쌍이고, 폴더는 이름으로 고른다.
  - 이름의 기본값은 경로의 마지막 폴더 이름이고 고칠 수 있다.
  - 폴더를 종류로 나누지 않는다. 안에 무엇이 들었든 별, 드롭다운(게임·에디터), 순서가 모두 같다.
  - 이름은 대소문자를 무시하고 서로 달라야 한다. 이유: 이름으로 고르므로 같은 이름은 가릴 수 없다.
  - (구현 선택) 경로는 서로 다르고 하나가 다른 하나의 안에 있지 않아야 한다. 이유: 겹친 폴더는 같은 곡이 두 번 나온다.
  - 새 곡(osu! 가져오기)은 별을 붙인 폴더 하나에 넣는다.
  - (구현 선택) 목록에서 빼도 파일은 지우지 않으므로 묻지 않고 뺀다. 별이 붙은 폴더를 빼면 별은 남은 첫 폴더로 옮긴다.
    마지막 폴더를 빼면 게임의 기본 Songs 폴더가 들어온다. 이유: 폴더가 없는 상태를 두지 않는다.
  - (구현 선택) 지금 없는 폴더(뺀 드라이브)는 목록에 남기고, 그 폴더의 기록·오프셋·목록 캐시도 지우지 않는다.

**음원은 선택 항목**

- **FMT-01.14** YMM은 곡 정보만 나타낸다. 음원이 없어도 플레이·편집할 수 있다. 파일이 있어도 열리거나 디코드되지 않으면 없는 것과 같다
  (플레이·편집을 막지 않고 이유만 알린다).
- **FMT-01.15** 배경소리는 timer 0에서 재생하고, 일시정지해도 재생 위치를 기억하는 히트사운드의 한 종류로 다룬다.
- **FMT-01.16** 곡 길이는 timer 0부터 마지막 노트까지다. 플레이는 마지막 노트 3초 뒤에 끝난다.
- **FMT-01.17** 배경소리가 없으면 에디터 슬라이더는 마지막 노트 마디의 다음 마디에서 끝난다.
  그리드는 마지막 노트의 마디 뒤로 적어도 4마디까지 간다.
- **FMT-01.18** 노트 없이 울리는 자동 소리와 BMS 읽기는 보류다.

**곡 정보 고치기**

- **FMT-01.19** 에디터에서 YMM의 곡명·아티스트를 고쳐도 곡 폴더 이름과 YMM 파일 이름은 바꾸지 않는다.
  이유: 폴더 이름은 뜻을 해석하지 않는 관례이고(`FMT-01.10`) 기존 폴더 이름은 바꾸지 않는다(`FMT-01.11`).

**속도 효과**

- **FMT-01.20** YME의 속도 효과는 셋이다. BMS식 `#ScrollSpeed`(레인 전체 속도), 태고식 `#NoteSpeed`(노트마다 고정되는 속도),
  펌프잇업(PIU)식 `#OverallSpeed`(지금 시각의 값으로 화면의 모든 노트 간격을 함께 바꿈). 셋 모두 순간 변경과
  영역(From·To·Curve 보간) 변경을 한다. 화면 이름은 Scroll·Note·Overall이다. 동작: [YME 속도](../Formats/Yme.md#속도).
- **FMT-01.21** 옛 이름 `#ScrollSpeed Whole`·`#ScrollSpeed Separate`는 읽지 않는다. 대상을 붙인 속도 명령은 그 줄이 오류다
  (`ID-01.5`: 호환 별칭을 만들지 않는다).
- **FMT-01.22** (가정: 추천값에 사용자 이의 없음) `#OverallSpeed`는 0보다 큰 배율이고 기본 1이다. 플레이 옵션 Overall Speed(x·BPM)에
  곱한다. NSV는 속도 효과 셋을 모두 무시한다. 판정·기록에는 영향이 없다. 위치는 로드 때 정수 µs로 컴파일하고 프레임마다 지금
  시각의 값만 읽는다(적분하지 않음). 노트를 미리 준비하는 범위는 채보의 가장 작은 `#OverallSpeed`로 잡는다.

상세: [채보 형식](../Formats/README.md), [Timing](../Formats/Timing.md), [ResourceLoading](../Features/ResourceLoading.md),
[Assets](../Features/Assets.md). 검증: ChartParserTests, YmeEffectsTests(TestOverallSpeed), ChartReviewRegressionTests,
SongCatalogTests, GameplayJudgementTests(TestOverallSpeedSpacing).

### LOAD-01 로딩과 캐시

구현: 구현.

- **LOAD-01.1** 곡 목록과 플레이 세션 구성은 worker에서 한다. 게임 Update를 막지 않는다.
- **LOAD-01.2** (구현 선택) 목록은 메타데이터·노트 수·진단만 보관한다. 실제 세션은 현재 원본으로 다시 검증한다.
- **LOAD-01.3** (구현 선택) worker는 경로와 데이터만 소유한다. Scene·노드·엔진 observer를 캡처하지 않고, 최신 선택·루트의 결과만 게시한다.
  GPU·Canvas 등록은 Scene 스레드에서 한다.
- **LOAD-01.4** (구현 선택) 첫 입력음이 준비되기 전에는 플레이 화면을 보이지 않는다. 샘플·음악·이미지 준비를 기다린다.
  준비 실패는 오류·Pause·Retry로 알리고 시간만 먼저 흐르게 하지 않는다.
- **LOAD-01.5** 로딩 BG는 플레이 자원 준비보다 먼저 시작한다. 선곡에서 등록한 BG는 같은 handle로 첫 프레임부터 보이고,
  미등록 BG는 비동기로 준비한다. 이유: 플레이 화면에서 BG를 다시 만들 필요가 없다.
- **LOAD-01.6** (구현 선택) 목록 디스크 캐시는 원본에서 다시 만든다. 기록 DB는 그렇게 지우지 않는다.
- **LOAD-01.7** (구현 선택) 곡 목록은 검증이 끝난 곡·패턴을 탐색 중에 바로 더한다. 첫 로딩 전용 문구는 없다.
  곡이나 패턴이 아직 없으면 `NO DIFFICULTIES`다.
- **LOAD-01.8** (구현 선택) 읽힌 패턴은 탐색 중에도 선택·플레이·편집할 수 있다. 새 난이도 생성과 가져오기는 탐색이 끝난 뒤에 된다.
- **LOAD-01.9** (구현 선택) 부분·최종 갱신은 선택 경로·검색·필터를 보존한다. 가져오기 뒤의 갱신만 `CONV-01.13`을 따른다.
- **LOAD-01.10** 게임 밖(탐색기)에서 곡을 지우거나 되살리면 타이틀·곡 선택에 들어올 때와 게임 창이 다시 앞으로 올 때 Songs 폴더를 훑어
  지난 탐색과 다를 때만 다시 탐색한다. 폴더 감시(`ReadDirectoryChangesW`)는 두지 않는다. 이유: 사용자의 흐름
  (탐색기로 가서 지우고 돌아옴)을 handle·스레드 없이 잡고, 다시 읽기는 기존 탐색을 그대로 쓴다.
- **LOAD-01.11** (구현 선택) 로딩은 단계 사이에서 협력 취소한다(예외 없이, 취소된 결과는 버림). UI에서 join하지 않는다.
- **LOAD-01.12** 곡 목록의 바뀐 파일은 탐색이 만든 스레드 여러 개가 곡을 하나씩 꺼내 읽는다. 이유: 미리 나누면 큰 채보가 몰린
  스레드 하나를 나머지가 기다린다.
- **LOAD-01.13** (구현 선택) 읽기 스레드는 많아야 4개이고 논리 프로세서의 절반을 넘지 않는다. 이유: 메인 스레드·플레이 로딩·오디오가
  쓸 프로세서를 남긴다. 탐색 스레드 하나가 곡 순서대로 결과를 합쳐, 목록은 스레드 수와 상관없이 같다.
- **LOAD-01.14** 그림 파일은 엔진의 worker 스레드가 읽고, 다 읽히기 전의 그림은 그리지 않는다. 화면은 쓸 그림을 미리 골라
  준비하지 않는다. 쓰이고 있거나 엔진이 보관한 그림은 첫 프레임부터 보인다. 다 읽힐 때까지 기다리는 곳은 플레이 로딩
  (`LOAD-01.4`)과 곡 BG 교체(`LOAD-01.5`, `UI-01.5`)뿐이다. 이유: 화면마다 미리 읽을 그림을 고르고 그 소유를 따로 관리하면
  복잡해지고, 새 화면마다 같은 처리를 다시 해야 한다.
- **LOAD-01.15** 채보 난이도는 곡 선택에 있는 동안 고른 채보를 먼저, 나머지도 모두 하나씩 재어 저장한다. 플레이 중에는 재지 않는다. 배속은 지금
  Accelerate에 필요한 0.05 단위만 잰다. 모든 단위를 미리 재지 않는 이유: 채보 수천 개면 재는 데 하루 가까이 걸리고 파일이 1 GB를 넘는다.
  이유: 난이도 값의 쓸모는 목록에서 비교하고 고르는 데 있다.
- **LOAD-01.16** (구현 선택) 재기 큐와 값은 `YOUMUGame`이 소유한 `ChartDifficulties` 하나가 맡고, 전용 스레드 하나에서 잰다. 이유: 두 곡 선택
  화면이 같은 채보를 두 번 재지 않고, 긴 채보를 재는 동안에도 플레이 로딩이 밀리지 않는다. 메모리에는 채보마다 배속 하나의 값만 둔다. 이유: 배속을
  여러 번 바꿔도 메모리가 늘지 않는다.
- **LOAD-01.17** (구현 선택) 잰 값은 목록 캐시와 다른 파일에 채보 파일의 해시로 저장한다. 이유: 곡 폴더를 옮기거나 목록 캐시의 형식이 바뀌어도
  몇 시간 잰 값이 남는다. 1.00이 아닌 배속의 값은 같은 파일의 다른 표에 두고 스키마 번호를 올리지 않는다. 이유: 배속을 모르는 빌드가 같은 파일을
  지우거나 잘못 읽지 않고 함께 쓴다.
- **LOAD-01.18** 난이도 상세의 타법별 표는 목록의 값을 잴 때 함께 저장하고, 그래프는 타법을 고를 때 그것만 재며 저장하지 않는다. 이유: 표는 이미
  계산한 값이라 재는 시간이 늘지 않고, 그래프는 크기가 노트 수에 비례하지만 하나는 금방 재진다. 배속을 옮긴 표와 그래프는 저장하지 않는다.
- **LOAD-01.19** 그래프는 목록을 재는 스레드와 다른 스레드에서 보통 우선순위로 잰다. 요청이 겹치면 마지막 것만 남긴다. 이유: 긴 채보를 재는
  중에도 그래프가 바로 나오고, 목록에서 재던 것을 버리지 않는다.

상세: [ResourceLoading](../Features/ResourceLoading.md), [Audio](../Features/Gameplay/Audio.md).
검증: SongCatalogTests, MusicSelectViewTests, GameplayPauseTests.

### CONV-01 변환과 검증

구현: 구현.

- **CONV-01.1** 변환기는 파일 형식과 Taiko 노트 계약만으로 동작한다. Client·Scene·엔진·플레이 세션에 의존하지 않는다.
- **CONV-01.2** 변환기는 `.osu` 하나를 같은 이름의 YMM·YMP·YME로(`OsuTaikoConverter.exe`), YMP 하나를 같은 이름의 `.osu`로
  (`YmpToOsuConverter.exe`) 바꾸고, osu! 팩 폴더의 채보마다 아티스트·제목을 추측해 목록 파일로 쓰는(`OsuPackNames.exe`) 일만 한다.
  하는 일마다 exe를 따로 두고, 게임도 사용자도 그 exe를 실행해서 쓴다(예외: CONV-01.14).
  입력 옆이나 지정 폴더에 쓰고, 기존 파일을 덮어쓰지 않으며, 음원·배경을 열거나 복사하지 않고 `SongLayout`을 쓰지 않는다.
- **CONV-01.3** 변환기는 직접 고칠 수 있는 외부 라이브러리처럼 다룬다. 독립 저장소지만 Client 솔루션이 함께 빌드하고
  EXE를 게임 옆에 복사한다.
- **CONV-01.4** Client의 입력은 osu! 곡 폴더나 목록의 `.osu` 채보(CONV-01.15)다. 임시 폴더에서 변환하고, 사용자가 목록 창에서 고른 난이도만 Songs에 배치한다.
  이름 정하기, 음원·배경 복사, 같은 음원 재사용, Songs 잠금, 게시·되돌리기는 `OsuSongPlacement`가 한다.
- **CONV-01.5** (구현 선택) 검증 분담: 변환기는 입력·시간 계산·직렬화 왕복·참조 경로 안전성. `OsuImportValidation`은 배치 전에
  참조, 노트 행·원본 객체 수, 모드 세션 생성, 누락을 본다. 진단이 하나라도 있으면 그 난이도를 거절한다.
- **CONV-01.6** BPM 15 미만 구간은 BPM을 바꾸지 않고 노트 속도와 마디선을 원본에 맞춘다(Taiko는 개별 노트 속도,
  건반 모드는 스크롤 속도). 원본과 다를 수 있다는 알림창을 띄운다. 정확히 15는 BPM으로 적는다.
- **CONV-01.7** BPM·스크롤 속도·볼륨은 유효숫자 12자리로 반올림한다.
- **CONV-01.8** osu! 100/OK 폭과 YOUMU GOOD 폭을 맞춘다. JudgeLevel은 0.01 정밀도에서 가장 가까운 값이다.
  이 오차를 없애려고 형식 정밀도를 바꾸지 않는다.
- **CONV-01.9** 같은 음원(바이트 동일)은 폴더 이름과 무관하게 그 곡 폴더에 합류한다. 새 음원은
  `Songs/<Title 앞 4자><음원 SHA-256>`에 놓는다. 제목·아티스트가 같아도 음원이 다르면 다른 곡 폴더다.
- **CONV-01.10** 경로는 `Title`, 그다음 난이도명을 줄여 폴더 247자·파일 259자 안에 맞춘다. 줄여도 넘으면 그 난이도만 거절한다.
- **CONV-01.11** 배경은 가져온 곡 폴더의 `BG`로 복사한다. 기존·공유 파일과 충돌하면 기존 파일을 보존한다.
- **CONV-01.12** (구현 선택) +25 ms 보정, 격자, BG 좌표, 지원 범위는 변환기 문서의 계약을 따른다.
- **CONV-01.13** 가져오기가 끝나면 곡 목록의 포커스가 가져온 곡으로 가고, 난이도 목록 창 순서에서 처음 성공한 난이도를 고른다.
  다시 읽기가 그 곡을 목록에 넣는 순간 옮긴다(곡 먼저, 그 난이도가 들어오면 난이도). 검색어·필터·폴더 탭이 그 곡을 가리면
  비우고 All 탭으로 간다. 다시 읽는 동안 사용자가 포커스·검색·필터·탭을 바꾸면 따라가지 않는다. 하나도 들어가지 않으면 옮기지 않는다.
  이유: 가져온 곡을 목록에서 찾지 않고 바로 연다.
- **CONV-01.14** (사용자 결정) `.osu`는 YMP로 바꾸지 않고 바로 플레이할 수 있다. 노트의 시각은 격자에 맞추지 않은 원본 그대로다.
  - `.osu`를 읽는 규칙은 변환기 Core 한 곳에 두고 변환과 함께 쓴다. 게임은 그 라이브러리를 링크한다.
  - 게임은 `.osu` 파일을 읽기만 한다. 고치거나 지우지 않는다.
  - 어느 Songs 폴더에서든 태고 채보인 `.osu`가 게임 곡 선택에 곡으로 나온다(FMT-01.26). 에디터의 목록에는 나오지 않는다.
- **CONV-01.15** (사용자 결정) 목록의 `.osu` 곡은 우클릭 메뉴의 `Import`로 가져온다. 곡 카드에서는 그 곡의 채보 모두, 난이도 줄에서는
  그 채보만이다. 별을 붙인 Songs 폴더에 넣는다.
- **CONV-01.16** (사용자 결정) 목록의 `.osu` 곡은 osu! 팩의 곡도 곡명·아티스트·난이도명을 파일에 적힌 그대로 보인다.
- **CONV-01.17** (사용자 결정) `.osu`를 YMP로 바꿀 때 osu! 팩의 곡은 아티스트와 곡명을 추측해 넣는다. 목록의 `Import`와
  에디터의 폴더 가져오기 둘 다다. 팩이 아닌 곡은 파일에 적힌 이름이다.
  - (구현 선택) 추측은 변환기의 `OsuPackNames.exe`가 하고 게임은 그 목록을 `--names`로 넘기기만 한다. 채보 이름, 추측하지 못한 채보,
    빈 채보의 처리도 변환기의 규칙이다. 다른 곡의 이름은 가져올 때 읽고 목록의 캐시에 두지 않는다.

상세: [OsuImport](../Features/OsuImport.md), [EditorSongSelect](../Features/EditorSongSelect.md), [AudioIdentity](AudioIdentity.md).
검증: 변환기 단위·CLI 테스트, OsuImportValidationTests, MusicSelectViewTests, TestSongCatalogImportFocus, OsuChartLoadingTests, OsuPlayTests, OsuCatalogTests.

## 3. 판정·점수·HP

### GAME-01 RPG 포커스

기준: RPG의 `NoteUpdateTaikoMode`/`MoveTargetNote`. 구현: 구현(`YOUMU.Rhythm/Lane/Lane.cpp`).

- **GAME-01.1** 시간순 첫 미처리 노트가 포커스를 갖는다.
- **GAME-01.2** 포커스 노트가 LATE BAD이고 뒤에 GOOD 이상인 후보가 있으면 **입력이 없어도** 첫 후보로 옮기고,
  건너뛴 미처리 노트를 MISS로 확정한다. "입력이 있어야 옮긴다"로 되돌리지 않는다.
- **GAME-01.3** 후보 선택은 입력 유무·색과 무관하다. 입력이 오면 이미 선택된 노트가 그 색을 판정한다.
- **GAME-01.4** GOOD 후보가 없으면 포커스 노트를 판정 범위 끝까지 유지한다. 끝은 포함하고 그다음 us에 만료한다.
- **GAME-01.5** EARLY BAD는 포커스를 유지한다(배드말림 방지). 그 노트는 BAD다([GAME-05](#game-05-bad-복귀-판정)).
- **GAME-01.6** Roll·BigRoll이 목표 횟수를 다 채웠고 뒤 노트가 자기 GOOD 범위에 들면 **입력이 없어도** Roll을 Completed로 끝내고 포커스를 옮긴다.
  다 채운 Roll이 뒤 노트의 입력을 가져가 MISS로 만들지 않게 한다(배드말림 방지와 같은 이유). 후보는 위와 같은 방식으로 찾는다.
  - 다 채우지 않은 Roll은 테일까지 포커스를 쥔다. 채우는 입력은 Roll의 것이고, 같은 us의 다음 입력부터 뒤 노트로 간다.
  - 뒤 노트가 GOOD 범위 밖이거나 없으면 추가 타격은 테일까지 Roll이 받는다.
- **GAME-01.7** 성공 입력 하나는 노트 하나에만 간다. "앞 MISS + 뒤 HIT"는 정상 조합이다.
- **GAME-01.8** 그 밖의 진행 중인 롱노트 몸통과 확정된 헤드는 자기 테일·틱 규칙을 따른다. 후보의 실제 GOOD 프로필과
  Syncopation 확장을 쓴다. 일반 Update와 timestamp 입력이 같은 포커스 갱신을 쓴다.

**GAME-01.9** 필수 사례(레벨 50, 일반 노트 GOOD ±54.5 ms / BAD ±90 ms):

| 앞 / 뒤 노트 | 현재 시각·입력 | 결과 |
| --- | --- | --- |
| 0 / 100 ms | 60 ms, 입력 없음 | 앞 MISS, 포커스만 뒤로, HIT 없음 |
| 0 / 100 ms | 60 ms, 뒤 노트의 키 | 앞 MISS + 뒤 HIT 하나 |
| 동 0 / 캇 100 ms | 60 ms, 동 입력 | 앞 MISS, 캇에 포커스, 입력은 캇에서 거부 |
| 0 / 200 ms | 60 ms, 입력 없음 | 뒤가 GOOD 후보가 아니므로 앞 유지 |
| 0 / 200 ms | 90 ms / 90.001 ms | 앞 유지 / 앞 MISS |
| 0 / 0 ms | 0 ms, 입력 하나 | 안정 순서의 첫 노트만 HIT |

상세: [Rules](../Features/Gameplay/Rules.md). 검증: RhythmCoreTests(TestLaneFocusRules), RollFocusTests, InputOrderingTests, GameplayPauseTests.

### GAME-02 판정과 정확도

기준: RPG의 판정 기준. 구현: 구현.

- **GAME-02.1** JudgeLevel은 1.00~100.00, 0.01 단위, 기본 50. 범위는 50/L 배율이다.
  레벨 50의 반폭: MAX 4.5, PERFECT 9.5, GREAT 23.5, GOOD 54.5, BAD 90 ms.
- **GAME-02.2** (사용자 결정) MAX와 PERFECT는 100점이다. 그 뒤 타이밍 점수는 판정 경계 사이를 보간해 GREAT 끝 90점, GOOD 끝 0점이다. 정확도는 0.000001%p 정수 단위이고 그 아래는 버린다.
- **GAME-02.3** 유효 논리 노트는 모두 가중치 1이다.

| ID | 노트 | 정확도 |
| --- | --- | --- |
| GAME-02.4 | 큰·보라 | 두 입력을 각 1/2로 평균(Max Stroke 1의 큰 동·큰 캇은 GAME-02.16) |
| GAME-02.5 | 연타 | min(인정 입력 / 목표 입력, 1) |
| GAME-02.6 | 틱형 | 성공 틱 / 전체 틱 |
| GAME-02.7 | Buzz | 헤드 1/2 + 몸통 성공률 1/2. 몸통 틱이 없으면 헤드만 |

- **GAME-02.8** HUD는 확정된 노트의 평균, 최종 결과는 미처리 0점을 포함한 전체 평균이다.
- **GAME-02.9** (구현 선택) 정확도 없는 연타 입력에 타이밍 등급이나 오차 표본을 만들지 않는다.
- **GAME-02.10** 보라 노트는 큰 노트의 한 종류다.
- **GAME-02.11** 큰 노트의 판정 개수는 노트당 하나다. 두 타격의 **정확도 점수** 평균이 닿는 등급을 센다
  (`AccuracyRange::GradeForHits`). MAX와 PERFECT는 점수가 같으므로 MAX는 두 타격이 모두 MAX일 때만이고, 평균이 100점인데
  하나라도 PERFECT면 PERFECT다. 부호 있는 시간 오차의 평균이 아니다(-20 ms와 +20 ms가 MAX가 되면 안 됨).
- **GAME-02.12** BAD나 POOR가 있으면 그 하나만 세고, 둘 다 있으면 먼저 판정된 쪽이다([GAME-03](#game-03-poor)).
- **GAME-02.13** 한쪽만 치고 다른 쪽을 놓친 큰 노트는 MISS 하나, 정확도 0, HP는 MISS 감소다. Retire로 끝나도 MISS 하나다.
  early BAD만 있고 그 뒤가 없는 큰 노트도 MISS다.
- **GAME-02.14** 점수·HP·콤보는 노트가 끝날 때 한 번 반영한다. 판정 글자와 타이밍 표본은 타격마다 남는다.
- **GAME-02.16** (사용자 결정) Max Stroke 1이면 큰 동·큰 캇은 그림만 큰 일반 노트다. 한 번으로 끝나고 판정·점수·HP·소리·
  결과 집계가 Don/Kat과 같다. 두 손 동시 타격은 따로 다루지 않는다. 보라 노트와 Max Stroke 2~4는 바뀌지 않는다.
- **GAME-02.15** (사용자 결정) 두 기록은 점수가 높은 쪽이 더 높은 기록이다. 점수가 같으면 MAX 개수가 많은 쪽이다.
  SCORE 값에는 MAX 개수를 더하지 않는다. 이유: 정확도가 낮은 기록이 MAX 개수로 앞서지 않게 한다.
  - (구현 선택) MAX 개수까지 같으면 늦게 한 플레이를 위에 놓는다.
  - (구현 선택) 같은 점수를 가르는 판정은 모드가 정한다(`IPlayGameMode::TieBreakJudgement`, Taiko는 MAX). 개수는 기록과 함께
    저장한 판정 개수(`PlayJudgements`)를 쓴다.
  - (사용자 결정) 곡 선택의 기록 목록은 항상 이 순서다. 정렬을 고르는 버튼이나 옵션은 두지 않는다.
  - (사용자 결정) 플레이하고 곡 선택으로 돌아오면 기록 목록은 방금 저장한 기록이 있는 쪽을 한 번 연다.
    (구현 선택) 위치는 저장이 끝난 뒤 목록을 읽는 worker가 지금 필터의 목록에서 센다. 이유: 필터가 켜져 있으면 전체 순위와
    목록 안의 위치가 다르다.

상세: [Rules](../Features/Gameplay/Rules.md), [Results](../Features/Gameplay/Results.md), [SongSelect](../Features/SongSelect.md#기록-열).
검증: RhythmCoreTests, AccuracyTests, PlayResultTests, PlayOptionsTests(TestRecordOrder·TestRecordOrderPages),
MusicSelectViewTests(TestRecordDeletion·TestSavedRecordPage·TestLateSavedRecordPage).

### GAME-03 POOR

구현: 구현.

**뜻**

- **GAME-03.1** BAD는 타이밍이 맞지 않은 처리다(맞는 동작이 BAD 범위에 들어옴. early BAD, 늦은 BAD).
- **GAME-03.2** POOR는 동작이 맞지 않은 처리다. GOOD 이내에서 거부된 Press와, BAD 범위(노트 앞·뒤) 안의 다른 색 누름이다.
  예: 다른 색, 보라 노트에 같은 색 두 번, 큰 노트를 같은 키로 두 번. 다른 색 누름은 early BAD가 아니다.
- **GAME-03.3** POOR는 BAD의 한 종류다.
- **GAME-03.4** 키 해제와 판정 범위 밖 입력은 POOR가 아니다. 판정 규칙은 Debug·Release가 같다.
- **GAME-03.5** 타이밍을 판정하지 않는 노트(롤·풍선·뎅뎅·틱롤, 머리를 친 뒤의 Buzz)는 머리 앞 누름을 BAD로도 POOR로도 처리하지 않는다.

**처리**

- **GAME-03.6** POOR는 거부 이벤트다. 노트를 소비하지 않고 올바른 입력을 기다린다(배드말림 방지).
- **GAME-03.7** POOR가 된 일반·큰·보라 노트의 최종 정확도는 **노트 전체 0**이다. 큰 노트도 1/2이 아니라 전체 0이고,
  POOR 뒤 두 타격이 모두 MAX여도 0이다.
- **GAME-03.8** Buzz 헤드 POOR는 헤드만 0이다. 몸통을 모두 성공하면 최종 50%다.
- **GAME-03.9** POOR 개수는 노트당 1이다. 적색 키빔과 POOR 글자는 누를 때마다 보인다.
- **GAME-03.10** POOR가 된 노트는 GOOD 이상으로만 처리된다(POOR 복귀). BAD 범위의 맞는 색 누름은 BAD를 세지 않고 계속 기다린다.
- **GAME-03.11** POOR 복귀는 등급 글자(보라)를 보이지만 더 세지 않는다. 정확도 0, HP 감소, 콤보 0은 BAD 복귀와 같다.
- **GAME-03.12** POOR 뒤 놓치면 MISS가 아니라 POOR다.
- **GAME-03.13** POOR는 그 순간 콤보·HP를 바꾸지 않는다. 노트가 끝날 때 콤보 0, HP 감소를 반영한다.

**BAD와 겹칠 때: 먼저 판정된 쪽 하나만 센다**(일반·큰·보라·Buzz 머리 공통)

- **GAME-03.14** early BAD 뒤 POOR → BAD 하나. 그 POOR는 글자와 적색 키빔만 보인다. BAD는 노트가 끝나거나 Retire될 때 센다
  (Buzz 머리는 복귀 타격 때가 아니라 Buzz가 끝날 때).
- **GAME-03.15** POOR 뒤의 BAD 범위 누름 → POOR 하나.
- **GAME-03.16** early BAD만 있고 Retire → MISS.

**GOOD 이상만 받는 노트**(큰·보라·Buzz 머리)

- **GAME-03.17** 일반 노트처럼 BAD 범위 끝까지 기다린다(만료 = 노트 시각 + BAD 반폭). 늦은 BAD 구간에서 다음 노트가
  GOOD 범위면 포커스가 넘어가는 것도 같다.
- **GAME-03.18** 늦은 BAD 범위에서 친 맞는 색은 타격으로 받지 않지만 early BAD처럼 기록한다. 그 노트는 BAD이며
  놓쳐도 MISS가 아니라 BAD 하나다. 정확도 0, 콤보 0, HP 감소. 그 뒤의 POOR는 세지 않는다.

상세: [Rules](../Features/Gameplay/Rules.md), [HP](../Formats/Ymp.md#hp-게이지). 검증: AccuracyTests, JudgementSequenceTests.

### GAME-04 Buzz와 틱

구현: 구현.

- **GAME-04.1** 정상 처리한 헤드는 확정된다. 이후 입력은 몸통 틱이 대상이고 헤드의 판정·POOR·정확도를 바꾸지 않는다.
- **GAME-04.2** 반대 색을 유지한 틱은 `TickRejected`로 확정한다. 처리하지 못한 틱일 뿐이다(POOR 글자·개수·즉시 콤보 초기화 없음).
  잘못된 색을 놓고 올바른 색을 유지하면 이후 틱은 다시 성공한다. 실패 틱이 헤드나 이전 성공 틱을 0으로 만들지 않는다.
- **GAME-04.3** 헤드가 BAD·POOR(복귀 포함)면 헤드 점수만 0, BAD 1(또는 POOR 1), HP 감소, 콤보 0이다.
- **GAME-04.4** 헤드는 GOOD 이상인데 몸통 틱을 하나도 처리하지 못하면 헤드 점수는 남기고 MISS, HP 감소, 콤보 0이다.
- **GAME-04.5** 콤보는 Buzz 하나당 1이며 Buzz가 끝날 때 계산한다.
- **GAME-04.6** 예: 헤드 MAX, 몸통 9틱 중 6 성공 → 정확도와 HP 회복률 모두 `0.5×1 + 0.5×(6/9) = 83.333333…%`.
- **GAME-04.7** TickRoll·Buzz의 틱은 헤드 기준 유리수 격자이고, 정확히 정렬된 테일 틱을 포함한다. Buzz 헤드는 몸통 틱에 넣지 않는다.
- **GAME-04.8** TickRoll은 틱을 칠 수 있는 동안에만 포커스를 쥔다. 마지막 틱이 처리되거나 그 GOOD 범위가 끝나기 전에는 끝나지 않고,
  모든 틱이 정해지면 테일 전이라도 끝난다. 화면에는 테일까지 그린다. 범위는 그 노트의 `AccuracyRange`에서 읽는다(상수 금지).
- **GAME-04.9** Buzz 틱과 같은 시각에 필요한 색의 마지막 유지 키를 놓으면 그 틱은 실패다. 보조 키가 남으면 [TIME-01](#time-01-시간과-입력)을 따른다.
- **GAME-04.10** 정상 진행에서는 확정된 틱을 소급해 바꾸지 않는다. Rewind의 이력 복원은 [PAUSE-01](#pause-01-일시정지와-복원)이다.

상세: [Rules](../Features/Gameplay/Rules.md), [Timing](../Formats/Timing.md).
검증: AccuracyTests, BuzzReplayTests, InputOrderingTests, PlayPauseTests.

### GAME-05 BAD 복귀 판정

구현: 구현.

- **GAME-05.1** early BAD는 배드말림을 막으려고 포커스만 유지할 뿐 BAD다. BAD 처리는 BAD 1, 정확도 0, HP 감소, 콤보 0이며 늦은 BAD도 같다.
- **GAME-05.2** 콤보는 노트 처리가 끝났을 때 계산한다. early BAD·POOR는 그 순간 콤보를 바꾸지 않는다.
- **GAME-05.3** BAD 복귀(early BAD 뒤 같은 노트를 다시 쳐 GOOD~MAX): 아래가 보라로 물든 등급 글자, BAD 1(그 등급으로 세지 않음),
  정확도 0, HP 감소, 콤보 0.
- **GAME-05.4** early BAD 상태로 놓치면 글자 없이 BAD 1이다(MISS 아님).
- **GAME-05.5** POOR는 노트당 POOR 1이고 그 순간 HP 변화가 없다. POOR 복귀의 글자·정확도·HP·콤보는 BAD 복귀와 같다([GAME-03](#game-03-poor)).
- **GAME-05.6** 큰·보라 노트는 한 입력이라도 BAD면 노트 전체가 BAD다.
- **GAME-05.7** Buzz는 [GAME-04](#game-04-buzz와-틱)를 따른다. 결과·기록에 BAD 복귀 횟수를 따로 두지 않는다.
- **GAME-05.8** 저장된 기록은 다시 계산하지 않는다.

상세: [Rules](../Features/Gameplay/Rules.md), [Presentation](../Features/Gameplay/Presentation.md).
검증: JudgementSequenceTests(TestBadPoorSequences), AccuracyTests, PlayResultTests, HpGaugeTests, GameplayJudgementTests.

### GAME-06 한 레인의 롱노트 겹침

구현: 구현(플레이·미리듣기·에디터).

**로더 규칙**(손으로 쓴 YMP)

- **GAME-06.1** 한 레인에서 롱노트는 겹칠 수 없다. 롱노트는 길이 있는 노트 전부다(연타·큰 연타·틱롤·큰 틱롤·풍선·뎅뎅·Buzz).
  YMP에서는 `ActionType` 1(시작)·2(끝) 한 쌍이다.
- **GAME-06.2** Taiko는 레인이 하나라 종류가 달라도 모든 롱노트가 한 레인이다. 레인이 여럿인 모드는 레인마다 적용한다.
- **GAME-06.3** (구현 선택) 짝: 작성 순서(마디 위치, 같으면 원본 순서)에서 끝 줄은 같은 `KeyType`의 열린 시작 줄 중 가장 먼저 열린 것을 닫는다.
- **GAME-06.4** 겹침: 시각순(같으면 작성 순서)으로 앞 롱노트를 남긴다. 시작이 남은 롱노트의 끝 시각 **이하**인 롱노트를 끝 줄과 함께 뺀다.
  끝과 시작이 같은 시각이어도 겹침이다.
- **GAME-06.5** 빠진 롱노트와만 겹치는 롱노트는 남긴다. 예: A 0~4초, B 3~6초, C 5~8초 → B만 빠진다.
- **GAME-06.6** (구현 선택) 빠진 롱노트마다 시작 줄에 Warning을 남기고(메시지에 끝 줄 번호) 로드는 막지 않는다.
- **GAME-06.7** (구현 선택) 끝 줄이 없는 시작 줄은 플레이하지 않고 Warning을 남기며 채보 끝까지 레인을 차지한다.
  음수 delay로 끝이 시작보다 앞서는 롱노트는 경고 없이 빠지고 레인을 차지하지 않는다.
- **GAME-06.8** (구현 선택) 틱이나 기본 목표 횟수를 정확히 계산할 수 없는 롱노트([계산할 수 없는 줄](../Formats/Timing.md#계산할-수-없는-줄))는
  끝 줄과 함께 빼고 시작 줄에 Warning을 남긴다(메시지에 끝 줄 번호). 레인을 차지하지 않으므로 겹침은 남은 롱노트끼리 본다.
  에디터는 이런 롱노트를 새로 만드는 배치·속성 편집을 거절한다. 이유: 손으로 고친 줄은 그 줄만 무시하고 나머지를 불러오는
  규칙과 같고, 불러온 롱노트의 틱 계산이 실패하지 않아 그 실패를 프로그래밍 오류로 다룰 수 있다.
- **GAME-06.9** (구현 선택) 일반 노트(`ActionType` 0)는 이 규칙의 대상이 아니다. 남은 롱노트 안의 일반 노트는 무시한다.
- **GAME-06.10** (구현 선택) 남은 롱노트의 끝과 같은 시각(컴파일한 us)의 일반 노트는 안이 아니다. 줄 순서와 상관없이 플레이하고 Warning을 남긴다.
  에디터는 이런 노트가 새로 생기는 편집을 거절한다. 같은 시각의 두 노트는 롱노트를 먼저 끝내야 칠 수 있어 의도한 채보로 보기
  어렵지만, 이미 있는 채보는 맞게 플레이되어야 하기 때문이다. BPM·delay·마디 길이 편집은 노트가 아니라 시각을 바꾸므로
  막지 않는다.
- **GAME-06.11** (구현 선택) 파일은 고치지 않는다. 에디터는 빠진 롱노트를 문서에 두고 저장해도 남긴다. Compose의 보기와 예상 히트사운드는
  플레이처럼 빼고 보여 준다. 겹침을 만드는 배치·속성 편집은 거절하고, 빠진 롱노트 자리에 노트를 놓으면
  [EDIT-01](#edit-01-에디터)의 대체 규칙대로 함께 지운다.
- **GAME-06.12** (구현 선택) 플레이·미리듣기·에디터는 한 함수(`YOUMU.Chart/Model/Submodules/LongNotePairing`의 `ResolveLongNotes`)를 쓴다.
  무엇이 롱노트 끝점인지는 호출하는 쪽이 알려 준다.

**변환기 규칙**(가져오기는 진단이 있으면 거절하므로 겹침을 미리 만들지 않는다)

- **GAME-06.13** 격자에 맞춘 뒤 시작 시각 순서(같으면 원본 순서)로 만든다. 시작 위치가 이미 차지돼 있으면 그 오브젝트를 만들지 않는다.
- **GAME-06.14** (구현 선택) 일반 노트는 자기 시각을, 롱노트는 시작부터 끝까지(끝 포함)를 차지한다. 로더와 달리 일반 노트도 건너뛴다.
- **GAME-06.15** (구현 선택) 건너뛴 오브젝트는 아무것도 차지하지 않고, 앞 노트를 줄이지 않으며, 진단을 남기지 않는다.
- **GAME-06.16** 같은 위치는 `MusicalTimeline`으로 컴파일한 정수 us로 판단한다(부동소수 비교 없음).
- **GAME-06.17** (구현 선택) JSON v1의 `skippedObjects`가 건너뛴 수다. `OsuImportValidation`은 세션의 노트 수를 `sourceObjects - skippedObjects`와 비교한다.

상세: [Rules](../Features/Gameplay/Rules.md), [YMP](../Formats/Ymp.md), [ChartEditor](../Features/ChartEditor.md), [OsuImport](../Features/OsuImport.md).
검증: TaikoModeTests, EditorModeTests, JudgementRegressionTests, OsuImportValidationTests, 변환기 TestOccupiedPositionsSkipped.

### HP-01 HP 게이지

구현: 구현.

- **HP-01.1** (사용자 결정) 게이지는 Easy·Normal·Hard·Lunatic 네 가지이고 0~100%로 제한한다.

  | | Easy | Normal | Hard | Lunatic |
  | --- | --- | --- | --- | --- |
  | 시작 | 30% | 30% | 100% | 100% |
  | 노트 하나의 회복 | 180%p / N | 180%p / N | 0.225%p | 0.18%p |
  | 노트 하나의 감소 | 1695%p / N | 2820%p / N | 9%p | 18%p |
  | 성공 | 끝에 60% 이상 | 끝에 60% 이상 | 0%가 되지 않음 | 0%가 되지 않음 |

  Easy·Normal은 0%가 되어도 계속하고 회복한다. Hard·Lunatic은 0%가 되면 끝이고 회복하지 않는다.
  30% 이하에서 감소를 줄이는 규칙은 넣지 않는다.
- **HP-01.2** N = 총 유효 논리 노트 수. Easy·Normal의 회복·감소는 N으로 나누고, Hard·Lunatic은 노트 수와 무관하다.
  구성 요소의 가중치 합은 논리 노트당 1이다.
- **HP-01.3** 회복률: MAX~GREAT는 1. GOOD은 GREAT 바깥 경계(1)에서 BAD 경계(0)까지 위치로 보간한다.
  [GAME-02](#game-02-판정과-정확도)의 정확도 점수와 다른 함수다.
- **HP-01.4** 감소: timing MISS·BAD·POOR는 같은 양(그 게이지의 감소 × 가중치)이다. 최종 BAD도 MISS와 같은 양이다.
  채보마다 다른 체력 레벨은 없다(HP-02.2).
- **HP-01.5** POOR·early BAD는 발생 즉시 HP를 바꾸지 않고 노트가 확정될 때 반영한다. 큰·롤 노트는 완료 뒤, 틱은 결과 확정 때 반영한다.
- **HP-01.6** 등급 없는 성공 입력·틱은 자기 가중치의 100%를 회복한다. 처리하지 못한 비타이밍 연타·틱은 회복도 감소도 없다.
- **HP-01.7** Buzz 회복량 = 회복 × (0.5 × 헤드 회복률 + 0.5 × 몸통 성공률). 예: 헤드 회복률 0.5, 틱 40% → 회복 × 0.45.
  헤드 BAD·POOR는 헤드 가중치만 감소한다. 몸통 틱을 하나도 처리하지 못하면 끝날 때 몸통 가중치만큼 감소한다.
- **HP-01.8** 한쪽만 친 큰·보라 노트는 MISS 감소다. Retire는 HP를 바꾸지 않는다.
- **HP-01.9** (사용자 결정) Floating이 기본 옵션이다. 네 게이지를 함께 계산한다. 플레이 중에는 Lunatic을 보이고 0%가 되면 Hard,
  Hard도 0%가 되면 Normal을 보인다(Easy는 보이지 않는다). 끝났을 때 성공한 가장 높은 게이지(Lunatic > Hard > Normal > Easy)가
  결과이고, 모두 실패하면 Easy의 실패다. 결과 화면과 저장하는 곡선은 결과가 된 게이지의 것이다.
- **HP-01.10** 허용하는 미스 비율(고르게 놓쳤을 때 Normal 5%, Easy 8%)은 HP-01.1의 숫자를 정한 기준이며 성공 조건이 아니다.
  Hard·Lunatic의 숫자는 놓친 노트 하나를 회복하는 노트 수(40, 100)로 정했다.
- **HP-01.11** (사용자 결정) Floating이 아닌 Hard·Lunatic이 0%가 되면 남은 노트를 모두 MISS로 확정하고 그 자리에서 실패한다
  ([FAIL-01](#fail-01-실패-연출)). `Completed`이고 `Cleared`가 아닌 플레이로 기록하고, 음악은 결과 화면으로 넘기지 않는다.
  리플레이와 MP4도 같은 지점에서 끝난다. HP가 꺼진 플레이([PAUSE-01.11](#pause-01-일시정지와-복원))는 끝내지 않는다. 이유: 결과 화면·램프·기록 조건식의
  기존 규칙(DATA-01.2, UI-02.30)을 바꾸지 않고 실패로 보인다.
- **HP-01.12** 이 게이지들 이전의 기록은 그대로 둔다(`HpGaugeKind::Legacy`: 시작 0%, 60% 이상 성공). 클리어 여부와 곡선은 저장된
  값을 보이고 다시 계산하지 않는다. 램프는 Normal과 같은 색이다. 리플레이의 일치 검사는 그런 기록에서만 HP를 빼고 비교한다.

상세: [YMP의 HP](../Formats/Ymp.md#hp-게이지). 검증: HpGaugeTests, JudgementSequenceTests, GameplayJudgementTests.

### HP-02 HP 구조

구현: 구현.

- **HP-02.1** Scene이 한 플레이의 `HpGaugeSet`을 소유하고 세션이 빌려 판정 결과를 순서대로 넘긴다. `HpNoteShares`가 노트마다
  회복·감소의 몫을 한 번만 계산하고, 게이지(`IHpGauge`)는 그 몫으로 자기 퍼센트만 바꾼다. 보일 게이지와 결과가 될 게이지는
  `HpGaugeSet` 한 곳에서 고른다. 이유: 노트 규칙이 한 곳에 있어 모든 게이지가 같은 기준을 쓰고, 게이지를 더하기 쉽다.
  리플레이를 재생하는 세션은 게이지를 빌리지 않고 그 시도가 보인 것을 그대로 보인다.
- **HP-02.2** (사용자 결정) 채보에 HP 레벨이 없다. YMP의 `HP:` 줄은 값과 상관없이 무시하고 저장할 때 쓰지 않는다. osu! 변환도 쓰지
  않는다. 이미 있는 파일은 일괄로 고치지 않는다. 이유: 파일이 그대로여야 채보 버전이 같고 기록이 숨겨지지 않는다.
- **HP-02.3** (구현 선택) 유효 논리 노트가 0이면 플레이에 들어갈 수 없다. 에디터 Preview는 판정·HP 없이 보여 준다.
- **HP-02.4** 일시정지 메뉴나 Rewind가 HP를 끈다. 이전 값과 곡선은 남기고 Resume·Rewind·Retire에서 다시 계산하지 않는다.
  Retry만 시작 값·빈 이력·활성으로 시작한다. Debug의 역방향 탐색만 활성 HP의 값·이력을 다시 계산한다.
- **HP-02.5** 클리어는 마지막 판정 뒤, 결과가 된 게이지의 상태로 정한다(HP-01.9). HP 그래프는 실제 이력을 그리고, 사용한 조작만
  요약으로 겹쳐 보인다.
- **HP-02.6** 기록은 고른 옵션(`HpGauge`)과 결과가 된 게이지(`JudgedHpGauge`)를 저장한다. 번호는 0 Legacy, 1 Floating, 2 Easy,
  3 Normal, 4 Hard, 5 Lunatic이고 바꾸지 않는다. 스키마 9의 기록 DB는 지우지 않고 한 트랜잭션으로 스키마 10으로 올린다
  (옛 기록의 두 값은 0). 실패하면 9인 채로 남고 기록을 잃지 않는다.

상세: [YMP의 HP](../Formats/Ymp.md#hp-게이지). 검증: HpGaugeTests, GameplayJudgementTests, GameplayPauseTests, TestRecordSchemaUpgrade.

## 4. 플레이 기능

### PLAY-01 플레이 옵션

구현: 구현.

| ID | 옵션 | 의미 |
| --- | --- | --- |
| PLAY-01.1 | Overall Speed | 배율 또는 BPM. NSV(ignore scroll effects)는 YME 속도 효과 셋만 무시하고 음악·판정 시각은 그대로 |
| PLAY-01.2 | Metronome | 컴파일한 4분음표 박과 마디 강조 |
| PLAY-01.3 | Mirror | 작은 동/캇, 큰 동/큰 캇, 동/캇 Buzz를 반전. 보라·롤·풍선·뎅뎅은 그대로 |
| PLAY-01.4 | Random | 그룹 안의 **재배치 시도 확률**. 100%도 반드시 다른 색은 아님. 같은 uint64 시드는 같은 결과. 시드를 정하지 않으면(기본) 플레이마다 무작위로 뽑음. 롱노트는 한 번만 추첨 |
| PLAY-01.5 | Accelerate | 0.5~2.0x 또는 목표 BPM(Base BPM으로 나눈 배수). 판정 폭은 기본/배속이며 판정 프로필을 또 나누지 않음 |
| PLAY-01.6 | 음정 | BGM·HIT 음정 유지를 따로 선택 |
| PLAY-01.7 | JudgeLevel | 채보 기본값 또는 0.01 단위 덮어쓰기. 실제 사용 값을 결과·기록에 보존 |
| PLAY-01.8 | Max Stroke | Taiko 열마다 쓰는 할당 키 수 1~4, 기본 2. 넘는 키는 입력 없음. 1이면 큰 동·큰 캇이 일반 노트가 된다([GAME-02.16](#game-02-판정과-정확도)). 그 밖의 판정·점수는 같다 |
| PLAY-01.9 | Auto | 모드가 스스로 친다([AUTO-01](#auto-01-오토플레이)). 저장하지 않음 |

- **PLAY-01.10** 순서는 Mirror 다음 Random이다.
- **PLAY-01.11** 선택은 앱 실행 중 유지하고, 플레이 시작 때 값으로 복사한다. 정하지 않은 시드는 이때 하나를 뽑아
  그 플레이의 옵션에 넣고, 선택은 정하지 않은 채로 둔다. Retry·다시 시작·기록에서 다시 플레이는 그 플레이의 옵션·시드를 다시 쓴다.
- **PLAY-01.12** 원본 YMM·YMP·YME는 고치지 않는다.
- **PLAY-01.13** Play options는 화면 가운데 모달이다. 탭은 General(모든 모드의 옵션)과 고른 모드의 탭(그 모드의 옵션과 노트 배치 Mirror·Random)
  이다. 이유: 적용 범위로 나누면 새 모드를 더해도 General은 그대로이고, 한 화면의 항목이 줄어든다.
- **PLAY-01.14** 숫자는 숫자 상자로 넣는다. BPM과 x는 고른 채보의 Base BPM으로 서로 바꾼다(130 BPM 채보에서 x1.20 = 156 BPM).
- **PLAY-01.15** (구현 선택) 탭·옵션을 바꿔도 창 크기는 그대로다. 펼치고 접는 줄을 두지 않고, 꺼진 옵션의 값은 흐리게 그 자리에 둔다.
- **PLAY-01.16** Apply는 없다. `Done`·Esc·Enter가 전체 값을 검증·적용한다. 오류면 닫지 않고 마지막 적용값을 유지한다.
- **PLAY-01.17** Reset은 전체를 기본값으로 되돌리고 닫을 때 적용한다. 별도 취소·파일 저장은 없다.
- **PLAY-01.18** 패널의 Pitch 스위치(BGM, Hitsound)는 "음높이가 바뀐다"로 읽는다. 켜면 Accelerate만큼 음높이가 바뀌고 끄면 유지한다.

상세: [PlayOptions](../Features/Gameplay/PlayOptions.md). 검증: PlayOptionsTests, MusicSelectViewTests, GameplayPauseTests.

### AUTO-01 오토플레이

구현: 구현.

- **AUTO-01.1** 완벽하게 친 [리플레이](#data-01-결과와-기록)를 만들어 리플레이처럼 재생한다. 재생 코드가 하나로 남고, 이동·속도·정지를 따로 만들지
  않으며, 재생 중에 판단하는 것이 없어 결과가 언제나 같다.
- **AUTO-01.2** Roll은 끝날 때 모든 타격이 끝나는 일정한 속도로 친다. 첫 타격은 head, 마지막 타격은 tail이고 횟수가 1이면 head를 친다.
  Big roll·풍선·뎅뎅도 횟수가 정해져 있어 같은 규칙을 쓴다.
- **AUTO-01.3** 켜는 곳은 Play options의 General에 있는 `Auto` 스위치다. 끌 때까지 켜져 있고 배지에 하나로 센다.
- **AUTO-01.4** 끝나면 결과 화면을 보이고 랭크 원 바로 위에 `AUTO PLAY`를 표시한다.
- **AUTO-01.5** 중간에 Back이면 결과 없이 곡 선택으로 간다.
- **AUTO-01.6** 기록·리플레이·클리어·최고 점수를 저장하지 않는다.
- **AUTO-01.7** 결과의 Retry는 같은 옵션의 오토플레이다. 그래서 Replay 버튼은 끈다.
- **AUTO-01.8** 스스로 칠 수 없는 모드에서는 `Auto`가 꺼진 채이고 평소 플레이를 한다.
- **AUTO-01.9** 재생 중에도 개별 오프셋 -/+ 키를 받는다.
- **AUTO-01.10** 에디터 Preview의 자동 연주는 그대로 둔다.
- **AUTO-01.11** 리플레이는 지금의 글로벌·개별 오프셋으로 음악을 맞추고, 기록된 오프셋은 기록에만 둔다. osu!와 같다.
  판정은 기록된 차트 시각 그대로이고, 히트사운드·노트가 지금 오프셋에 맞춰 음악 위에 놓인다.
- **AUTO-01.12** 리플레이와 오토플레이의 히트사운드(빈 곳을 친 소리 포함)는 음악과 같은 DSP 시계에 소리마다 0.5초 앞서 예약한다.
  이유: 칠 시각을 미리 알므로, 프레임과 오디오 버퍼에 따라 음악과의 간격이 흔들릴 까닭이 없다. 게임이 0.5초 안으로 멈춰도 소리가 빠지지 않는다.
- **AUTO-01.13** (구현 선택) 그 소리는 채보를 여는 작업 스레드에서 기록된 단계를 한 번 더 실행해 모은다. 재생 중의 단계는 소리를 내지 않는다.
  이동·정지·속도·개별 오프셋 변경은 아직 나지 않은 소리를 취소하고 새 기준으로 다시 예약한다. `#Volume`은 소리마다 그 시각의 값으로 시작한다.

상세: [AutoPlay](../Features/Gameplay/AutoPlay.md). 검증: AutoPlayTests, ReplaySceneTests, ResultPresentationTests,
MusicSelectViewTests(플레이 옵션), JudgementRegressionTests, AllNotesGameplayTests, ReplayTests(TestReplayCues),
GameplayPauseTests(CheckReplaySounds), GameplayAudioRetirementTests(TestScheduled*).

### PAUSE-01 일시정지와 복원

구현: 구현.

- **PAUSE-01.1** 플레이 중 ESC는 그 QPC 시각까지 판정한다. 모든 레인에 다음 타겟이 없으면 바로 정상 종료 결과로 가고,
  남아 있으면 일시정지 메뉴를 연다. 이후 입력과 held 전이는 판정에서 뺀다.
- **PAUSE-01.2** Resume은 판정 상태를 유지하고 0~3초(기본 0.5초, 0초는 멈춘 시각) 앞에서 재개한다.
- **PAUSE-01.3** Rewind는 기본 4마디(조절 가능) 전의 마디 시작으로 가고 대상 시각 **이상**의 판정을 취소한다.
  이전 헤드·틱·물리 상태와 전체 입력·제어 마커는 보존한다.
  (사용자 결정) 재생은 대상 시각보다 Resume 값만큼 앞에서 시작한다. 그 자리에서 Resume한 것과 같은 카운트인이다.
  이유: 되감은 자리의 노트가 곧바로 나오지 않고 준비할 시간을 준다.
- **PAUSE-01.4** Resume 값과 Rewind 마디 수는 마지막 값을 Option.ini에 기억한다. 표시는 한국어 "n초"·"n마디", 영어 "ns"·"n bars"다.
- **PAUSE-01.5** 메뉴 행 이름은 아이콘과 이름이 함께 든 스킨 그림이다. 설명 글은 두지 않는다. 카드 폭은 시안(440)의 2/3다.
- **PAUSE-01.6** SKIP(osu! 방식): 첫 노트가 3초 이상 뒤면 시계가 흐르는 동안 첫 노트 2초 전으로 옮길 수 있다. Space(`[Controls] SkipKey`)나
  레인 아래 오른쪽 버튼으로 한다. Resume·Rewind와 같은 이동 경로를 쓰고 `Skip` 제어 마커를 남긴다. 판정·점수·HP·클리어 자격은
  바꾸지 않는다. 버튼은 스킨 그림 하나를 그대로 그리고 반투명은 그림의 알파다.
- **PAUSE-01.7** Retry는 자산을 재사용하는 새 시도다. Retire는 남은 논리 노트를 MISS·0점으로 확정하고 이미 확정된 점수는 그대로 둔다.
- **PAUSE-01.8** 재시작은 화면을 검게 페이드아웃한다(osu! 방식). 재시작 키를 누르는 동안 화면과 음악이 누른 시간만큼 어두워지고 작아진다.
  메뉴의 Retry는 0.3초 페이드 뒤 재시작한다. 새 시도는 페이드인 없이 보인다.
- **PAUSE-01.9** (구현 선택) 음악만 paused Voice로 유지하고 지나간 transient 샘플은 재개하지 않는다. 준비가 끝나면 음악과 시계를 같은 새 QPC·DSP 기준으로 시작한다.
- **PAUSE-01.10** ESC 메뉴 사용은 그 시도의 연습·클리어·HP 자격에 남고 Resume·Rewind로 복구되지 않는다.
  `CanUseHp`는 자격이며, 종료 HP 합격 여부와 함께 클리어를 정한다.
- **PAUSE-01.11** 일시정지 메뉴나 Rewind를 쓰면 HP 처리를 끈다. 이전 값·이력은 보존하고, Retry만 시작 값으로 다시 켠다.
  Floating의 네 게이지도 함께 꺼지고, 꺼진 플레이는 게이지가 0%가 되어도 끝나지 않는다(HP-01.11).
- **PAUSE-01.12** 간주 SKIP(간주점프): 노트 없는 구간이 `누르는 시간 + 도착 뒤 대기 + 2초`보다 길면 그 구간에서 SKIP 키나 버튼을
  누르는 시간만큼 누르고 있어 다음 노트 2초 전으로 옮길 수 있다. 누르는 시간은 실제 0.5초, 도착 뒤 대기는 PAUSE-01.6과 같은 2초다
  (Accelerate 1.0에서 4.5초 초과). 구간에서 새로 누른 것만 세고, 도중에 떼면 처음으로 돌아간다. 누르는 동안 버튼이 조금 커지고
  그림 모양대로 왼쪽부터 노란색으로 찬다. 이동 경로·`Skip` 제어 마커·판정 무변경은 PAUSE-01.6과 같다.
  이유: 긴 간주를 기다리지 않게 하되, 한 번 스친 입력으로는 넘어가지 않게 한다.
- **PAUSE-01.13** (사용자 결정) 카운트인 동안 친 입력은 그 구간 안으로 Rewind한 뒤의 판정에 쓰지 않는다. 카운트인이 끝난 뒤의 입력과
  카운트인 없는 Resume은 다른 입력과 같다. 이유: 카운트인 중의 입력은 이미 판정된 노트를 따라 친 것이라, Rewind로 되살아난 노트를
  치기도 전에 판정하면 안 된다. Rewind가 대상 시각 앞에 두는 카운트인(PAUSE-01.3)에도 같다.

상세: [Pause](../Features/Gameplay/Pause.md), [SKIP](../Features/Gameplay/Presentation.md#skip),
[Audio](../Features/Gameplay/Audio.md).
검증: PlayPauseTests, GameplayPauseTests(TestSkipButton, CheckSkip, CheckSkipStress), ResultPresentationTests.

### FAIL-01 실패 연출

구현: 구현.

- **FAIL-01.1** 플레이 화면의 상태는 Loading, Gameplay, Pause, Failing, Ending이다. 실패한 플레이는 Failing을 거쳐 1.8초 뒤
  결과 화면으로 간다. 클리어한 플레이와 Retire는 Failing 없이 바로 결과 화면으로 간다.
- **FAIL-01.2** 실패는 끝(또는 게이지가 끝난 곳)까지 간 플레이가 HP가 켜진 채로 결과가 된 게이지를 통과하지 못한 것이다:
  Floating이 아닌 Hard·Lunatic이 0%가 됨(HP-01.11), 곡 끝에 Easy·Normal이 60% 미만, Floating에서 Easy까지 실패.
  곡 끝의 실패는 마지막 노트 뒤 3초(모든 플레이가 기다리는 시간)를 기다린 다음 시작한다. HP가 꺼진 플레이(PAUSE-01.11)는
  실패가 아니다.
- **FAIL-01.3** Failing에 들어가는 순간 노트·시계·점수가 멈추고 결과가 확정된다. 그 뒤의 입력은 판정하지 않고 소리도 내지 않는다.
  음악은 0.05초 만에 줄여 끊고(갑자기 끊으면 나는 소리를 막는 길이) 실패 소리를 한 번 낸다.
- **FAIL-01.4** Failing에서 ESC와 Enter는 남은 연출을 건너뛴다. 재시작 키는 플레이 중과 같이 누르고 있으면 다시 시작하고,
  실패한 시도의 기록은 남지 않는다. 일시정지 메뉴는 열리지 않는다.
- **FAIL-01.5** 연출은 화면 베기다: 화면이 조금 어두워지고, 검광이 왼쪽 아래에서 오른쪽 위로 지나가고, 잠깐 멈춘 뒤 화면의 두 쪽이
  선을 따라 미끄러지며 벌어지고, `FAILED`가 같은 선으로 베인 채 나타난다. 온 화면이 밝아지는 것은 한 번, 16%까지다.
  시간과 거리는 [Presentation](../Features/Gameplay/Presentation.md#실패-연출)이 소유한다.
- **FAIL-01.6** 베이는 것은 플레이 화면뿐이다. 리플레이의 조작 띠, 토스트, 음량 표시, 오류 줄은 베이지 않고 그대로 보인다.
- **FAIL-01.7** 실패 소리는 스킨의 `InGame/Sounds/Fail.wav`이고 없으면 기본 스킨의 것이다. 히트사운드 음량을 따른다.
- **FAIL-01.8** 리플레이와 MP4는 같은 지점에서 같은 연출과 소리를 낸다. MP4는 그만큼 1.8초 길다. 리플레이는 키보드를 보지 않고,
  시간 막대를 옮기면 연출을 끝내고 그 자리에서 이어 간다. 연출의 길이는 재생 속도와 상관없고, 정지 버튼은 연출을 멈추지 않는다.
  이 게이지들 이전의 기록(HP-01.12)도 같은 규칙으로 실패를 보인다.
- **FAIL-01.9** 실패한 플레이의 음악은 결과 화면으로 넘기지 않는다(ARC-01.3).
- **FAIL-01.10** (구현 선택) 결과의 값은 Failing에 들어가는 순간 정해지고, 결과 객체는 Ending에서 꺼낸다. 이유: 재시작 키가
  같은 세션으로 다시 시작한다. 재시작 키를 누르고 있는 동안에는 1.8초가 지나도 결과 화면으로 가지 않는다.
- **FAIL-01.11** (구현 선택) 화면의 두 쪽은 그래픽 장치에서 만든다(`ScreenCut`): 플레이 화면의 Canvas를 그림 한 장으로 그리고,
  그 그림을 2픽셀 폭의 세로 조각으로 선까지 그려 위쪽과 아래쪽 두 장을 만든다. 장치에서 읽어 오지 않으므로 다음 프레임에
  준비된다. 그림을 만들 수 없는 렌더러에서는 화면을 그대로 두고 나머지만 그린다.
- **FAIL-01.12** (구현 선택) Debug 플레이는 실패하지 않는다(손으로만 끝낸다, DEBUG-01).

상세: [Presentation](../Features/Gameplay/Presentation.md#실패-연출), [Pause](../Features/Gameplay/Pause.md),
[Replay](../Features/Gameplay/Replay.md), [Audio](../Features/Gameplay/Audio.md).
검증: GameplayPauseTests(CheckFailing, CheckFailingReplay), GameplayJudgementTests, ReplaySceneTests, VideoExportTests.

### DEBUG-01 디버그 조작

구현: 구현. Release에서는 모두 꺼진다.

- **DEBUG-01.1** F9: 시간·노트 이동·음악을 멈춘다. 멈춘 채로 노트 입력·판정·히트사운드는 된다. ESC 메뉴 정지와 다르다.
  Space는 SKIP 키라 쓰지 않는다. F7(성능 표시)·F8(테스트의 재시작 키)과도 겹치지 않는다. F9를 연주 키로 정하면 연주가 이긴다.
- **DEBUG-01.2** 1/2 유지: 실제 1초당 차트 시간 -/+1초(Accelerate와 무관). 3/4 누름: -/+1 ms.
- **DEBUG-01.3** 현재 시각은 signed us와 소수 3자리 ms로 표시한다.
- **DEBUG-01.4** 뒤로 가면 대상 시각 이상의 판정을 취소하고 이전 이력을 복원한다. 과거 MISS 피드백·소리를 반복하지 않고,
  세션을 매번 새 시도로 초기화하지 않는다.
- **DEBUG-01.5** GOOD 우선 포커스는 정지 중 시간 탐색에도 적용한다. F9 재개는 음악 준비와 시계를 다시 맞춘다.

상세: [Debugging](../Features/Gameplay/Debugging.md). 검증: GameplayPauseTests, GameplayJudgementTests.

### PERF-01 밀집 틱의 표시와 소리

구현: 구현. 이유: 밀집 Buzz의 낭비를 줄이되 게임 규칙과 결합하지 않는다.

- **PERF-01.1** 노트 규칙은 틱마다 `NoteEvent`와 `AudioCueRequest`를 그대로 낸다. 판정·정확도·점수·콤보·HP와 틱 수는 그대로다.
  직접 친 틱 소리는 즉시 재생이다.
- **PERF-01.2** 그리기: 노트 뷰는 한 노트의 틱을 2 화면 픽셀 폭의 띠로 나누고 띠마다 처음 보이는 틱 하나만 그린다.
  화면 픽셀은 Canvas 배율을 반영한다. 2 px보다 넓게 떨어진 틱은 모두 그린다.
- **PERF-01.3** 소리: 같은 Sample voice를 다시 시작하는 즉시 재생 요청이, 믹서 시계(DSP clock)가 그대로인 동안 같은
  버스·음량·음높이로 다시 오면 보내지 않는다. 하나라도 다르면 다시 시작한다(마지막 요청이 남음).
  시계를 모르면(0) 항상 보낸다. 예약 재생은 대신 [PERF-01.5](#perf-01-밀집-틱의-표시와-소리)를 쓴다.
- **PERF-01.4** 두 규칙은 노트 뷰와 오디오 라우터의 일반 기능이다. Scene·Controller·Taiko 모드는 틱 밀도나 Buzz용 분기·상수를 갖지 않는다.
- **PERF-01.5** (구현 선택) 예약한 소리: 같은 소리 파일이 같은 버스·음량·음높이로 앞의 시작에서 5 ms 안에 다시 오면 예약하지 않는다.
  이유: 믹서 주기가 아니라 고정된 시간이라, 리플레이와 오토플레이가 어떤 오디오 버퍼에서도 똑같이 들린다.

상세: [Presentation](../Features/Gameplay/Presentation.md), [Audio](../Features/Gameplay/Audio.md).
검증: SampleRestartGateTests, ScreenMarkThinningTests, AllNotesGameplayTests, GameplayJudgementTests.

### AUDIO-01 히트사운드 채널

구현: 구현. 이유: 소리가 믹서에서 막 끝난 채널을 되감으면 그 타가 들리지 않는다.

- **AUDIO-01.1** 같은 소리 파일을 다시 칠 때 채널을 되감지 않고 새 채널에서 시작한다.
- **AUDIO-01.2** 소리 파일마다 채널 2개를 SwapChain의 버퍼처럼 한 타입(엔진 `SampleChannelRing`)으로 묶는다. 앞 소리의 꼬리는 이어진다.
  예약한 소리는 소리마다 voice를 따로 쓰고, 두 번째 뒤의 시작이 울리기 시작할 때 멈춘다. 들리는 것은 같다.
- **AUDIO-01.3** 게임플레이와 에디터 미리듣기가 같다. 판정·정확도·점수·HP와 cue 수는 바뀌지 않는다.
- **AUDIO-01.4** (구현 선택) 같은 믹서 주기의 같은 소리를 합치는 것은 링이 아니라 PERF-01(라우터)과 에디터 cue 합치기가 한다.

상세: [Audio](../Features/Gameplay/Audio.md). 검증: 엔진 `SampleChannelRingTests`·`--sample-channels`, GameplayAudioRetirementTests.

### AUDIO-02 소리 라이브러리와 어긋남 로그

구현: 일부(ASIO 출력은 미구현).
이유: 배포할 때 로고와 크레딧을 요구하지 않는 자체 오디오 엔진(PhantomAudio)만 쓴다.

- **AUDIO-02.1** 엔진 아래의 소리 라이브러리는 PhantomAudio 하나다. 고르는 옵션은 없다. FMOD는 쓰지 않는다.
- **AUDIO-02.2** FMOD가 있던 때의 `Option.ini`도 경고 없이 읽는다.
  - `Middleware`와 `DspBufferLength`는 값과 상관없이 지나친다.
  - `Output=ASIO`는 `Automatic`과 기본 장치로 읽고, 게임을 끝낼 때 그 값으로 저장한다.
  - 음량, 오프셋, 키를 비롯한 다른 값은 그대로다.
- **AUDIO-02.3** 플레이 중 음악이 들리는 위치와 차트 시각이 10 ms 넘게 벌어지면 게임 로그에 한 줄을 남긴다. 적기만 하고 시계는 고치지 않는다.
  되풀이되어도 로그가 넘치지 않게 한다.
- **AUDIO-02.4** (구현 선택) 줄은 2.5초 동안 이어진 차이만 적고, 적은 값에서 다시 10 ms 움직일 때마다 한 줄, 시계를 다시 이을
  때(시작·Resume·Rewind·이동)까지 8줄이다. 이유: 시계를 한 번 잘못 읽은 값과 흔들리는 장치가 로그를 채우지 않는다.
  엔진이 다듬은 clock은 mixer가 늦게 깬 뒤 2초 동안 한 wake 가까이 틀릴 수 있어, 그보다 길게 본다.
- **AUDIO-02.5** (구현 선택) MP4 내보내기도 게임이 쓰는 라이브러리로 섞는다. 이유: 듣던 소리와 만든 영상의 소리가 같은 곳에서 나온다.
- **AUDIO-02.6** 출력 지연은 자동으로 보정하지 않는다. 음악 시작 시각과 글로벌·개별 오프셋은 버퍼·장치와 상관없이 그대로이고,
  저장된 글로벌 오프셋은 프로그램이 바꾸지 않는다. 이유: 오프셋은 BGM과 히트사운드의 오프셋이다. 지연은 둘에 똑같이 걸리고
  플레이어는 들리는 히트사운드를 들리는 음악에 맞춘다.
- **AUDIO-02.7** 지금 출력의 지연은 옵션에 숫자(`Latency`)로 보이기만 하고 어떤 계산에도 쓰지 않는다. 출력이 알려 주지 않으면 `—`다.
- **AUDIO-02.8** 버퍼는 장치의 기본 버퍼(`Default`)에서 시작한다. 장치가 받는 길이만 목록에 보이고 고르면 바로 쓴다.
  - 목록은 `Default`, 여섯 길이 가운데 장치가 그대로 여는 것, 그 장치가 여는 가장 짧은 길이다.
    출력이나 장치를 바꾸면 그 장치의 목록이 된다. 이유: 여는 길이는 장치마다 다르다.
  - 저장한 길이를 지금 장치가 그대로 열지 못하면 실제로 열린 길이를 고른 줄로 보인다. 저장 값은 프로그램이 바꾸지 않고
    목록에서 고를 때만 저장한다. 그 길이를 여는 장치로 돌아가면 다시 그 길이로 열린다.
  - `Option.ini`의 `PhantomAudioBufferLength`는 `Default`와 1~65536 샘플을 읽는다(목록에 나올 수 있는 길이 전부).
- **AUDIO-02.9** 장치 목록은 `Default`로 시작하고 이름만 보인다(번호는 실행마다 바뀐다). `Default`는 고른 장치를 놓고 기본 장치로 간다.
- **AUDIO-02.10** `Strict clock sync`는 장치의 시계가 소리를 제자리에서 밀어냈을 때 다시 제자리로 옮기는 스위치다
  (엔진 `AudioSystem::SetClockCorrection`). 기본은 꺼짐이고, 고르면 바로 적용하고 저장하며 시작할 때도 적용한다.
  소리를 낼 수 없어 바꿀 수 없을 때는 흐리게 보이고 눌리지 않는다. 화면에 설명 문구는 두지 않는다.
- **AUDIO-02.11** 출력 목록에 `WASAPI Exclusive`(장치를 혼자 쥠)를 둔다.
  - 쥐지 못하면 공유 모드로 소리를 내고 안내 칸에 지금 있는 출력 대체 안내를 쓴다. 저장한 값은 `WASAPI Exclusive` 그대로다.
  - 게임 창이 다른 프로그램 뒤로 가면, 플레이 중이 아닐 때 장치를 놓고 그동안 공유 모드로 낸다. 돌아오면 다시 쥔다.
    이유: 앞에 있지 않은 게임이 다른 프로그램의 소리를 막지 않는다.
  - 쥐고 있는 때(창이 뒤에 있어도): 플레이 화면에서 채보가 진행 중일 때. 리플레이·오토플레이도 같다.
    놓는 때: 일시정지, 로딩, 결과, 곡 선택, 에디터(재생 중이어도).
  - (구현 선택) 창이 뒤로 간 지 0.5초 뒤에 놓는다. 놓고 쥘 때마다 장치를 다시 열어 소리가 잠깐 끊기므로, 잠깐 뒤로 갔다 오는 것으로는
    놓지 않는다. 다시 쥐는 것은 기다리지 않는다.
  - 시작·Resume은 놓았던 장치를 먼저 쥔 뒤에 두 시계를 읽는다. 준비 시간이 다시 여는 틈에 걸치지 않는다.
  - 플레이 중 장치를 잃으면 공유 모드로 기본 장치에 이어 낸다. 그 플레이 동안 다시 쥐지 않는다.
- **AUDIO-02.12** ASIO 출력은 PhantomAudio의 7단계에서 다시 넣는다. ASIO SDK 계약서의 서명 사본을 받은 뒤에 배포한다.
  그때까지 출력은 WASAPI(공유, 배제)뿐이다.

상세: [Audio](../Features/Gameplay/Audio.md#소리-라이브러리). 검증: OptionsPanelTests(TestFormerAudioEntries, TestBufferLengthEntries,
TestDeviceBufferOptions, TestClockSyncEntries, TestExclusiveOutputEntries, TestAudioDeviceHold), GameplayPauseTests(TestAudioDriftLog, Resume이 장치를 다시 쥠).

## 5. 결과·기록

### DATA-01 결과와 기록

구현: 구현(리플레이 데이터 파일 내보내기 제외).

- **DATA-01.1** 실제 시도의 정확도·판정·오차·그룹 통계·옵션을 결과로 넘긴다. 논리 노트 평균과 개별 입력 판정 개수의 분모를 섞지 않는다.
- **DATA-01.2** 결과 화면은 HP 판정이 가능한 정상 종료 실패만 HP 그래프 안에 표시한다. HP가 꺼진 완주는 실패도 클리어도 아니다.
  Retire는 종료 사유나 HP 곡선을 바꾸지 않는다. 게이지가 0%가 되어 끝난 플레이는 정상 종료 실패다(HP-01.11).
- **DATA-01.3** 롱노트 계열(롤·풍선·뎅뎅·틱롤·Buzz)은 타격·틱을 하나라도 처리하면 OK로 세고 콤보를 잇는다. 하나도 못 하면 MISS다.
  정확도·점수·HP와는 무관하다. 판정 글자는 처리 비율로 정한다(100% MAX, 99% PERFECT, 90% GREAT, 그 밖 GOOD).
  이 기준은 타이밍 점수(GAME-02.2)와 별개다.
- **DATA-01.4** 기록은 SQLite이며 게임 폴더의 `Data/Result/plays.sqlite3`다. `%LOCALAPPDATA%`의 옛 기록은 읽지 않는다.
- **DATA-01.5** (구현 선택) 조회 조건은 제한된 내부 조건 텍스트로 만들어 SQL 매개변수로 바인딩한다. 임의 SQL 실행으로 넓히지 않는다.
- **DATA-01.6** 리플레이는 입력·제어 로그만 저장하고 같은 채보로 다시 판정해 재현한다. 판정 코드가 하나로 남고, 저장한 것이 맞는지
  기록과 비교해 확인할 수 있다.
  - 기록되는 플레이 모두(Retire 포함)를 기록 DB 안에 기록과 함께 저장하고 함께 지운다.
  - YMP나 YME를 고치면 그 전의 리플레이는 재생하지 않는다. 그때의 채보는 보관하지 않고 채보 버전([DATA-01.15](#data-01-결과와-기록))으로만 확인한다.
  - 다시 판정한 결과가 기록과 다르면(규칙 변경 등) 재생하지 않는다. 게임 버전이 바뀌어도 같다.
  - 재생: Rewind로 취소한 연주는 보이지 않고 위치만 표시한다. 속도를 바꾸면 음높이도 함께 변한다. 이동은 시간
    단위이고 진행 막대를 끌어서 할 수 있다.
- **DATA-01.7** 기록에 SCORE·최대 콤보·결과 상세를 저장한다. 기록을 누르면 결과 화면을 다시 보고, 그 화면에는 Back, Retry, Replay가 있다.
- **DATA-01.8** 기록 필터: 옵션, 결과 상태(Completed·Cleared·Pause menu used), 범위, 시드, Max strokes(Any/1~4)를 지정한 것만 AND로 결합한다.
  미지정은 제한 없음이다. 끈 줄은 값을 남긴 채 조건에서 빠진다. 적용 전에는 조건이 바뀌지 않고
  닫기·Escape·Scene 숨김은 편집을 취소한다.
- **DATA-01.9** (구현 선택) 스키마는 10이다. 표는 `Plays`, `PlayModeOptions`, `PlayJudgements`, `Replays`, `PatternVersions`이다.
- **DATA-01.10** 모드에만 있는 옵션은 모드가 `IPlayGameMode::OptionDefinitions`로 선언하고 공통
  `PlayOptions::modeOptions`에 키로 담으며, 기록은 `PlayModeOptions` 줄로 저장한다(기록을 Taiko에서 분리).
  Play options·기록 필터·기록 줄은 현재 모드의 정의로 줄을 만든다.
- **DATA-01.11** 지금보다 낮은 스키마의 DB는 예전 점수·판정 규칙의 기록이어서 새 기록과 비교할 수 없다. 열 때 리플레이와 함께 지운다.
  옆에 남은 `plays.v<숫자>[ (<숫자>)].sqlite3`도 지운다.
- **DATA-01.12** 그 밖의 손상·미지원 버전 DB는 오류로 알리고 보존한다. 원본 음원·곡·스킨·설정도 사용자 데이터로 보존한다.
- **DATA-01.13** (구현 선택) 입력·제어 로그와 현재 가지의 최종 통계는 별개다. 취소된 입력도 로그에 남지만, 제어 마커를 무시한
  전체 재판정으로 통계를 다시 만들지 않는다.
- **DATA-01.14** 기록 목록 툴팁에 보이는 정보는 플레이를 저장할 때 상세와 따로 저장한다. 기록 페이지는 상세를 읽지 않고,
  상세는 기록을 열 때만 읽는다. 판정 개수의 이름과 순서는 그 플레이의 결과가 정한다(`IPlayResult::JudgementCounts`).
- **DATA-01.15** (사용자 결정) YMP나 YME가 바뀌면 그 패턴의 옛 기록을 보이지 않는다. 이유: 둘 다 패턴의 내용이어서, 예를 들어
  속도 변경이 더 어려워졌는데 옛 기록이 그대로 보이면 불공평하다.
  - 기록마다 채보 버전을 저장하고, 보이는 기록은 지금 버전의 것뿐이다. 기록 목록·최고 기록·랭크·통계·실력 측정·리플레이 등
    기록을 읽는 모든 곳이 같다.
  - 기록은 채보 내용(채보 버전)으로 찾는다. 채보를 다른 폴더로 옮기거나 복사해도 그 기록이 보인다. 이유: Songs 폴더를 여러 개 쓰면
    곡을 옮기는 일이 잦다.
  - DB에는 위치마다 지금 버전과 바로 이전 버전 하나의 기록만 남긴다. 이전 버전으로 되돌리면 그 기록이 다시 보인다. 더 오래된 버전의
    기록은 어느 위치도 그 버전을 남기지 않을 때 지운다. 파일이 지금 없는 위치도 센다. 이유: 뺀 드라이브의 채보가 돌아올 수 있다.
  - 이전 버전은 바로 전에 지금이었던 버전이다. 기록이 없는 버전은 이전 버전이 되지 않는다.
  - 채보 버전은 YMP·YME 파일 바이트의 해시다. 메타데이터나 공백만 바뀌어도 새 버전이고 YMM은 보지 않는다. 이유: 랭크시키기
    전에는 수정이 자주 일어나고 랭크시킨 뒤에는 수정이 일어나선 안 되므로 바이트 해시로 충분하다.
  - (구현 선택) `.osu`의 채보 버전은 파일 바이트의 해시와 읽는 규칙의 번호(`OsuReadingRevision`)로 정한다. 이유: 규칙이 바뀌면 같은
    파일이 다르게 플레이된다.
  - 판단할 수 없으면(파일 없음·잠김·파싱 실패) 바꾸지 않는다. 에디터 저장은 기록이 지워질 때만 먼저 묻는다.
- **DATA-01.16** v0.1부터 기록 형식이나 점수 규칙을 바꾸면 스키마를 올리고, 옛 기록을 옮기지 않고 지운다.
  예외: 스키마 9의 기록은 지우지 않고 스키마 10으로 올린다(HP-02.6). 판정·점수 규칙은 그대로이고 열 하나가 늘었을 뿐이다.
- **DATA-01.17** (사용자 결정) 결과 화면에서 리플레이를 MP4로 만든다.
  - 녹화하지 않고 60fps의 틱마다 그 시각의 화면을 창 밖에 그린다. PC 속도나 창 상태가 영상을 바꾸지 않고, 만드는 동안 결과 화면을 쓸 수 있다.
  - 결과 화면(버튼 제외) 0.8초, 겹침 0.1초, 실제 플레이. 크기는 누른 순간의 창 크기다. 되감아 취소한 연주와 멈춘 시간은 넣지 않는다.
  - Windows에 들어 있는 H.264·AAC 인코더를 쓴다. 배포에 더할 것이 없고, 인코더를 직접 넣어 배포하면 AAC 특허료가 첫 개부터 든다.
  - 버튼은 Replay 왼쪽, 진행은 그 자리에 보인다. 만드는 중에 나가려 하면 묻는다. 파일은 `Data/Videos`에 자동 이름으로 저장한다.
  - 음악·효과음은 설정한 비율로, Master는 100%로 넣는다.
  - 오토플레이는 결과 화면이 아니라 Play options의 Auto 카드에 있는 `Export Auto MP4`로 만든다. 영상의 차례와 형식, 나갈 때의 질문은 같다.
- **DATA-01.18** (사용자 결정) 기록 필터의 `Current options` 스위치를 켜면 지금 고른 플레이 옵션과 같은 기록만 보인다. 끄면 창의
  다른 줄대로다. 비교하는 것은 점수와 관련된 옵션뿐이다.
  - 비교함: Accelerate(배수), JudgeLevel(덮어쓰기 여부와 값), HP gauge, Mirror, Random(켜져 있으면 확률도, 시드를 정했으면
    시드도), 그 모드의 모드 옵션 모두, NSV. NSV는 점수 계산과 상관없지만 읽기 난이도가 달라져 비교한다.
  - 비교하지 않음: Overall Speed(단위와 값), Metronome, BGM·Hitsound 음정.

상세: [Results](../Features/Gameplay/Results.md), [PlayOptions](../Features/Gameplay/PlayOptions.md), [Replay](../Features/Gameplay/Replay.md),
[VideoExport](../Features/Gameplay/VideoExport.md).
검증: PlayResultTests, PlayPauseTests, ReplayTests, ReplayRecordTests, RecordVersionTests, MusicSelectViewTests,
ResultPresentationTests, ReplaySceneTests, VideoExportTests, EditorModeTests(TestEditorSaveRecordVersions).

## 6. 에디터

### EDIT-01 에디터

구현: 구현.

- **EDIT-01.1** `IEditorDocument`의 원본은 안정 ID·유리수 위치 트리이고 게임플레이 `INote` 상태와 분리한다.
  `IEditorMode`는 모드별 도구·배치·표시, Workspace는 공통 명령과 수명을 소유한다.
- **EDIT-01.2** 화면은 탭 단위다. `EditorView`는 셸(메뉴 줄·재생 줄·아래 줄)·공용 창(알림·곡선·찾기)과 `IEditorTab` 배열을 갖는다.
  탭 본문(Compose·Audio·Metadata)은 탭마다 다른 클래스·파일이다. 새 탭은 `IEditorTab`을 구현해 배열에 더한다.
- **EDIT-01.3** Undo/Redo는 32동작이다. 선택·다중 선택·복사·붙여넣기를 지원한다.
- **EDIT-01.4** Ctrl+V는 실제로 겹치는 노트만, Ctrl+Shift+V는 복사 영역의 공백까지 교체한다.
  클릭 배치도 겹치는 노트(롱노트는 통째로)를 대체하고 Undo 한 번으로 되돌린다.
- **EDIT-01.5** 실패한 배치·수정·저장은 원본·ID·dirty·Undo/Redo를 보존한다. 저장 전에 YMP·YME·tmp·bak 경로의
  정규화·대소문자·hardlink 별칭을 검사한다.
- **EDIT-01.6** 빈 모드나 미지원 모드를 Taiko로 대신 열지 않는다.
- **EDIT-01.7** (구현 선택) 실시간 뷰는 Base BPM과 시간축 줌으로 환산한 등속 시간축이다. YME 속도 효과(Scroll·Note·Overall)를 적용하지 않는다
  (같은 시간 차이는 BPM이 변해도 같은 거리). 원본 효과는 보존하고 플레이에서 적용한다.
- **EDIT-01.8** (구현 선택) 실시간 뷰에서 선택 도구로 빈 레인을 클릭하면 선택만 해제한다. 악보 뷰의 빈 그리드 클릭은 그 시각으로 이동한다.
- **EDIT-01.9** Test 플레이 화면과 직접 치는 테스트 플레이는 없다. 플레이 모습은 Compose의 보기 탭 `Preview`(읽기 전용)로 본다.
  `Preview`로 가는 단축키는 없다.
- **EDIT-01.10** Preview는 플레이 화면의 부품(BG·기어·노트·키·콤보·키빔·Highlight·처리 그림)을 그대로 쓰고, 에디터용으로 따로 그리지 않는다.
  노트 상태는 문서로 만든 플레이 세션에 오토플레이를 돌린 것이다. 그래서 규칙과 모양이 플레이와 한 코드다.
  점수·HP·판정 글자·타이밍 인디케이터는 없다. BG는 플레이와 같은 cover·offset·밝기다.
- **EDIT-01.11** 세션은 프레임 밖(차트 작업 스레드)에서 다시 만들고, 이어지는 편집이 멈춘 뒤 한 번 만든다. 느린 PC에서 큰 채보의 편집이
  프레임을 끊지 않게 하려는 것이다. 다시 만들기를 끄는 `Live` 스위치가 있고 설정에 저장한다.
- **EDIT-01.12** 에디터 재생 배속(0.25~2.0, 음높이도 변함)은 모든 탭 공통이다. 일반 Accelerate 범위와 YMP 형식과는 무관하다.
- **EDIT-01.13** (구현 선택) 실시간 레인의 Spacing은 25~400%(처음 50%, 100%가 게임과 같은 간격)다. 그리드·스냅·효과 그래프가 함께 따른다.
- **EDIT-01.14** Beat 눈금 1/N은 온음표의 1/N이다(YMP 위치와 같은 단위, 1/4 = 4분음표). 눈금은 마디선마다 다시 시작한다.
  마디가 YMP의 박자·타이밍 변경 단위라(osu! 타이밍 포인트도 마디가 됨) 한 칸이 늘 그 자리 BPM의 음표 길이가 된다.
  마디 중간의 BPM 변경은 온음표 길이를 바꾸지 않으므로 눈금을 다시 시작하지 않는다. 위치 표시는 이동과 같은 눈금·반올림이고 분수는 약분한다.
- **EDIT-01.15** (구현 선택) 새 난이도는 파일 없는 초안으로 Metadata에서 시작하고 Create가 처음 파일을 쓴다.
  위치는 고른 곡 폴더의 `Chart/<첫 제작자> - <난이도명>`이다.
- **EDIT-01.16** (구현 선택) Preview의 플레이 세션은 `Preview` 보기에서만 다시 만든다. Realtime·Score에서 편집하는 동안은 만들지 않고,
  `Preview`로 오면 그때의 문서로 한 번 만든다. 느린 PC에서 편집마다 세션을 만드는 비용을 없애려는 것이다.
  `Preview`에서는 도구가 꺼지고 효과 그래프·목록·Inspector는 쓸 수 있다.
- **EDIT-01.17** Compose Realtime의 가운데 위(경계 위, Tools와 Inspector 사이)는 마우스로 노트를 놓고 지우는 노트 수정 영역이다.
  눈금자 아래의 노트 줄은 없고 그 자리는 효과 영역이 차지한다. 효과(속도 등) 행은 그 아래에 그대로 있다.
- **EDIT-01.18** 게임 모드에 따라 에디터의 형태가 달라질 수 있다. 수정 영역의 형태는 모드가 정하고(`IEditorMode` 구현을 바꿔 끼움),
  공통 코드는 가운데 위의 사각형만 넘기며 모드별 분기가 없다. Taiko의 수정 영역은 왼쪽에서 오른쪽으로 가는 가로 레인이고
  노트가 크며 파형이 없다. Taiko의 악보 뷰는 그대로다.
- **EDIT-01.19** (구현 선택) Taiko 레인의 노트 지름은 70(일반)·105(큰)이고 판정원과 현재 시각 선은 영역 왼쪽에서 105에 고정한다.
  눈금자는 수정 영역에 보이는 구간을 금빛 틀로 표시한다(모드가 알려 준 시작·끝 시각). Notes·Spacing은 Tools 아래에 둔다.
- **EDIT-01.20** 효과 행 머리에서 Speed(Scroll · Note · Overall)와 Zones(Syncopation · Highlight · Bar lines)는 종류마다 한 줄씩,
  3줄을 차지한다. 머리는 모두 10줄이다. 줄을 누르면 그 종류가 편집 대상이 된다.
- **EDIT-01.21** 에디터 위쪽 줄의 곡 제목·난이도명·게임 모드는 모두 화면 오른쪽에 붙인다. 메뉴(File·Edit·View)와 화면 탭은 왼쪽 그대로다.
- **EDIT-01.22** (구현 선택) 아티스트는 제목 옆에 붙어 함께 옮기고 순서(제목 · 아티스트 [난이도], `New`, 저장 안 함 점)는 그대로다.
  점이 숨어도 자리를 지켜 저장할 때 이름이 움직이지 않는다. 이름이 탭과 모드 표시 사이에 다 들어가지 않으면 탭 바로 뒤에서 시작하고
  뒤쪽이 좁아진다.
- **EDIT-01.23** 효과 영역은 항목 6개(Timing, Speed, Volume, Audio FX, Hit sounds, Zones) 사이에만 가로줄로 나눈다. 줄은 줄 머리부터
  그래프 끝까지이고 행 순서를 바꾸면 따라간다. 색과 두께는 테마 한 곳이다.
- **EDIT-01.24** 효과 행 머리에서 현재 위치(커서, 재생 중이면 흐르는 시각)에 어떤 효과가 적용되어 있는지 확인할 수 있다. 10줄 모두
  그 시각의 값을 보인다.
- **EDIT-01.25** Metadata 탭 맨 왼쪽의 Song 칸에서 그 곡의 YMM(곡명·로마자 곡명·아티스트·로마자 아티스트·태그·음원)을 고친다.
  값 하나를 고치는 것이 편집 한 번(Undo 한 번)이고, Save가 YMP·YME와 함께 YMM을 쓴다. 셋 중 하나라도 쓰지 못하면 아무것도
  바꾸지 않는다. YMM은 곡의 모든 난이도가 함께 쓰므로 한 난이도에서 고치면 모두 바뀐다. 이유: 곡 정보를 에디터에서 고친다.
- **EDIT-01.26** (구현 선택) 곡명·아티스트는 Chart by처럼 한 줄 요약과 목록 창이다. 아티스트 목록은 Role·Name 열이고 Role은
  YMM 키의 낱말이다(`Artist Vocal:`의 `Vocal`, 숫자 키는 Role 없음). 음원은 곡 폴더 `Music` 안의 경로만 받는다.
  Save는 YMM 값이 파일과 다를 때만 YMM을 쓰고, 그때 읽을 때 무시하던 줄(`Artist Count`, 모르는 항목)은 남지 않는다.
- **EDIT-01.27** Metadata의 BG 위치는 옵션의 화면 위치와 같은 방식으로 고친다: BG 미리보기의 그림을 직접 끌기, X·Y 숫자 칸, Center(0, 0).
  끌기는 뗄 때 편집 한 번(Undo 한 번)이고 끄는 중 Escape는 원래 자리다. 끌기 계산은 두 화면이 한 부품(`PositionDrag`)을 쓴다.
  좌표 규칙과 파일 형식은 그대로다.
- **EDIT-01.28** (사용자 결정) `Effect file`이 빈 YMP를 저장할 때 같은 이름의 YME가 이미 있으면 그 파일은 그대로 두고, 비어 있는 다른 이름으로
  저장하고 YMP에 그 이름을 적는다. 이유: YMP가 가리키지 않는 YME는 읽지 않으므로, 덮어쓰면 손으로 만든 효과가 말없이 사라진다.
- **EDIT-01.29** (사용자 결정) 게임 창을 닫으면(Alt+F4, X) 묻지 않고 저장하지 않은 편집을 버린다. 에디터에서 나갈 때(Back·Esc)는
  Discard·Cancel·Save를 묻는다.
- **EDIT-01.30** (사용자 결정) 바꾼 것이 없으면 저장을 눌러도 파일을 그대로 둔다. YMP·YME·YMM을 따로 보고 바뀐 파일만 쓴다. 이유: 채보 버전은
  파일 바이트의 해시(DATA-01.15)라, 옛 형식의 파일을 그대로 다시 쓰기만 해도 기록이 숨겨진다.

상세: [ChartEditor](../Features/ChartEditor.md). 검증: ChartEditorTests, ChartReviewRegressionTests, EditorModeTests,
TestChartSongEdits, EditorFoundationTests(TestMetadataSong).

### EDIT-02 오디오 뷰

구현: 구현. 목표: 스펙트로그램을 보고 offset을 1 ms 단위로 맞출 수 있어야 한다.

- **EDIT-02.1** (구현 선택) 실시간·오디오 뷰는 같은 Space·휠 탐색을 쓴다.
- **EDIT-02.2** 확대한 파형·스펙트로그램은 개요 이미지를 늘리지 않고 원본 PCM을 다시 조회·분석한다.
  원본 min/max 파형 피라미드와, 화면 구간·픽셀 해상도의 비동기 STFT 타일 캐시를 쓴다.
- **EDIT-02.3** (구현 선택) 호스트가 엔진의 공통 PCM reader를 주입하고 `YOUMU.Editor`는 분석만 소유한다.
- **EDIT-02.4** (구현 선택) 타일의 FFT 창은 보이는 범위를 따라 줄인다(열의 약 4배, 32~2048점). 각 대역은 자기 주파수 4주기 이상을 유지한다.
  창 길이는 분석이 정하고 View와 컨트롤러는 모른다.
- **EDIT-02.5** (구현 선택) 색은 16단계다. 타일마다 픽셀 이미지 하나로 그린다(슬롯이 없으면 사각형). 완료한 타일은 8비트로 32 MiB까지 보관한다.
- **EDIT-02.6** (구현 선택) 음악 재생과 분석은 같은 유효 PCM의 sample 0을 쓴다. MP3 패딩은 공통 디코더에서 한 번 제거하고 의도된 무음은 보존한다.
  분석 한계를 감추려고 시간 보정을 덧붙이지 않는다.

상세: [ChartEditor](../Features/ChartEditor.md), [Audio](../Features/Gameplay/Audio.md).
검증: EditorAudioAnalysisTests, EditorAudioAnalysisIntegrationTests, EditorAudioViewTests.

## 7. 화면·UI

### UI-01 화면과 키 설정

구현: 구현. 화면 배치는 [UI-02](#ui-02-ui-리디자인)가 기준이고, 여기는 화면이 지켜야 할 동작이다.

**곡 선택**

- **UI-01.1** 노트 수는 기본 플레이 세션의 논리 노트 객체 수다. 롱노트의 머리·꼬리 행이나 틱을 따로 세지 않는다.
  목록 표시와 노트 수 필터가 같은 값을 쓴다. 셀 수 없으면 `—`이고 노트 수 필터에서 빠진다.
- **UI-01.2** (구현 선택) 상세에 JudgeLevel(소수 둘째 자리), 변속 BPM 범위, 길이, 배경을 표시한다. 목록 행은 제목·아티스트다.
- **UI-01.3** 선택 채보의 정적 BG를 선곡·플레이·결과 화면 전체 배경으로 쓴다. 원본 비율을 유지한다. 채보 오프셋은 로딩·플레이·결과만
  적용하고 선곡은 가운데에 둔다.
  BG가 없거나 읽기 실패면 스킨 배경이다. 곡 목록에 BG 썸네일은 없다.
- **UI-01.4** BG는 osu!처럼 오프셋 없이 화면을 덮는 크기로 맞춘 뒤 오프셋만큼 옮긴다. 옮겨서 드러난 가장자리는 검다.
  이유: osu!에서 가져온 채보의 BG가 osu!와 같은 자리에 보여야 한다.
- **UI-01.5** 곡 선택에서 BG가 바뀌면 osu!처럼 교차 페이드한다. 노드 두 개를 번갈아 쓰고, 새 그림은 다 읽은 뒤에만 보이던 그림 위로
  나타난다. 읽는 동안에는 보이던 그림이 남는다. 이유: 그림을 읽는 동안 BG가 비면 화면이 깜빡인다.
- **UI-01.6** (구현 선택, 난이도명은 사용자 결정) 검색: 곡명·아티스트·난이도명의 모든 표기와 곡·패턴 태그를 대상으로,
  공백으로 나눈 단어의 AND 부분 일치다.
  대소문자와 단어 순서를 무시하고, 단어가 다른 필드에 나뉘어도 일치한다. 곡 단위로 적용하며 패턴 목록은 자르지 않는다.
- **UI-01.7** (구현 선택) 검색 입력은 Windows Unicode 편집기다(IME·커서·선택·붙여넣기). 조합 중의 Enter/Escape와 편집 중의
  방향키·공백은 Scene 명령이 아니다.
- **UI-01.8** Base BPM 정렬: 각 곡 첫 패턴의 기본 BPM 오름차순. 동률은 catalog 순서, 값이 없으면 마지막. 선택 곡의 포커스를 보존한다.
- **UI-01.9** (구현 선택) 곡명·아티스트·제작자의 복수 표기는 등록 순서대로 여러 줄이다. 넘치면 칸 안에서 스크롤한다(한 줄 합치기·마키 없음).
- **UI-01.10** 필터: 별도 창에서 모드와 노트 수·기본 BPM·JudgeLevel·난이도·채보 길이 범위, 태그 하나를 고른다.
  줄마다 스위치가 있어 값을 남긴 채 끌 수 있다. 한 패턴이 모든 조건을 만족해야 하고 일치하는 패턴만 보인다.
  빈 경계는 무제한, 양 끝 포함, 적용 전 편집은 취소할 수 있다.
- **UI-01.11** 목록의 난이도는 모노버즈를 쓰는 플레이를 전제로 한 최종 난이도(기본)나 피지컬 난이도다. 기준 타법을 고르지 않으면 키보드의 여러 타법 중 가장
  낮은 값이고, Max Stroke가 1이면 스트로크 1의 타법만, 2~4면 더블스트로크 타법까지 본다. 채보의 JudgeLevel과 지금 Accelerate의 배속으로 잰다. 재지 않은
  채보, 노트 없는 채보, 태고가 아닌 모드는 `—`이고 0으로 읽지 않는다.
  - 기준 타법은 옵션 서랍의 `Taiko` 분류에서 고른다(`Difficulty style`): 도구(`Keyboard` 기본, `Drum`)와, `Easiest`(기본)나 그 도구의
    타법 하나다. `Easiest`는 그 도구의 타법 중 가장 낮은 값이고 Max Stroke를 따른다. 타법을 고르면 Max Stroke와 상관없이 그 타법의
    값이다. 도구를 바꾸면 `Easiest`로 돌아간다. 곡 목록, 난이도 줄, 여섯 기준의 툴팁, 난이도순 정렬, Difficulty 필터, 로딩과 결과의 값이
    모두 따른다. 바꾸면 곧바로 반영하고 다시 재지 않는다.
  - (구현 선택) 고른 타법은 번호가 아니라 측정기의 이름으로 저장하고, 모르는 이름은 `Easiest`로 읽는다. 이유: 측정기의 타법 목록이
    바뀌어도 고른 타법이 다른 타법이 되지 않는다.
  - 보이는 값은 옵션에서 고른다. 단위는 레벨(기본)이나 SR 스케일, 기준은 퍼펙트·풀콤보·99·96(기본)·90·85%다. SR 스케일은 측정기의 값을
    osu! 별과 비슷한 크기로 바꾼 값이고 osu!taiko의 식이 아니다. 어느 기준에도 같은 식을 쓴다.
  - (사용자 결정) 옵션 `Difficulty type`에서 최종(`Total`, 기본)이나 피지컬(`Physical`)을 고른다. 기준 타법이 `Easiest`면 피지컬은 그 기준의
    최종 난이도가 가장 낮은 타법의 피지컬이고, 피지컬이 가장 낮은 타법의 값이 아니다. 최종이 같으면 상세 패널에서 위에 있는 타법이다. 타법을
    고르면 그 타법의 피지컬이다. 난이도가 보이는 모든 자리와 정렬·필터가 고른 값을 쓰고, 상세 패널은 언제나 세 값을 모두 보인다.
  - (사용자 결정) Accelerate를 고르면 난이도도 그 배속의 값이다. 0.05 단위로 채보마다 재어 저장하고, 그 사이의 배속은 가장 가까운 단위의 값을 옮긴
    근삿값이다(1.07은 1.05에서). 1.00의 값은 배속이 없을 때와 같다. 식은 [채보 난이도](../Features/Difficulty.md#배속)에 있다.
  - 기록을 연 결과 화면의 난이도는 그 기록의 Accelerate의 값이다. 이유: 옆에 그 기록의 옵션이 보인다.
  - 난이도를 표시한 자리에 마우스를 올리면 여섯 기준의 값이 보인다.
  - (구현 선택) 난이도순은 곡마다 보이는 채보의 가장 낮은 값으로 낮은 곡부터 놓고, 값이 없는 곡은 뒤에 둔다.
  - (구현 선택) 재는 동안 새 값은 숫자만 채우고 줄은 움직이지 않는다. 이유: 값이 올 때마다 정렬하면 누르려던 줄이 움직인다.
  - `Play options` 옆 `Difficulty` 버튼이 고른 채보의 난이도 상세 패널을 연다. 키보드/드럼, 스트로크, 모노버즈를 바꿔 가며 타법별 값, 목표 여섯,
    타법 하나의 그래프, 측정 설정값을 본다. 패널은 기준 타법의 도구와 타법이 골라진 채로 열리고, 패널에서 바꾼 것은 목록의 값에 영향이
    없다.
  - (사용자 결정) 상세에서 타법의 위치는 항상 고정한다. 값으로 정렬하지 않는다.
  - 상세의 피지컬·리딩은 최종과 같은 단위로 보인다. 이유: 최종이 왜 그 값인지 두 값과 견줄 수 있다.
  - (사용자 결정) 타법 이름은 모든 언어에서 영어다. 번역하지 않는 이름이라 `en.ini`에만 둔다.
- **UI-01.12** 컬렉션(화면 이름 Collections): osu! 컬렉션과 같다. 패턴 단위, 복수 소속, 생성·이름 변경·삭제.
  곡 목록 위의 전체/컬렉션 탭은 넘치면 가로 스크롤하고 검색·필터와 AND로 결합한다.
- **UI-01.13** 컬렉션 파일은 사용자 Asset 폴더의 `Collections/<이름>.json`이며 컬렉션마다 하나다. 채보는 경로가 아니라
  YMP 파일의 SHA-256으로 찾는다. Import/Export가 있고 같은 이름을 가져오면 합친다.
  관리 패널은 편집 전체를 적용·취소하고, 파일 손상·저장 실패 때 사용자 파일을 보존한다.
- **UI-01.14** 우클릭 메뉴(곡 카드·난이도 줄, 게임·에디터 곡 선택 공통): New difficulty, Edit, 삭제, Open folder, Collections….
  삭제는 누른 곳에 따라 난이도 하나(YMP와, 다른 차트가 쓰지 않는 YME) 또는 곡 폴더 전체다.
  늘 확인 창(Enter는 취소)을 거쳐 Windows 휴지통으로 보낸다. 게임 곡 선택의 New difficulty·Edit는 에디터로 간다.
- **UI-01.15** (구현 선택) 플레이 모드·플레이 옵션은 선곡 하단, 전역 설정은 별도 패널이다.
- **UI-01.16** 기록은 왼쪽 기록 영역에 표시한다. 기록 필터만 별도 패널이며, 적용·닫기 뒤 검색·선택·목록 스크롤을 유지한다.

- **UI-01.35** 곡 선택은 검색창 왼쪽의 드롭다운에서 고른 [Songs 폴더](#fmt-01-파일-형식과-편집-원본)(FMT-01.26)의 곡만 보인다.
  맨 위 All은 모든 폴더의 곡이다. 고른 폴더는 게임과 에디터가 따로 기억한다. 검색·필터·컬렉션 탭과 AND로 결합한다.
  에디터의 드롭다운에도 모든 폴더가 나오고, 목록에는 YMP만 나온다.

**로딩**

- **UI-01.17** (구현 선택) 가로 띠에 곡명과 채보 줄(이름 · 난이도 값 · Chart by 제작자)을 표시한다. 자원이 준비된 뒤에 플레이 화면으로 넘어간다.

**옵션**

- **UI-01.18** (구현 선택) 분류는 General(설명 언어·Songs), Display(스킨·해상도·곡 표기·프레임 제한), Audio(음량·출력·오프셋), Input(키 설정)이다.
- **UI-01.19** 옵션 패널이 열린 동안의 조작은 osu!lazer의 설정 패널과 같다: 밖을 누르면 패널만 닫히고, 뒤 화면은 휠만 받고, 어두워지며
  조금 밀린다. 이유: 사용자가 익숙한 동작이다. 패널에 설정 검색이 없는 것만 다르다.
- **UI-01.20** 해상도는 드롭다운으로 정해진 크기를 빠르게 고르고, 너비·높이 숫자 상자로 미세 조정한다. 상자는 입력이 끝날 때 적용한다.
  이유: 단계마다 창 크기를 바꾸면 누른 채 반복할 때 버벅인다.
  두 변은 비율로 묶지 않는다. 이유: 미세 조정은 너비·높이를 각각 맞추는 일이다.
- **UI-01.21** 프레임 제한은 `1x`·`2x`·`Unlimited` 탭 한 줄이다. 기본은 `2x`이고 새 설치에만 적용한다. `RenderRate` 줄이 있는
  `Option.ini`는 그 값을 옮기지 않는다(줄이 없거나 값이 틀리면 기본값). 이유: 사용자가 고른 `1x`를 덮지 않는다.
- **UI-01.22** (구현 선택) 항목명·버튼·값·단위는 영어, 설명·도움말·오류 안내는 고른 언어(영어·한국어·일본어)다.
  첫 설정은 시스템 UI 언어를 따르고 미지원 언어는 영어다. 역할 분류는 `TextCatalog`가 소유한다.
- **UI-01.23** Taiko 키 설정: 네 열(왼쪽 캇·왼쪽 동·오른쪽 동·오른쪽 캇), 열마다 메인 키 1개와 비울 수 있는 보조 키 3개.
  기본 메인 D/C/M/K, 첫 보조 F/V/N/J. 같은 모드의 다른 칸이 쓰던 키를 지정하면 그 칸은 미지정이 된다.
  미지정 칸은 입력이 없다. 키 설정 패널은 옵션 패널보다 앞이고 겹친 영역의 포인터 입력도 먼저 받는다.
- **UI-01.33** 모든 옵션 변경(옵션 서랍, Alt+휠 음량, 창 위치 끌기, 일시정지 값, 에디터 배치 등)은 메모리의 값만 바꾸고,
  `Option.ini`는 게임을 끝낼 때(창 닫기·Alt+F4·메뉴 종료) 한 번 쓴다. 바뀐 것이 없으면 쓰지 않는다. 값 검사와 거부는 바꿀 때 한다.
  Windows가 세션을 끝낼 때(종료·다시 시작·로그오프)도 게임을 끌 때처럼 쓴다. 종료를 막거나 늦추는 창은 띄우지 않는다.
  종료 때 쓰지 못하면 로그에 남긴다. crash나 강제 종료 때는 그 실행의 변경을 잃고, crash 처리기에서는 쓰지 않는다.
  이유: 음량 한 칸마다 디스크에 쓰지 않는다. 변경을 잃는 경우는 사용자가 받아들였다.
- **UI-01.34** 음량만 바뀌면 음량을 보는 곳(옵션 서랍의 음량 줄, Alt+휠 막대, 재생 경로의 음량 적용)만 따라가고, 옵션 서랍 전체를
  다시 만들지 않는다(해상도 목록 질의·키 이름 없음). 음량과 나머지 옵션의 바뀜 표시(revision)를 나눈다. 표시를 올리고 읽을 때
  갱신하는 방식은 그대로다. 이유: Alt+휠 한 칸마다 서랍 전체를 갱신하지 않는다.

**플레이**

- **UI-01.24** (구현 선택) 진행바는 화면 아래 끝 전체 폭의 띠다.
- **UI-01.25** (구현 선택) 콤보는 키 레이아웃 안에 표시한다. 일반·큰·보라 노트의 GOOD 이상 완료와 롱노트 OK(하나라도 처리)마다 1을 더하고,
  BAD·MISS·POOR에서 0이 된다. Retry는 초기화, Rewind는 이력으로 복원한다.
- **UI-01.26** 인게임 SCORE = 현재 정확도(0~1) × 100,000,000 × 처리한 논리 노트 비율. 확정 정확도 정수 단위의 합을
  전체 유효 논리 노트 수로 한 번 나눠 버린다. 결과 화면에는 종료 시점의 값을 넘긴다.
- **UI-01.27** Lane 요소는 부모 Transform과 함께 회전한다. 표시 변경은 판정 시각과 점수 규칙을 바꾸지 않는다.

**에디터**

- **UI-01.28** 선택 도구로 시작한다. 파일 메뉴는 저장과 YMM·YMP·YME 폴더 열기, 편집 메뉴는 Undo/Redo/Copy/Paste다(단축키와 같은 명령).
- **UI-01.29** 실시간 뷰의 마디선은 최소 5 px, 틱은 2 px다. 색: 4분 흰색, 8분 빨강, 16분 파랑, 32분 노랑, 64분 회색,
  12분 초록, 24분 보라, 나머지 주황. 선택 아이콘은 커서+지우개다.

**두지 않기로 한 것**

- **UI-01.30** 타이틀 캐러셀, 모션 속도 설정, 노트 종류 비율 그래프, NPS 그래프와 패턴 분석 패널, 화면의 일시정지 버튼,
  필터의 직접 조건식 입력, 기록 전용의 넓은 열람 창.
- **UI-01.31** BGA·MP4 같은 추가 그래픽 형식은 사용자가 나중에 정한다. 지금은 이미지 참조 형식을 유지한다.
- **UI-01.32** (구현 선택) 시안의 장식을 기능 요구로 올리지 않는다.

상세: [SongSelect](../Features/SongSelect.md), [TextManagement](../Features/TextManagement.md), [ChartEditor](../Features/ChartEditor.md),
[Presentation](../Features/Gameplay/Presentation.md). 검증: MusicSelectViewTests, OptionsPanelTests, EditorMenuTests, GameplayJudgementTests.

### UI-02 UI 리디자인

구현: 구현([UI 리디자인](UI.md)의 "미구현" 항목 제외).

- **UI-02.1** 타이틀, 곡 선택, 에디터 곡 선택, 플레이 옵션, 옵션, 로딩, 플레이 HUD, 일시정지, 결과, 차트 에디터, 공용 부품,
  경고 대화상자의 화면 설계가 확정이다. 설계는 [UI 리디자인](UI.md), 지금의 동작 계약은 각 기능 문서다.
- **UI-02.2** 판정·정확도·점수·HP 규칙은 바꾸지 않는다.

**표시 규칙**

- **UI-02.3** 정확도 표시는 소수 둘째 자리 버림이다(계산·저장·랭크 판정은 0.000001% 단위).
- **UI-02.4** 랭크 이름과 skin.ini 키·PNG는 X·SS·S·AA다. 기록이 없는 패턴은 `NO RECORD`다.
- **UI-02.5** 난이도 값은 목록·상세·로딩·결과에 같은 수(소수 둘째 자리)로 보인다. 옵션에서 고른 최종이나 피지컬이고, 상세 패널에서는 그 칸의 수다. 정렬과 Difficulty 필터도 지금 보이는 값을 쓴다([UI-01.11](#ui-01-화면과-키-설정)).
- **UI-02.6** 크기의 기준은 창의 세로 길이다(논리 높이 720). 폭만 바뀌면 크기는 그대로이고 정렬된 요소의 위치만 바뀐다. 글자도 같다.
- **UI-02.7** 16:9 미만은 레터박스, 32:9 초과는 좌우 띠다.
- **UI-02.8** 풍선 노트는 게임 화면과 에디터(레인·Score·Preview·도구 버튼의 아이콘) 모두 Don과 같은 적색 계열이다. 뎅뎅·롤은 금색 그대로다. 모양·크기·판정은 바뀌지 않는다.
- **UI-02.9** 화면 문구는 최소로 한다: 옵션 이름은 한두 단어이고 설명·부연·범위 문구를 붙이지 않는다(예: `NSV`). 문장은 오류·경고에만 쓴다.
  이유: 긴 문구는 자리를 차지하고 읽게 만든다. 뜻은 짧은 표지·아이콘·조작으로 충분하다. 규칙은 [UI](UI.md#공통-규칙)의 문구 최소화.
- **UI-02.10** 화면 글자는 창 높이 1080 기준으로 한 번 만들고 행렬로 맞춘다(더 높은 창에서 부드러워지는 것은 감수).
  글자 하나는 최대 120pt(1080 기준)이고 더 크면 확대하거나 그림을 쓴다. atlas는 64장까지, 넘는 글자는 빈칸이다.
  라벨 하나는 앞 1,000자까지만 그린다.

**시안과 다르게 정한 것**(되돌리지 않는다)

- **UI-02.11** 타이밍 인디케이터: 판정 색의 반투명 타격 막대가 5초에 걸쳐 사라진다. 막대 높이 48. 양쪽 날개의 EARLY/LATE와
  아래 탭의 평균 오차를 담은 반투명 판 `Hud.TimingPanel`이 있다.
- **UI-02.12** 판정 링은 없다. 판정 글자만 판정원 바로 위에 둔다(200 ms 페이드).
- **UI-02.13** 곡 선택: 곡 카드·난이도 행·스크롤바는 화면 오른쪽 끝까지 간다. BEST 칸은 없다. 감싸는 패널이 없고,
  곡 정보와 곡 목록은 불투명도 0.65의 한 면 위에 놓인다. 기록 열 자리는 BG가 보이고 기록 줄·안내·페이지 표시는
  화면 왼쪽 끝에서 같은 너비의 판이다. 스킨 부품과 타이틀 메뉴 막대는 그림의 불투명도 그대로 그린다.
- **UI-02.14** 곡 선택 기록 줄: 점수 줄 오른쪽 끝에 플레이를 바꾸는 옵션만 대문자 약어로 적는다(`1.3x,J30.00,MR,RD,NSV,OS195`). 약어는 두 글자이고,
  JudgeLevel은 `J`와 지정한 값(소수 둘째 자리, `J30.00`), 변속 효과 무시는 플레이 옵션의 이름 그대로 `NSV`, Overall Speed는 `OS`다. Accelerate는 약어 없이 배율만, Overall Speed는 그 기록의
  채보 Base BPM으로 바꾼 BPM(정수 반올림, BPM으로 고른 기록은 그 BPM)이다. Base BPM이 없거나 0인 채보는 `OS1.5x`처럼 배율이다. 약어는 텍스트 표(`[PlayOptions]`)가 소유해 한 곳을 고치면
  기록 줄·결과 타일·패널이 함께 바뀐다. 이유: 자주 바뀔 수 있는 용어다. 기록 DB는 값만 저장하므로 옛 기록도 지금 약어로 보인다.
  상태는 판의 비스듬한 오른쪽 끝의 색 띠다. 들어가지 않는 약어는 뒤에서부터 빼고 `…`를 붙인다.
- **UI-02.15** 곡 선택 JudgeLevel 칸 툴팁은 판정별 색 띠로 판정 폭을 보이고, 엔진 툴팁의 범용 색 띠를 쓴다. 폭은 채보의 JudgeLevel만
  쓰고 플레이 옵션의 JudgeLevel은 반영하지 않는다. 이유: 채보가 정한 판정 폭을 보이는 칸이고, 기존 툴팁의 동작을 다시
  만들지 않는다. 계약: [곡 선택](../Features/SongSelect.md).
- **UI-02.16** 음량은 전체·음악·효과음 세 개이고 Option.ini `[Audio]`에 저장한다. 전체는 0~100%, 음악·효과음은 0~200%다.
  음악·효과음 중 하나가 100%를 넘을 때만 둘을 큰 값으로 나눠 큰 쪽을 100%로 맞춘다(상대값). 100% 이하는 그대로다.
  이유: 히트사운드나 음악을 상대적으로 더 키울 수 있게 하고, 100% 이하인 기존 설정의 소리는 바꾸지 않는다.
  음악은 플레이 음원·미리듣기·타이틀 플레이어·에디터의 곡, 효과음은 그 밖의 bus와 에디터 히트사운드·메트로놈에 곱한다. YME `#Volume`은 그 위에 곱한다.
  모든 화면(플레이 중 포함)에서 Alt+휠로 바꾸고 오른쪽 아래에 세 막대를 보인다.
- **UI-02.17** F7 띠는 `FPS | UPS`다. `Draws`는 Debug 빌드에서만 붙는다.
- **UI-02.18** F12 스크린샷: 모든 화면에서 F12로 화면을 PNG로 `Data/Screenshots`에 저장한다. 성공하면 osu!처럼 오른쪽 아래에 토스트를
  띄운다(오른쪽에서 미끄러져 나타나 머문 뒤 사라짐, 색·도형은 스킨 테마). 캡처는 스크린샷 토스트만 빼고 화면 그대로다.
  토스트를 누르면 스크린샷 폴더를 열고 그 토스트를 닫는다. 저장은 엔진이 렌더 루프 밖에서 해 플레이 입력 시각을 밀지 않는다.
- **UI-02.19** 필터: 곡 필터에 Length(초)·Tag 줄, 기록 필터에 Completed·Cleared·Pause menu used 줄이 있다.
  빈 줄에 값을 넣으면 저절로 켜지고, 끈 줄은 값을 고쳐도 꺼진 채다.
- **UI-02.20** 결과: 옵션은 타일(맨 앞 모드, 그 뒤 기본과 다른 옵션의 아이콘과 짧은 값)로 보인다. 타일·아이콘은 스킨
  `Result/Options` PNG이고 툴팁이 옵션 이름과 설정을 보여 준다.
- **UI-02.21** 로딩: 오른쪽에 플레이 설정 판(배경 밝기·개별 오프셋)이 있다. 포인터를 올려 두는 동안 시작을 기다린다(osu!lazer와 같음).
- **UI-02.22** 에디터: 새 난이도는 입력 창 없이 Metadata의 만들기 전 상태로 연다. osu! 가져오기 완료 안내는 없다.
- **UI-02.23** 에디터 저장 알림은 화면 가운데의 반투명 검은 띠다(osu!와 같음).

**범위 결정**

- **UI-02.24** 내장 스킨 이름은 `Default Skin`이다. 시안에 없는 노트·레인·판정원·키·판정 문구 그림과 히트사운드·메트로놈은 기존 파일을 쓴다.
- **UI-02.25** 글꼴은 Nunito·Barlow Semi Condensed(SIL OFL 1.1)를 라이선스와 함께 내장한다.
- **UI-02.26** 타이틀 음악 플레이어는 썸네일·진행 막대·재생/일시정지·정지·다음 곡만 둔다(주파수 시각화 없음).
- **UI-02.27** 음악을 불러오는 방식(한꺼번에 / 더블 버퍼링)을 옵션에서 고른다. 더블 버퍼링은 음악을 6분 칸으로 나눠
  한 칸을 재생하는 동안 다음 칸을 1분에 걸쳐 불러오고, 로딩 때 첫 6분을 모두 불러온다. 프레임이 떨어지면 안 된다.
  플레이·미리듣기·에디터가 같은 코드를 쓴다.
- **UI-02.28** 한글·일본어 조합 글자의 전용 표시는 범위 밖이다(입력은 Windows 편집기).
- **UI-02.29** 움직임 줄이기 설정은 두지 않는다.
- **UI-02.30** 곡 선택 기록 줄의 색 띠는 그 플레이 하나의 램프다. 곡 카드·난이도 줄에는 램프를 두지 않고 패턴별 램프 표와 일괄
  조회도 없다. 상태는 저장된 값(`Completed`·`Cleared`·Pause menu used·정확도·최대 콤보·노트 수·결과가 된 게이지)에서 정하고, 위에서부터 먼저 맞는 것이다:
  끝까지 치지 않음 → Failed(빨강), 일시정지 메뉴 사용 → Practice(남색), `Cleared` 아님 → Failed(빨강), 정확도 100% → 100%(흰빛 띠에
  옅은 무지갯빛이 흐르고 흰 빛줄기가 지나간다), 최대 콤보가 노트 수와 같음 → Full combo(노랑), 그 밖 → 결과가 된 게이지의 클리어(Easy 짙은 초록, Normal 초록,
  Hard 파랑, Lunatic 보라. 게이지 이전의 기록은 Normal 클리어로 보인다). 이유: 메뉴를 쓴 플레이는 HP 자격이 없어(PAUSE-01.10)
  HP 부족으로 볼 수 없고, HP 부족으로 끝난 플레이는 클리어하지 못한 것이다. Accelerate·JudgeLevel은 상태에 영향을 주지 않는다
  (줄마다 옵션이 보인다). 모두 MAX는 따로 나누지 않는다. 결과가 된 게이지는 기록 DB에 저장한다(HP-02.6). 기록 필터는 바뀌지 않는다.
- **UI-02.31** 큰 동·큰 캇·보라 노트는 남은 타격이 하나면 그 타격의 색에 맞는 작은 노트 그림으로 보인다(큰 동 → 작은 동,
  보라에서 동을 침 → 작은 캇). 이유: 어떤 키를 더 눌러야 하는지 보인다. 인정되지 않은 입력(early BAD, POOR)은 그림을 바꾸지 않는다.
  판정·히트사운드·점수·노트 위치는 바뀌지 않는다.
  - (구현 선택) 화면은 노트의 지금 상태를 읽는다. 남은 입력은 노트 규칙이, 그 입력에 맞는 노트 종류는 모드가 정한다.
- **UI-02.32** 옵션 서랍의 분류는 공통 넷(General·Display·Audio·Input) 아래에 게임 모드의 분류가 온다. 한 모드에만 있는 개념의 옵션은
  그 모드의 분류에 둔다(지금은 `Taiko`의 `Difficulty style` 하나). 분류의 이름은 모드의 이름이다. 이유: 타법은 태고 모드에만 있는
  개념이다.
  - (구현 선택) 모드의 옵션은 `Option.ini`의 `[Mode.<mode ID>]`에 글자 그대로 두고, 이름과 뜻은 그 모드의 코드만 안다
    (`App/TaikoSettings`). 분류는 스스로 이름·아이콘을 주고 `OptionsModes`의 목록 한 줄로 서랍에 들어간다. 이유: 모드가 옵션이나 분류를
    더할 때 옵션 저장과 서랍의 다른 코드를 고치지 않는다.

**미정**: 난이도 계산식·척도, 추가 HP 게이지, 영어·일본어 문구 길이, 새 부품의 skin.ini 키 이름.

상세: [UI 리디자인](UI.md). 검증: ResultPresentationTests, GameplayJudgementTests, MusicSelectViewTests, LanguageFileTests,
SceneStateTests, SkinTests, TitlePlayerTests, EditorAudioViewTests, 화면 캡처 확인.

## 8. 계획·미정

### PLAN-01 제안과 미구현 범위

아래는 설계만 있거나 보류된 것이다. 작업 지시가 아니며, 문서나 코드에 이름이 있다고 구현·채택된 것이 아니다.

| 항목 | 상태 |
| --- | --- |
| 추가 HP 게이지(플로팅 등) | 미정 |
| 리플레이 데이터 파일 내보내기(다른 PC에서 재생) | 미구현 |
| 랭크 콘텐츠, 서버·라이선스 인증, 공용 미디어 ID, BGA | [검토 제안](Proposals/RankedContent.md), 미구현. 공용 미디어 저장소는 채택하지 않음(곡 폴더가 확정) |
| 예전 배치 Songs의 이전 도구 | 미구현. 예전 배치 곡은 목록에 나오지 않음 |
| 음원·채보 해시 검증 | 미구현(기록·리플레이만 기록 DB의 채보 버전으로 확인, DATA-01.15). 곡 파일에는 적지 않기로 확정, 저장 위치는 미정 |
| Taiko 외의 모드, YMP/YME 외의 편집 형식 | 없음. 확장 인터페이스가 있다고 다른 모드를 추정하지 않음 |
| Penpot의 나머지 시안 요소 | 시안. 구현 여부는 기능 문서로 확인 |
| UI-02의 남은 항목 | [UI 리디자인](UI.md)의 "미구현" 표시 |

## 9. 엔진

엔진이 소유하는 결정은 엔진 저장소의 [설계 결정](../../Dependencies/PhantomCore/Docs/Decisions.md)(ENG-01~07)이다. 여기에 다시 적지 않는다.
