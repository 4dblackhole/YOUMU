# 전체 구조

세 저장소의 빌드 프로젝트가 어떻게 이어지고 각 영역과 화면(Scene)이 무엇을 소유하는지 적는다.
시작·전환·종료 순서는 [실행 흐름](ExecutionFlow.md), 플레이 화면 안쪽은 [플레이 구조](Gameplay.md)다.
근거 코드는 [변경 영향 지도](../Contributing/ChangeImpactMap.md#구조-그림)에 있고, 바뀌면 이 문서도 고친다.

## 저장소와 프로젝트 의존

```mermaid
flowchart LR
    subgraph Y["YOUMU 저장소"]
        Client["YOUMU.Client (exe)"]
        Logic["YOUMU.ClientLogic"]
        Modes["YOUMU.Modes"]
        Chart["YOUMU.Chart"]
        Rhythm["YOUMU.Rhythm"]
        Difficulty["YOUMU.Difficulty"]
        Editor["YOUMU.Editor"]
        Assets["YOUMU.Assets"]
        Tests["YOUMU.Rhythm.Tests (exe)"]
    end
    PC["PhantomCore (서브모듈)"]
    RD["RhythmDifficulty.Core (서브모듈)"]
    subgraph V["OsuTaikoConverter 저장소 (형제 폴더)"]
        Core["OsuTaikoConverter.Core"]
        Cli["OsuTaikoConverter.exe<br/>YmpToOsuConverter.exe<br/>OsuPackNames.exe"]
    end
    Client --> PC & Logic & Difficulty & RD & Modes & Chart & Rhythm & Editor & Assets
    Client --> Core
    Client -. 빌드 순서 · exe 복사 .-> Cli
    Logic --> Rhythm & Chart
    Modes --> Rhythm & Chart
    Difficulty --> RD & Modes & Chart & Rhythm
    Chart --> Rhythm
    Tests --> Logic & Difficulty & RD & Modes & Editor & Chart & Rhythm
    Cli --> Core --> Chart & Rhythm
```

화살표는 `.vcxproj`의 `ProjectReference`다. exe 표시가 없는 프로젝트는 정적 라이브러리다.

- 아래 층은 위 층을 모른다: `Rhythm` ← `Chart` ← `Modes` ← `Difficulty` ← Client. `Rhythm`·`Editor`·`Assets`·`RhythmDifficulty.Core`는
  아무것도 참조하지 않는다.
- RhythmDifficulty의 헤더는 `YOUMU.Difficulty`만 include한다. 실행 파일(Client, 로직 테스트)은 그 라이브러리를 링크만 한다.
- `YOUMU.Text/`와 `YOUMU.Diagnostics/`는 프로젝트가 아닌 폴더다. `YOUMU.Text/Utf8/Utf8.h`는 UTF-8·UTF-16·경로 변환이고
  표준 라이브러리만 include한다([ARC-01.9](../Design/Decisions.md#arc-01-구조와-소유권)).
- 계약 위반 처리 `FailContract`는 엔진 기능의 일부인 엔진의 `Shared/Contract/ContractFailure.h`다.
  표준 라이브러리만 쓰는 헤더라 모든 층이 `Dependencies/PhantomCore/Shared`를 include 경로로 쓴다(`Directory.Build.props`, 러너의 `/I`). 엔진 구현이 아니므로
  도메인 라이브러리도 쓴다. 보고 함수 `ReportContractFailure`는 실행 파일마다 정의한다(게임: `Client/Diagnostics`가 엔진의
  `ReportContractFailureToCrashDump`로 넘김, 로직 테스트: `Tests/Rhythm`, 변환기 CLI·테스트: 변환기 Core)([ERR-01.5](../Design/Decisions.md#err-01-계약-위반)).
- `YOUMU.Diagnostics/`는 include 경로(`YOUMU.Diagnostics`)만 쓰고 `ProjectReference`는 없는 폴더다. 그대로 정적 라이브러리로
  감쌀 수 있게 자기 안에서 끝난다.
  - `GameLog/`: 게임 로그 `game_log`. 표준 라이브러리, Win32, `YOUMU.Text`만 include한다. Client가 컴파일하고(Client의 미리 컴파일된 헤더
    없이) 도메인 라이브러리는 쓰지 않는다. 로그 폴더·게임 폴더는 `wWinMain`이 `Session`에 넘긴다.
- 엔진은 Client만 쓴다(`PhantomCore.h` include, `PhantomCore.vcxproj` 참조, 예외는 위의 `Shared` 헤더). 도메인 라이브러리는 엔진 없이 빌드되므로
  도메인 CI는 엔진을 빌드하지 않는다.
- `YOUMU.ClientLogic`은 엔진 없이 로직 테스트로 검사하는 Client 코드다(기록 DB·기록 필터, 곡 필터·즐겨찾기·선택 상태,
  음악 플레이어 상태, 목록 로딩 작업, 난이도 재기 큐와 저장, 난이도 상세의 표와 그래프 읽기, 겹친 틱 솎기). 소스는 `Client/` 아래 제자리에 있다.
- 변환기의 Core를 링크하는 것은 `YOUMU.Client`뿐이고, 그 헤더는 `GameFlow/OsuChartReader.cpp`와 `OsuListReader.cpp`만 include한다. `.osu`를 바로
  열고 목록에 띄우는 데만 쓴다([CONV-01.14](../Design/Decisions.md#conv-01-변환과-검증)). 나머지는 인터페이스 `IOsuChartReader`(`YOUMU.Modes`)와 `IOsuListReader`(`YOUMU.Chart`)를 받으므로 도메인 라이브러리와
  `YOUMU.ClientLogic`은 변환기 없이 빌드된다.
- `OsuTaikoConverter.exe`, `OsuPackNames.exe`, `YmpToOsuConverter.exe`는 자산 루트의 `Submodules/`에 복사한다.
  `.osu` 가져오기(`OsuImport`)가 앞의 둘을 별도 프로세스로 실행한다. `YmpToOsuConverter.exe`는 아직 게임이 실행하지 않는다.
  변환기는 YOUMU를 형제 폴더 `../YOUMU/`로 찾는다.
- Presentation 회귀 러너(`Tests/Presentation/Run*.ps1`)는 솔루션 프로젝트가 아니다. 스크립트가 실제 Client 오브젝트를
  링크한 테스트 실행 파일을 만든다.
- 프로젝트 참조·순환·엔진 include는 `Scripts/CheckArchitecture.ps1`이 검사한다.

## 영역별 책임과 경계

| 영역 | 소유하는 것 | 경계 |
| --- | --- | --- |
| PhantomCore | Win32·D3D12·Raw Input·오디오 장치·GPU/음성 자원·엔진 루프·Scene 관리·Visual2D | 재사용 엔진. 게임 규칙·곡·Scene ID는 Client 소유 |
| `YOUMU.Rhythm` | `RhythmTimer`·`AccuracyRange`·`INote`/`INoteRule`·`Lane`·`ScrollGear`·`IHpGauge` | 엔진·UI·파일 형식을 모르는 시간·판정·이벤트 값 |
| `YOUMU.Chart` | YMM/YMP/YME 파서·타이밍 컴파일(`MusicalTimeline`)·시각이 끝난 채보(`TimedChart`)·`SongCatalog`·`ChartEditor`(편집 원본·곡 YMM을 함께 저장) | 모드별 노트 의미와 화면·장치를 모른다 |
| `YOUMU.Modes` | `IPlayGameMode`·`PlaySession`·Taiko 노트 구성·사운드 정책·결과·리플레이 로그와 형식·오토플레이·세션의 HP 게이지 생성(`CreateSessionHpGauge`) | 채보를 모드 노트로 만든다. 순수 세션 상태만 소유 |
| `YOUMU.Difficulty` | 채보 난이도의 값(`ChartDifficulty`), 타법별 표와 그래프(`DifficultyTable`), 기준 타법으로 보일 값 고르기(`GradesFor`), 재는 규칙(`DifficultyRules`), 재는 배속의 단위와 다른 배속으로 옮기기(`DifficultyRate`, `RateConversion`) | 계산은 RhythmDifficulty 저장소가 소유한다. 언제 재고 어디에 두는지는 모른다 |
| `YOUMU.Editor` | 주입받은 PCM의 파형·FFT 분석 | 엔진 디코더·Scene·UI를 모른다 |
| Client | App·Scene·Controller·Presenter·옵션·기록·자산 연결 | 엔진은 `PhantomCore.h`/`PhantomCore.vcxproj`로만 쓴다 |
| `YOUMU.Assets` | 기본 스킨·글꼴·라이선스·기본 제공곡 | 사용자 편집본·개인 곡·설정·기록과 분리 |
| RhythmDifficulty | 타법별 난이도 계산과 그 설정값, 단위(급·레벨·SR 스케일) | 독립 저장소. 게임을 모르고 표준 라이브러리만 쓴다. 고칠 것은 그 저장소에서 고친다 |
| OsuTaikoConverter | `.osu` 하나를 YMM·YMP·YME로, YMP 하나를 `.osu`로 변환, osu! 팩의 곡 이름 추측(하는 일마다 exe 하나), `.osu`를 바로 플레이할 채보로 읽는 함수(Core) | 형식·노트 계약만 쓴다. Songs 배치·음원/배경 복사·플레이 검증은 Client |

소스·테스트 소유는 [ChangeImpactMap](../Contributing/ChangeImpactMap.md), 변환 경계는
[osu! 가져오기](../Features/OsuImport.md)가 기준이다.

### 실행과 소유권

- `YOUMUGame`(엔진 `SceneGameClient` 상속)이 Scene factory를 등록하고 프로세스에 하나인 객체를 값 멤버로 소유한다.
  Scene은 빌려 쓴다([소유 표](ExecutionFlow.md#시작)).
- Scene 사이에는 값만 오간다: 진입은 `GameplayLaunchRequest` 복사본, 결과는 `PlayResultSlot`으로 옮긴 `IPlayResult`와
  이어 재생할 음악(`ContinuingMusic`, move 전용), 기록 저장의 상태(`RecordSave`, 저장 스레드가 채우는 읽기 전용 공유 값).
- 전환은 언제나 지연된 `SceneManager::ChangeScene`이다. 활성 Scene의 `Update`가 끝난 뒤 적용된다.
- Scene은 조립과 전환만 맡는다. 일은 `Submodules/`의 Controller(논리·오디오)와 View/Presenter(Canvas·노드)가 한다.
- 한 Scene의 `Submodules/`를 다른 Scene이 include하지 않는다. 플레이 화면과 에디터 Preview가 함께 쓰는 기어 그리기
  부품(`GameplayGearView`·`GameplayNoteView`·`NoteLooks/`·`PlayBackground`·`GameplaySupport` 등)은 Scene 밖
  `Client/Presentation/Gameplay`에 두고 `RhythmTestScene`과 `EditorScene`이 함께 include한다. 에디터 Preview가 플레이 화면과
  같은 부품으로 그리기 위해서다.
- 창 크기는 엔진의 살아 있는 조회(`EngineServices::window`)가 소유한다. Scene과 View는 시작이나 Initialize 때 크기 사본을
  두지 않는다([실행 흐름](ExecutionFlow.md#시작)).
- 노트 규칙은 소리·화면을 부르지 않는다. `NoteEvent`·`AudioCueRequest`·정확도 값을 내고 Client가 소리와 그림으로 바꾼다.

## 화면(Scene)

Scene ID는 `Client/GameFlow/YOUMUSceneIds.h`, 등록은 `YOUMUGame::RegisterScenes`다.

| Scene ID | 클래스 | 수명 | 하는 일 |
| --- | --- | --- | --- |
| `YOUMU.Logo` | `YOUMULogoScene` | KeepAlive | 타이틀·음악 플레이어·옵션 패널 |
| `YOUMU.Lobby` | `MusicSelectScene`(Gameplay) | KeepAlive | 게임 곡 선택. 타이틀과 `SongLibrary`를 함께 쓴다 |
| `YOUMU.EditorSongSelect` | `MusicSelectScene`(Editor) | KeepAlive | 에디터 곡 선택·새 난이도·osu! 가져오기. 자기 `SongLibrary` |
| `YOUMU.Editor` | `EditorScene` | DestroyOnExit | 차트 에디터(`EditorWorkspace`) |
| `YOUMU.RhythmTest` | `RhythmTestScene` | DestroyOnExit | 플레이([플레이 구조](Gameplay.md)) |
| `YOUMU.Result` | `ResultScene` | DestroyOnExit | 결과·기록 저장·Retry |
