# osu! 가져오기

osu!taiko 곡 폴더를 YOUMU 곡으로 가져오는 기능의 Client 쪽 계약이다. `.osu` 하나를 YMM·YMP·YME로 바꾸는 일과
팩에 든 곡의 이름을 추측하는 일은 별도 저장소의 변환기가 하고 나머지는 Client가 한다([CONV-01](../Design/Decisions.md#conv-01-변환과-검증)).

- 변환 규칙·명령줄·JSON·종료 코드·OD→JudgeLevel·제한:
  [변환기 README](https://github.com/4dblackhole/OsuTaikoConverter/blob/main/README.md).
- 화면 흐름(폴더 고르기·난이도 목록·진행 창·취소·제한 시간): [에디터 곡 선택](EditorSongSelect.md#osutaiko-가져오기).
- 곡 폴더·파일 이름, 음원 합류 순서, 이름 줄이기: [음원 식별](../Design/AudioIdentity.md).

## 책임 경계

| 일 | 소유 |
| --- | --- |
| `.osu` → YMM·YMP·YME 내용 변환, 격자·시간·직렬화 왕복 검사 | 변환기 |
| 세 파일 쓰기(`.osu` 옆 또는 `--output-dir`), 기존 파일을 덮어쓰지 않기 | 변환기 |
| YMP → `.osu` 변환과 쓰기(`YmpToOsuConverter.exe`). 게임에서 부르는 기능은 아직 없고 사용자가 직접 실행한다 | 변환기 |
| osu! 팩 폴더의 채보마다 아티스트·제목을 추측해 목록 파일로 쓰기(`OsuPackNames.exe`), 그 목록대로 변환하기(`--names`). 게임도 사용자도 실행한다([팩의 곡 이름](#팩의-곡-이름)) | 변환기 |
| osu! 곡 폴더 고르기, 이름 목록과 `.osu`마다 변환기 실행(임시 폴더) | Client `OsuImport` |
| JSON v1·파일 참조·행 수·실제 모드 세션의 노트 수 검사 | Client `OsuImportValidation` |
| 가져올 난이도 고르기 | Client `OsuImportPanel` |
| 곡 폴더·파일 이름, 같은 음원 재사용, 음원·배경 복사, Songs 잠금, 게시·되돌리기 | Client `OsuSongPlacement` |

변환기는 음원·배경 파일을 열거나 복사하지 않고, YOUMU의 Songs 폴더와 곡 폴더 배치(`SongLayout`)를 모른다.
Songs 폴더가 여럿이면 [별을 붙인 폴더](TextManagement.md#songs-폴더-목록) 하나에만 넣고, 같은 음원도 그 폴더 안에서만 찾는다.
변환기에서 osu! 폴더를 훑는 것은 `OsuPackNames.exe`뿐이고 읽기만 한다.

## 저장소와 빌드

`OsuTaikoConverter`는 Client와 같은 부모 폴더에 두는 별도 C++20 저장소다(비공개). Client 폴더에서 한 번 준비한다.

```powershell
git clone https://github.com/4dblackhole/OsuTaikoConverter.git ../OsuTaikoConverter
```

- Client 솔루션이 변환기의 Core 라이브러리·EXE 세 개·테스트 프로젝트를 포함한다. 가져오기는 EXE만 쓴다. Core는 `.osu`를
  바로 플레이할 때 링크해서 쓴다([아래](#osu를-바로-플레이)). `YOUMU.Client`는 EXE를 빌드 순서로만 참조하고
  (링크하지 않음) 같은 구성의 `OsuTaikoConverter.exe`·`OsuPackNames.exe`·`YmpToOsuConverter.exe`를 자산 루트의 `Submodules/`에 복사한다
  (저장소 `Client/Assets/Submodules`, 출력 폴더 `Asset/Submodules`).
- 변환기는 엔진과 무관한 Chart/Rhythm 라이브러리, Taiko의 저장 노트 ID·동작 계약, `FailContract` 헤더만 재사용한다.
  링크한 라이브러리의 깨진 계약은 변환기가 stderr 한 줄로 보고하고 0이 아닌 종료 코드로 끝난다
  ([전체 구조](../Architecture/Overview.md#저장소와-프로젝트-의존)).
- 가져오기는 변환기의 `--output-dir`이 필요하므로 Client와 변환기의 `main`을 함께 갱신한다.

## Client가 변환기를 실행하는 방법

- `OsuImport`가 백그라운드 worker에서 `<자산 루트>/Submodules/`의 `OsuPackNames.exe`를 폴더에 한 번,
  `OsuTaikoConverter.exe`를 `.osu`마다 실행한다. 경로는 Windows 인자 인용 규칙으로 넘기고 `--output-dir`로 임시 폴더를 준다.
- stdout(JSON)과 stderr를 함께 읽고, 종료 코드 0과 JSON `success`를 확인한 뒤 결과를 검사한다.
- worker는 Scene·엔진을 참조하지 않고 복사한 경로만 쓴다. `OsuImport`가 훑기·배치 future를 소유하고, 렌더 스레드는
  종료를 기다리지 않는다. `OsuImport`가 사라질 때는 먼저 취소하고 놓고 있던 난이도 하나만 기다린다.

## 팩의 곡 이름

osu! 팩은 여러 곡을 한 폴더에 담고 제목에 팩 이름, 아티스트에 `Various Artists`를 적는다. 그대로 변환하면 모든 곡이 팩 이름으로 들어온다.
그래서 게임의 두 가져오기(목록의 `Import`, 에디터의 폴더)는 팩의 아티스트와 곡명을 변환기가 추측한 것으로 넣는다.
곡 목록은 추측하지 않고 파일에 적힌 이름을 보인다([목록에 읽는 규칙](ResourceLoading.md#osu-채보의-곡)).

게임이 하는 일:

- 훑기의 처음에 `OsuPackNames.exe --folder <.osu의 폴더> --library <그 폴더를 담은 폴더> --list <임시 폴더의 파일> --progress <임시 폴더의 파일>`을 한 번 돌린다.
  목록 파일이 생겼으면 변환마다 `--names`로 넘긴다. 게임은 팩인지 묻지 않고 목록의 내용도 보지 않는다.
- `--library`는 같은 osu! Songs의 다른 곡이다(구현 선택). 곡 폴더 목록 밖의 폴더도 그것을 담은 폴더를 쓴다.
  변환기는 팩일 때만 이것을 읽는다.
- 채보 이름, 추측하지 못한 채보(파일에 적힌 이름 그대로), 빈 채보(가져오지 않음)는 변환기의 규칙 그대로다.
  빈 채보는 난이도 목록에 나오지 않는다. 채보 하나를 가져와도 그 폴더 전체로 팩인지 판단한다.
- 이름을 정하는 단계가 실패하면(프로그램이 없는 때도) 아무것도 변환하지 않고 난이도 목록의 모든 줄이 그 이유로 실패한다.
  변환기가 없을 때와 같다. 이유: 팩 이름으로 조용히 들어오지 않게 한다.
- 추측을 고치며 들여오려면 명령줄에서 변환한다.

명령줄의 순서:

1. `OsuPackNames.exe`가 난이도명(`아티스트 // 제목`)과 osu! Songs의 다른 곡에서 이름을 추측해 목록 파일을 쓴다.
   업로드 제한 때문에 넣은 빈 채보(노트 1~2개, 마지막 노트가 5분 이후)는 목록에서 제외(`Convert: no`)한다.
   팩이 아니어도 한 폴더에 음원이 여럿이면 빈 채보만 제외하고 이름은 추측하지 않는다.
2. 사람이 목록을 고친다.
3. `OsuTaikoConverter.exe --names <목록>`이 그 이름으로 변환한다. 제외한 채보는 종료 코드 7로 끝나고 아무것도 쓰지 않는다.
   검사와 배치는 보통 곡과 같다.

추측 규칙·목록 형식·JSON은 [변환기 README](https://github.com/4dblackhole/OsuTaikoConverter/blob/main/README.md#팩-이름-추측)가 기준이다.

## 목록에서 가져오기

곡 목록의 `.osu` 곡은 우클릭 메뉴의 `Import`로 YMP가 된다([메뉴](SongSelect.md#우클릭-메뉴)).

- 곡 카드에서는 그 곡의 채보 모두(필터로 가려진 것도), 난이도 줄에서는 그 채보만 변환한다.
- 가져온 곡의 이름과 채보 이름은 파일에 적힌 것이다. 팩의 곡은 [추측한 이름](#팩의-곡-이름)이라 목록에 보이던 것과 다르다.
- 한 곡의 채보끼리 곡 정보가 다르면 먼저 배치된 채보의 것이 곡의 이름이 된다(목록의 순서대로 배치한다). 팩은 추측한 이름끼리 비교한다.
- 진행 표시, 난이도 목록 창, 검사와 배치, 끝난 뒤의 포커스는 [폴더에서 가져오기](EditorSongSelect.md#osutaiko-가져오기)와 같다.

## 검사와 배치

검사(`OsuImportValidation`, Songs에 넣기 전 변환기 출력 폴더에서):

- JSON v1, 파일 참조, 행 수를 확인한다.
- 저장된 패턴·효과를 실제 Taiko 세션으로 읽어 논리 노트 수를 `sourceObjects - skippedObjects`와 비교한다.
  `skippedObjects`가 없으면 0이고 `sourceObjects`보다 크면 계약 위반이다.
- 파서·세션 진단이 하나라도 있으면 그 난이도를 거절한다(진단 0 규칙). 변환기가 보지 않는 플레이 조건도 여기서 걸린다.

배치(`OsuSongPlacement`, 사용자가 고른 난이도만):

- 곡 폴더와 파일 이름, 음원을 놓을 곡 폴더는 [음원 식별](../Design/AudioIdentity.md#곡-폴더와-파일-이름)을 따른다.
  Creator가 없으면 `Unknown`. 파일명에 쓸 수 없는 문자는 `_`, 끝의 공백·마침표는 지운다.
- 음원은 재인코딩하지 않고 원본 확장자로 복사한다. 배경은 곡 폴더의 `BG`에 원본 파일명으로 둔다.
- 변환기가 쓴 YMM·YMP는 원래 이름을 가리키므로 Client가 YMM의 `File`, YMP의 `Effect file`·`BG` 세 줄만 새 이름으로 고쳐 쓴다.
  나머지 바이트는 그대로다.
- 실패(그 난이도만, 아무것도 덮어쓰지 않음):
  - 음원·배경이 osu! 곡 폴더 안에 없다. 난이도 목록에서 미리 알린다.
  - `Songs/<Title 앞 4자><해시>`의 YMM이 다른 음원을 참조한다(손으로 바꿔 넣은 경우).
  - 차트 세트 폴더가 이미 있다.
  - 배경 이름이 같고 내용이 다르다(이름과 바이트가 같으면 재사용).
  - 경로가 [줄여도](../Design/AudioIdentity.md#이름-줄이기) 너무 길다.
- 잠금: `Songs/.osu-import.lock`으로 한 번에 하나만 배치한다. 다른 가져오기가 진행 중이거나 그 경로에 사용자의 파일이 있으면
  기다리지 않고 실패하며 그 파일을 건드리지 않는다.
- 게시: Songs 옆의 임시 폴더에서 만들고 다시 읽어 확인한 뒤 음악, 차트 쌍 순서로 공개한다. 도중에 실패하면 이번 가져오기가 만든
  파일과 빈 폴더만 되돌리고 기존·공유 파일은 지우지 않는다. 끝나면 카탈로그를 갱신한다.

변환 결과의 범위:

- 변환된 YMP에 HP 값은 없다(osu! `HPDrainRate`는 대응하지 않는다). 판정·점수·롱노트 동작과 JudgeLevel의 판정 범위는 [Client 판정 규칙](Gameplay/Rules.md)을 따른다.
- osu! `PreviewTime`은 YMP `Preview Time`이 된다(`-1`·없음이면 쓰지 않음, 곡 선택은 처음부터).
- 커스텀 샘플·영상·스토리보드는 가져오지 않고 기본 스킨 히트사운드를 쓴다.

## 차지된 위치의 노트

노트를 만들 위치를 이미 다른 노트가 차지하고 있으면 변환기가 그 노트를 만들지 않는다
([GAME-06](../Design/Decisions.md#game-06-한-레인의-롱노트-겹침)의 변환기 규칙). 무엇이 차지하고 무엇을 건너뛰는지는
[변환기 README](https://github.com/4dblackhole/OsuTaikoConverter/blob/main/README.md#차지된-위치의-노트)가 기준이다.

- 같은 위치는 YMP 위치를 컴파일한 정수 마이크로초로 판단한다. Client 로더의 롱노트 겹침 규칙(지우고 Warning)과 같은 시각을
  보므로 끝=시작이 된 osu! 채보도 진단 없이 들어온다. 로더 규칙은 손으로 쓴 YMP를 위해 남아 있다.
- 건너뛴 노트는 진단·경고 없이 JSON `skippedObjects`로만 센다.

## BPM 15 미만 구간

변환기는 BPM 15 미만인 구간의 BPM 변경을 적지 않고 앞 BPM을 유지하며, 노트 속도와 마디선을 원본에 맞춘다
(기준은 [변환기 README](https://github.com/4dblackhole/OsuTaikoConverter/blob/main/README.md#bpm-15-미만-구간)).
Taiko는 노트마다 고정되는 속도(`#NoteSpeed`)를 쓴다. 건반 모드(미구현)는 레인 전체 속도(`#ScrollSpeed`)를 쓸 예정이다.

- JSON `slowTempoPoints`가 그런 빨간 포인트의 수다(없으면 0). `OsuImportValidation`이 `ConvertedOsuChart`에 담는다.
- 그런 난이도를 배치하면 가져오기가 끝난 뒤 공용 알림(`Chart may differ`, Warning)을 띄우고 상세 상자에 난이도와 구간 수를
  한 줄씩 적는다. 실패한 난이도도 있으면 `Import failed` 알림 하나에 함께 적는다(`OsuImportAlert`).

## .osu를 바로 플레이

가져오지 않고 `.osu`를 그대로 플레이한다([CONV-01.14](../Design/Decisions.md#conv-01-변환과-검증)). 지금은 시험 프로그램만 이렇게 시작한다.

- 플레이, 오토플레이, 리플레이, 영상, 난이도 재기가 `.osu`를 연다. `.osu` 파일은 읽기만 한다.
- 무엇으로 읽는지는 [변환기 README](https://github.com/4dblackhole/OsuTaikoConverter/blob/main/README.md#바로-플레이할-채보로-읽기)가 기준이다.
  가져온 YMP와 노트의 시각, 롤 틱, 마디선이 조금 다를 수 있다.
- 읽는 규칙이 바뀌면 `OsuReadingRevision`(`YOUMU.Chart/Catalog/ChartHash.h`)을 올린다. 그 전의 기록은 옛 버전의 것이 된다
  ([DATA-01.15](../Design/Decisions.md#data-01-결과와-기록)). 노트가 달라지는 변경이면 `DifficultyNotesRevision`도 올린다.
- 편집은 YMP만 한다.

| 코드 | 책임 |
| --- | --- |
| `YOUMU.Modes/Mode/ChartLoading` | 확장자로 YMP와 `.osu`를 가려 세션을 여는 한 곳 |
| `YOUMU.Modes/Mode/IOsuChartReader.h` | `.osu`의 글 → `TimedChart` 인터페이스 |
| `Client/GameFlow/OsuChartReader` | 그 구현. 변환기 Core의 `ReadOsuChart`를 부르는 유일한 곳 |
| `YOUMU.Chart/Catalog/OsuChartFile` | 확장자 확인, 글과 해시를 한 번에 읽기 |

## 검증

- Client: `OsuChartLoadingTests`(가짜 읽기로 세션·채보 버전·리플레이·난이도), `OsuPlayTests`(실제 읽기, `RunOsuPlayTests.ps1`.
  `-Folder <osu! Songs> [-DifficultyEvery N]`은 그 폴더의 태고 채보를 모두 연다. 읽기만 한다), `ReplaySceneTests --osu`(실제 화면).
- Client: `OsuImportValidationTests`(검사·배치, `RunOsuImportValidationTests.ps1`),
  `MusicSelectViewTests`(실제 변환기·난이도 목록, `RunMusicSelectViewTests.ps1`).
- 변환기: `..\OsuTaikoConverter\bin\x64\<구성>\OsuTaikoConverter.Tests.exe`와 변환기 README의 검증 절.
- 변환 결과는 자동 출력 비교 대신 사용자가 직접 확인한다([Verification](../Contributing/Verification.md)).
- 실제 맵 복사본과 음원은 변환기 저장소의 git 무시 대상 `TestData/`에만 둔다. 게임 기본곡이나 원격 저장소에 넣지 않는다.
