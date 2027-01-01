# 문구·언어·글꼴 관리

고정 UI 문구(UTF-8 INI), 언어별 글꼴, 옵션 패널, `Option.ini`, 공용 UI 부품(툴팁·드롭다운·스크롤바·경고 대화상자)의 계약이다.

- 항목명·버튼·단위·값 형식은 영어다. 설명·도움말·오류 안내만 영어/한국어/일본어로 바뀐다.
  예외: 일시정지 메뉴의 Resume·Rewind 값 형식은 선택 언어를 따른다([Pause](Gameplay/Pause.md)). 타법 이름(`[DifficultyStyles]`)은 번역하지 않고
  `en.ini`에만 둔다([난이도 상세](SongSelect.md#난이도-상세)).
- 첫 실행의 언어는 Windows 사용자 UI 언어다(한국어·일본어가 아니거나 확인할 수 없으면 영어). 저장된 언어가 우선한다.
- `YOUMUGame`이 `TextCatalog` 하나를 소유하고 View·Presenter에 빌려준다. 고른 언어가 모든 화면에 이어진다.

소유는 `Client/Texts`다: `TextCatalog`(언어 목록·현재 언어·언어별 글꼴), `Languages/*.ini`(문구 원본),
`Submodules/ExplanationKeys.h`(선택 언어로 읽는 키 목록), `Submodules/LanguageFile`(INI 파싱·서식 검증), 화면별 `*TextSet`
(`Options/`, `GameScene/<Scene>/`, `EditorScene/`). `*TextSet`은 INI 키를 그 화면의 이름 있는 필드로 묶는다.
문자열 값이나 언어 분기를 C++에 복제하지 않는다. 폴더와 `YOUMU.Client.vcxproj.filters`의 `Texts` 트리는 같다.

## 언어파일 교체

- 읽는 파일: `<자산 루트>/Languages/{ko,en,ja}.ini`. 개발 실행은 `Client/Assets/Languages`, 배포는 EXE 옆 `Asset/Languages`.
- `Client/Assets/Languages`는 Git에서 제외된 사본이다. 빌드마다 원본 `Client/Texts/Languages`와 크기·시각이 다르면 덮어쓴다
  (사본을 직접 고치지 않는다). 배포본의 번역을 바꾸려면 배포 폴더의 `Asset/Languages`에 INI를 넣는다.
- `TextCatalog` 생성 때 한 번 읽는다. 고친 뒤에는 게임을 다시 실행한다. 언어 전환과 그리기 중에는 파일을 읽지 않는다.
- `Get(key)`: `ExplanationKeys`의 키는 선택 언어로, 나머지는 영어로 읽는다. `Get(language, key)`는 특정 언어 팩을 직접 읽는다.
- 찾는 순서: **선택 언어 파일 → 외부 `en.ini` → EXE에 든 영어 기본 문구**. 영어 기본 문구는 빌드가 원본 `en.ini`에서 생성한다
  (`Scripts/GenerateEnglishTexts.ps1`). 한국어 C++ 상수로 돌아가는 경로는 없다.
- 번역하지 않는 것: 곡명·아티스트·패턴 이름·폴더, 장치·물리 키 이름, 차트·엔진이 준 진단 원문, PNG에 그려진 글자(스킨 자산).
  런타임 진단은 View가 원문에 현재 언어 접두사를 붙이므로 언어를 바꾸면 표시 중인 오류 제목도 바뀐다.
- 플레이 옵션의 글자(패널 이름, 결과 타일 글자, 곡 선택 기록 줄 약어)는 `[PlayOptions]` 표가 소유한다. 쓰는 곳이 달라도 글자가
  같으면 키 하나를 같이 쓴다(`ignoreScroll` = `NSV`: 패널 스위치·결과 타일·기록 줄). 코드에 옵션 글자를 적지 않는다
  (`RecordOptionMarksOf`, `Texts/PlayOptionMarks.h`).
- 숫자 뒤 단위는 `[Common]`의 접미사 키 하나씩이다(`millisecondsSuffix` ` ms`, `bpmSuffix` ` BPM`, `multiplierSuffix` `x`,
  `percentSuffix` `%`; 키 이름은 `Presentation/DisplayText.h`). 단위만 따로 쓰는 자리(단위 탭, 숫자 상자의 단위)는 앞 공백을 뺀다
  (`display_text::UnitOf`). 플레이 옵션 값은 모두 같은 규칙으로 쓴다(`Records/RecordOptionText.h`: 배수는 둘째 자리까지 뒤 0 없이
  `1.5x`, BPM은 정수 `195 BPM`, 백분율 `35%`).
- 읽은 문자열은 실행 중 불변이다. `TextCatalog`는 복사·이동할 수 없고, 화면의 `string_view`는 카탈로그보다 오래 살지 않는다.

INI 문법:

| 항목 | 규칙 |
| --- | --- |
| 인코딩 | UTF-8(BOM 선택), LF/CRLF |
| 섹션·키 | 대소문자 구분. 중복 키는 처음 값만 쓴다 |
| 주석 | 빈 줄, `;`/`#`로 시작하는 줄. 값 안의 `;`/`#`는 자르지 않는다 |
| 값 | 따옴표 없으면 양끝 공백 제거. 따옴표 값은 공백 보존, `\n` `\r` `\t` `\\` `\"` 이스케이프. 빈 값은 빈 문구 |
| 서식 | 영어 기본본과 인수 개수·서식 지정자가 같아야 한다. `{}`를 `{0}`, `{1}`로 바꿔 순서를 바꿀 수 있으나 자동/명시 인덱스를 섞지 않는다. 글자 중괄호는 `{{`, `}}` |
| 오류 | 잘못된 UTF-8·NUL은 그 파일을, 잘못된 구문·이스케이프·서식은 그 항목만 버린다. 알 수 없는 키와 버린 항목은 로그의 `texts:` 줄에 남고 시작을 막지 않는다 |

정확도(`99.99%`)는 언어 파일 서식이 아니라 `Presentation/AccuracyText.h`가 모든 화면에 같은 형식으로 만든다.

## 게임 이름과 버전 변경

- `Client/Texts/GameIdentity.props`의 `GameDisplayName`이 유일한 원본이다(지금 `Y's Orchestral Unison: Melodic Ultimatum`).
- 빌드가 `Scripts/GenerateGameIdentity.ps1`로 `GameIdentity.h`의 전역 UTF-16 `GameName`과 `GameVersion`을 생성한다(직접 고치지 않음).
  시작 오류 창과 치명적 오류 창의 제목은 `GameName`이다.
- 버전의 원본은 같은 파일의 `GameVersion`이다(지금 `v0.3.1`, ID-01.6). 로그 첫 줄에도 적는다.
- 게임 창 제목은 `GameWindowTitle`(`Texts/WindowTitle.h`)이 만든다: `Y's Orchestral Unison: Melodic Ultimatum v0.3.1`.
  감시 모드의 `[감시 모드]`는 그 뒤에 붙는다.
- EXE 이름도 같은 속성에서 나온다. 콜론은 ` -`로 바뀐다: `Y's Orchestral Unison - Melodic Ultimatum.exe`.
- 코드·프로젝트·Scene ID·자산 캐시의 제품 식별자는 `YOUMU`이며 표시 이름과 따로 관리한다.

## 언어와 글꼴 추가

- `TextCatalog.cpp`의 `LanguageProfile`이 언어 이름과 `TextFont`를 묶는다. 지금 세 언어 모두 Windows `Segoe UI`와 시스템 fallback이다.
- 글꼴 출처: `TextFontSource::System`(설치된 글꼴), `File`(배포 파일, 옆에 라이선스), `Memory`(EXE에 든 bytes, `UiFonts`의 내장 글꼴,
  [내장 글꼴](Assets.md#내장-글꼴)).
- 리디자인 화면의 글꼴은 `UiFonts::Text(문자열)`(Nunito, 한글·가나·한자가 있으면 Noto Sans KR)과
  `UiFonts::Number(굵기, 기울임)`(Barlow Semi Condensed)이 고른다. 굵기·크기는 각 View가 정한다.
- 입력칸은 엔진 입력칸이라 다른 글자와 같은 렌더러·글꼴을 쓴다(`Presentation/UiTheme`: 숫자 칸은 `UiFonts::Number`,
  글자 칸은 `UiFonts::TextSet`으로 글마다 고른다).

언어를 추가할 때:

1. `Language`, 파일·프로필 목록, `Option.ini`의 언어 코드 매핑을 함께 추가한다.
2. 그 언어 INI를 쓴다. 빠진 키는 영어다. 화면별 C++ 언어 표는 만들지 않는다.
3. `TextCatalog::SetLanguage` 뒤 `Revision()`을 보는 View가 문구와 글꼴을 다시 적용하는지 확인한다.

### UiFonts 소유권

`Presentation/UiFonts.h`의 `UiFonts`는 내장 글꼴 면을 생성할 때 한 번 찾아 가진다. `YOUMUGame`이 값 멤버 `fonts_`로 소유하고
Scene·View·공용 부품에 const 참조로 빌려준다. 테스트는 자기 `BuiltInAssets`로 직접 만든다.

## 렌더링 수명

- `TextCatalog`가 문구와 글꼴 선택을 소유한다. Client는 DirectWrite 객체나 아틀라스 UV를 갖지 않는다.
  배치·측정·아틀라스 수명은 엔진 [텍스트 계약](../../Dependencies/PhantomCore/Docs/TextRendering.md)이 소유한다.
- 긴 제목은 원본 글을 유지하고 측정 폭이 영역을 넘을 때만 픽셀 단위로 순환한다. 스크롤 단계마다 문자열을 다시 만들지 않는다.
- 글자의 논리 크기와 줄바꿈은 창 크기와 무관하다. 라벨 하나는 앞 1,000 UTF-16 단위까지만 그린다.
  em 160px(창 높이 1080 기준)보다 큰 글자는 확대해 그리므로 그런 글자는 그림 파일을 쓴다.

## 옵션 패널

`Client/Presentation/OptionsPanel.*`은 로고와 곡 선택 View가 조립하는 공통 서랍이다
([UI-02](../Design/Decisions.md#ui-02-ui-리디자인), [옵션 패널](../Design/UI.md#옵션-패널)).
치수·색·글자 모양은 `OptionsPanel/Submodules/OptionsPanelStyle.h`에 있다.

- 여닫기: 로고의 옵션 버튼, 곡 선택 하단의 톱니 버튼, 두 화면의 `Ctrl+O`. 열린 서랍은 닫기(✕)나 `ESC`로도 닫는다.
  서랍 밖을 눌러도 닫는다([열린 동안의 뒤 화면](#열린-동안의-뒤-화면)).
  왼쪽 밖에서 0.2초 동안 들어온다. 닫는 프레임의 `ESC`는 뒤 화면에 가지 않는다. 닫을 때 펼친 드롭다운·끌기를 정리한다.
- 모든 선택은 즉시 적용·저장한다. 확인 버튼과 설명 문단이 없다.
- 왼쪽은 분류 막대(General·Display·Visual·Audio·Input), 오른쪽 본문은 그 섹션들이 이어진 한 줄이다
  ([UI-02.32](../Design/Decisions.md#ui-02-ui-리디자인)). 분류를 누르면 그 섹션 머리로 스크롤하고, 직접 스크롤하면 맨 위에 걸린 섹션의
  분류가 켜진다. 끝에 가까워 머리가 맨 위까지 올라가지 못하는 섹션은 전체가 보일 때 켜진다(마지막 섹션은 끝까지 내렸을 때).
  분류를 누른 뒤에는 손으로 스크롤할 때까지 그 분류가 켜져 있다. 분류를 옮기는 키는 없다. 분류를 옮기면 펼친 드롭다운과 입력
  대기를 정리한다.
- 분류 막대에 마우스를 0.3초(`ui_dwell::RailExpandSeconds`) 올리면 막대가 펼쳐져 이름을 보인다. 버튼 사이를 옮겨 다녀도 시간은
  이어지고, 밖으로 나가면 접힌다.
- 스크롤: 휠, 공용 [스크롤바](#스크롤바), 가운데 버튼 끌기, 빈 영역 왼쪽 버튼 끌기(본문 빈 곳은 엔진 ScrollView의 끌어 스크롤, 서랍의 나머지 빈 곳은 서랍이 처리).
  스크롤 위치와 켜진 분류는 같은 View에서 다시 열 때 유지하고 저장하지 않는다.
- 안내 칸: 본문 밖 아래에 둔다. 저장·적용 실패는 빨강, 출력 방식 대체·드라이버 없음·`Option.ini` 읽기 경고·다시 시작 안내는
  금빛 갈색. 안내가 없으면 칸도 없다.
- 모션 속도 설정은 폐기했다. 추가하지 않는다.

| 섹션 | 항목 | 클래스 |
| --- | --- | --- |
| General | 설명 언어, [Songs 폴더 목록](#songs-폴더-목록) | `OptionsGeneral`, `OptionsSongFolders`, `SongFolderDialog` |
| Display | 해상도, 창 모드, 화면 위치, `Song text`, 프레임 제한, 키빔 불투명도, 배경 밝기 | `OptionsDisplay` |
| Visual, `Skin` | 스킨 목록, 자리마다 고르는 창을 여는 `Mix skins`([스킨 조합](Assets.md#스킨-조합)) | `OptionsSkin`, `SkinMixDialog` |
| Visual, `Difficulty` | 보이는 난이도의 `Scale`, `Goal`, `Type` | `OptionsDifficulty` |
| Visual, `Difficulty` 아래(Taiko) | `Taiko style`: 도구 탭(`Keyboard`·`Drum`)과 그 아래 목록(`Easiest`, 그 도구의 타법. 순서와 이름은 [난이도 상세](SongSelect.md#난이도-상세)와 같다) | `OptionsTaiko` |
| Audio | 음량 셋, 미들웨어, 출력 방식, 드라이버, 오디오 버퍼, `Strict clock sync` 스위치, 음악 불러오기, 글로벌 오프셋과 그 옆의 출력 지연(`Latency`, 숫자만) | `OptionsAudio` |
| Input | 재시작 키, 모드별 키 줄·키 카드와 키 설정 창 | `OptionsInput` |

- 분류(`OptionsCategory`)는 이름·아이콘과 그 안의 묶음(`OptionsGroup`)들이다. 목록은 `OptionsPanel.cpp`의 `CreateCategories` 한 곳에 있다.
  묶음은 자기 항목만 만들고, 작은 제목이 있으면 공용 `OptionsHeading`을 첫 칸으로 둔다.
- 모드의 난이도 옵션은 `OptionsModes`의 목록이 만들어 공통 난이도 묶음 뒤에 둔다. 항목 이름은 `[Modes]`의 모드 이름과
  `[Difficulty]`의 `styleFormat`으로 만든다.

#### Songs 폴더 목록

규칙은 [FMT-01.26](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본)이다. 줄마다 별, 이름과 그 아래 경로, 깃펜, ✕가 있다.

| 조작 | 동작 |
| --- | --- |
| 별 | 새 곡을 넣는 폴더로 정한다. 그 폴더의 별만 금빛이다. 모든 폴더에 붙일 수 있다 |
| 줄 | 그 줄을 고른다. `↑` `↓`는 고른 줄을 옮긴다. 순서는 곡 선택 드롭다운의 순서다 |
| 깃펜, `Add` | 창을 연다. 깃펜은 지금 값으로, `Add`는 빈 값으로 열린다 |
| ✕ | 목록에서만 뺀다(파일은 그대로). 기본 폴더 하나만 남았으면 꺼진다 |

- 여섯 줄까지는 목록이 늘어나고 아래 섹션이 그만큼 내려간다. 일곱 줄부터는 목록 안에서 스크롤한다. 목록 위의 휠은 목록이 끝에
  닿아도 목록의 것이다. 옮기거나 더한 줄은 보이는 자리로 스크롤한다. 32개면 `Add`가 꺼진다.
- 지난 탐색이 찾지 못한 폴더는 이름이 흐려지고 경로 뒤에 붉은 `— not found`가 붙는다.
- 이름과 경로가 줄보다 길면 `…`로 줄인다.
- 창(`Songs folder`): `Name`, `Folder`(누르면 `Browse…`와 같음), `Cancel`, `OK`.
  - 폴더를 고르면 이름이 그 폴더 이름으로 채워지고 선택되어, 바로 치면 바뀐다. 직접 지은 이름은 폴더를 바꿔도 그대로다.
  - 받을 수 없으면 `OK`가 꺼지고 아래 왼쪽에 이유가 나온다(`Name already used`, `Overlaps another folder` 등). 치는 동안 바로 바뀐다.
    이름이나 폴더가 비었으면 이유 없이 꺼진다.
  - `Enter`는 `OK`, `ESC`는 `Cancel`이다. IME 조합 중에는 둘 다 IME의 것이다.
  - 게임의 기본 폴더를 고르면 경로를 빈 값으로 저장해 게임을 옮겨도 따라간다.

- 드라이버 목록은 지금 출력 방식이 준 실제 장치만 보인다. 출력 방식·드라이버는 바로 바꾼다(재시작 불필요).
  실패하면 이전 선택을 유지·복원하고 안내 칸에 알린다. 쓸 장치가 없으면 드라이버 칸을 끈다.
- 언어를 고르면 활성 화면의 문구를 바로 다시 그린다. 스킨은 `Skins` 폴더 이름을 저장한다([자산·스킨](Assets.md)).
- 서랍 그림은 스킨 `[Options]`, 아이콘은 `[Common]`의 `Icons.*`다.

### 열린 동안의 뒤 화면

서랍이 열린 동안 뒤 화면은 입력을 받지 않는다. osu!lazer의 설정 패널과 같은 동작이다
([UI-01](../Design/Decisions.md#ui-01-화면과-키-설정)). 로고·게임 곡 선택·에디터 곡 선택이 같다.

| 조작 | 동작 |
| --- | --- |
| 서랍 밖에서 누르고 밖에서 놓기(왼쪽·오른쪽·가운데 버튼) | 서랍만 닫는다. 그 클릭은 뒤 화면에 가지 않는다 |
| 서랍과 밖에 걸친 누르기와 놓기(막대를 끌다가 밖에서 놓기 등) | 닫지 않는다 |
| 서랍 밖의 휠 | 포인터 아래의 목록을 움직인다. 서랍은 열려 있다 |
| Enter·Space·방향키·`Ctrl+F`·`F1` 등 뒤 화면의 키 | 아무 일도 하지 않는다 |
| `F7`·`F12`·Alt+휠 | 서랍과 관계없이 동작한다 |

- 뒤 화면은 절반 밝기로 어두워지고 서랍 폭의 5%(21.6)만큼 오른쪽으로 움직인다. 서랍과 같은 0.2초 동안 움직인다.
  화면의 판(board) 노드 하나를 옮기므로 배치와 hit test는 그대로다.
- 닫기 시작하면 바로 뒤 화면이 입력을 받는다. 미끄러져 나가는 동안의 클릭과 키도 동작한다.
- 드롭다운 목록이 열려 있으면 밖의 첫 클릭은 목록만 닫는다. 숫자를 치던 중이면 친 값을 적용하고 닫는다. 키를 기다리던 중이면
  기다리기를 취소하고 닫는다. 키 설정 창이 열려 있으면 그 창이 화면 전체를 막아 닫히지 않는다.
- osu!lazer와 다른 점: 서랍에 설정 검색이 없다(미구현). 그래서 글자 입력은 아무 일도 하지 않는다.

### 음량

Audio 섹션 맨 위의 `Master volume`은 0–100%, `Music volume`·`Effects volume`은 0–200% 막대다. 각각 한 줄에 항목명·막대·백분율을 둔다.
누르거나 끄는 동안 값이 보이고 놓을 때 한 번 저장한다. 저장에 실패하면 저장된 값으로 돌아가고 안내 칸에 오류를 낸다.
마지막 움직임과 놓기가 한 Update에 와도 놓은 값을 저장한다. 서랍은 그 Update의 자기 action을 모두 받는다(곡 선택·타이틀 모두).
막대는 엔진 슬라이더다([버튼·스위치·탭·슬라이더](#버튼스위치탭슬라이더)). 끄는 중에 끊기면(서랍 닫힘, 창 비활성) 값이 돌아가고
저장하지 않는다.
배율은 백분율에 비례하고 전체 음량이 두 값을 함께 줄인다(전체 50%·음악 50% → 음악 0.25배).
음악과 효과음 중 하나라도 100%를 넘으면 둘 다 둘 중 큰 값으로 나눠 큰 쪽이 1배가 된다(`AudioVolumes`).
배율 = 전체 × 값 / (100 × max(100, 음악, 효과음)).

| 전체 | 음악 | 효과음 | 음악 배율 | 효과음 배율 |
| --- | --- | --- | --- | --- |
| 100 | 50 | 100 | 0.5 | 1 |
| 100 | 200 | 100 | 1 | 0.5 |
| 100 | 150 | 300 | 0.5 | 1 |
| 50 | 200 | 100 | 0.5 | 0.25 |
| 100 | 0 | 300 | 0 | 1 |

- 둘 다 100% 이하면 각 값이 그대로 배율이다. 0%는 언제나 무음이다.
- 음악·효과음 막대는 값이 막대 길이보다 많아 포인터로 모든 정수에 닿지 않는다. 그래서 끄는 값이 100%에서 막대 한 단위가
  덮는 값 안이면 100%를 보이고 놓으면 100%를 저장한다(`OptionsPercentSlider::Binding::mark`).

- 음악: 플레이 음원(`Music` bus), 곡 선택 미리듣기, 타이틀 음악 플레이어, 에디터의 곡.
- 효과음: 그 밖의 모든 bus(HitSound·TickSound·UserInputFeedback·UI)와 에디터의 히트사운드·메트로놈.
  YME `#Volume` 자동화는 이 배율 위에 곱한다([Audio](Gameplay/Audio.md#실시간-오디오-효과)).
- 미리듣기·타이틀 플레이어는 저장 즉시 따라가고 페이드에도 같은 배율을 곱한다. 플레이·에디터·리트라이는 진입 때 값을 실행 요청에
  복사하고, 실행 중 저장된 음량이 바뀌면 다시 적용한다.
- 엔진에 전체 출력 음량이 없으므로 각 재생 경로가 자기 음량에 배율을 곱한다.

#### Alt+휠 음량

어느 화면에서든(플레이 중 포함) Alt를 누른 채 휠을 돌리면 음량이 바뀐다(`Presentation/VolumeOverlay`).

- 한 칸 5%. 한 칸보다 적게 도는 휠(터치패드 등)은 한 칸이 찰 때까지 모은다. 반대로 돌리거나 Alt를 떼면 모은 것을 버린다. 전체는 0–100%, 음악·효과음은 0–200%. 바꿀 때마다 옵션 값에 반영하고, 파일에는 게임을 끝낼 때 쓴다(아래 "저장").
  플레이·에디터는 다음 프레임에 적용한다.
- 음량만 바뀐 반영은 `OptionSettings::VolumeRevision`만 올린다([UI-01.34](../Design/Decisions.md#ui-01-화면과-키-설정)).
  옵션 서랍은 그때 음량 줄만 갱신하고(`OptionsGroup::OnVolumesChanged`), 다른 옵션이 바뀌면(`Revision`) 전처럼 서랍 전체를 갱신한다.
  막대 높이는 그 음량의 범위에 대한 비율이다(음악·효과음 100%는 막대의 절반).
- 바꾸는 동안 오른쪽 아래(F7 띠 위)에 남색 판의 세 막대(Master·Music·Effects)가 보인다. 포인터가 막대 위면 그 음량을,
  아니면 전체 음량을 바꾼다. 바꾸는 막대는 금색이다.
- 마지막 변경 1.2초 뒤에 사라진다. Alt를 누른 채 포인터가 판 위에 있으면 남는다.
- Alt를 누른 동안 화면들은 휠을 받지 않는다(`Presentation/SceneWheel.h`의 `SceneWheelDelta`).

### 키 설정

모드가 제공한 입력과 기본 binding을 모드 단위로 편집한다. 편집 형태는
[모드 표현 등록부](../../Client/Presentation/ModePresentation.cpp)가 정한다. 키 오버레이를 등록한 모드는 Input 섹션의 카드 하나로
키 설정 창을 열고, 등록하지 않은 모드는 바인딩·칸마다 한 줄을 둔다.

- 키 설정 창은 화면 전체를 막으로 덮고 서랍보다 앞에서 입력을 받는다. 열린 동안 창 안의 노드만 동작한다.
- 열은 레이아웃의 바인딩 순서이고 열 머리는 등록부가 가리키는 입력 패널의 키 그림이다.
  열마다 메인 키 한 칸과 보조 키 세 칸이 있다. 보조 키를 비우는 ×는 마우스를 올렸을 때만 보인다.
- 칸을 고르고 새 키를 누르면 저장한다. 같은 모드의 다른 칸이 쓰는 키를 지정하면 그 칸(메인 키 포함)이 미지정이 되고 새 칸에 들어간다.
  미지정 칸은 입력을 받지 않는다. 모든 모드 공통 동작이다.
- 빈 칸 허용은 레이아웃의 `allowUnassignedKeys`로 모드가 선언한다. 허용하지 않는 레이아웃은 키 옮기기 저장을 거부한다.
- 예약 키: ESC·Space·F7과 재시작 키(그리고 Space가 아닌 SKIP 키)는 연주 키로 쓸 수 없다. 거부하면 창 아래에 오류를 보인다.
  `ESC`는 입력 대기를 취소하거나 창을 닫는다.
- 입력은 단일 Win32 Virtual-Key다. 키 조합·마우스 binding·런타임 DLL 모드 로더는 미구현이다.
- Taiko 기본 키(왼쪽 캇·왼쪽 동·오른쪽 동·오른쪽 캇): 메인 D·C·M·K, 첫 보조 F·V·N·J.

재시작 키(Input 섹션 맨 위): 플레이 중 0.5초 길게 누르면 시도를 처음부터 다시 한다. 칸을 누르고 새 키를 누르면 저장한다.
설치된 모드의 연주 키와 ESC·Space·F7, 플레이 화면 키(−/+, F9)는 거부하고 입력 대기를 유지한다. 플레이는 진입 때의 재시작 키를 복사해 쓴다.

`IPlayGameMode::InputLayout`이 stable mode/binding ID, 표시 이름, semantic action, 기본·보조 키 목록을 준다.
`ResolveInputLayout`이 기본값과 저장된 변경값을 검증하고, `PlaySession`이 해결된 목록을 소유해 판정·held·키 불빛·입력 기록에
같은 매핑을 쓴다. 새 모드를 잇는 절차는 [게임 모드 추가](../Contributing/AddingGameMode.md)에 있다.

### 해상도·오프셋과 책임

- 서랍의 숫자 상자(해상도 너비·높이, 글로벌 오프셋)는 엔진 숫자 상자(`NumberBoxComponent`, 모양은 `NumberBoxLook`)이고,
  서랍 규칙은 `OptionsNumberBox`가 맡는다. 상자 자체의 동작은 엔진
  [숫자 상자](../../Dependencies/PhantomCore/Docs/Visual2DArchitecture.md#버튼스위치탭슬라이더숫자-상자)다.
  - 클릭하면 입력을 시작한다. 입력이 끝날 때(Enter, 다른 곳 누르기, 다른 키보드 편집 시작, 서랍 닫힘) 친 값을 적용한다.
    숫자로 읽을 수 없는 글은 지금 값으로 돌아가고, 범위 밖 수는 끝값이 된다.
  - 입력 중 휠 한 칸·↑↓는 한 단계씩 바꾸고, 그 단계는 입력이 끝날 때 한 번 적용한다(누른 채 반복해도 한 번).
  - `ESC`는 친 글만 버린다(휠·↑↓로 바꾼 값은 남아 적용된다). 서랍이 열린 동안이면 서랍도 닫는다.
  - 누른 채 좌우로 4px 넘게 끌면 끌기다. 누를 때 값에서 바뀌고 놓을 때 한 번 적용하며 입력을 시작하지 않는다.
    끄는 중에 끊기면(창 비활성, Esc, 서랍 닫힘) 값이 곧바로 돌아가고 적용하지 않는다.
  - 키보드 편집은 서랍 전체에서 하나다. 상자가 포커스를 얻으면 치던 화면 위치 숫자·키 입력 대기·다른 상자의 입력이 끝나고
    (기다리던 단계는 먼저 적용), 그런 편집이 시작되면 상자가 지금 값으로 돌아가 포커스를 놓는다.
  - 화면이 사라질 때 기다리던 단계는 오프셋이면 저장하고, 해상도면 버린다(화면이 끝나는 중에는 창 서비스를 쓸 수 없다).
    이때 서랍을 다시 그리지 않는다.
- 해상도 칸은 드롭다운과 그 아래 너비(`W`)·높이(`H`) 숫자 상자다.
  - 드롭다운 목록은 현재 모니터가 지원하는 픽셀 크기다. 창 크기가 목록에 없으면 마지막 항목 `Custom (W × H)`로 보인다.
    고르면 client 영역 크기를 바꾸고 저장하며, 두 상자도 그 크기를 보인다. 두 변을 바꾸므로 기다리던 단계는 버린다.
  - 너비는 256..모니터 너비, 높이는 144..모니터 높이의 정수다(모니터 크기를 모르면 16384까지). 창이 모니터보다 크면
    (더 큰 모니터에서 옮겨 옴) 그 변의 끝은 창의 변이다. 두 상자는 따로 움직이고 비율을 묶지 않는다.
  - 상자는 자기 변을 창의 다른 변과 함께 적용한다. 단계(휠·↑↓)와 끌기 Canvas 1px은 1px이다.
  - 저장하는 크기는 창이 실제로 받은 크기다(Windows가 최대 크기로 줄일 수 있음). 저장에 실패하면 이전 크기로 되돌린다.
  - 크기는 Windows 배율과 상관없는 물리 픽셀이다(엔진이 Per-Monitor V2 DPI 인식, [창 제어](../../Dependencies/PhantomCore/Docs/WindowControl.md)).
    그래서 150% 배율의 4K 모니터에서 3840 × 2160을 고르면 화면을 덮고, 늘린 비트맵이 아니라 그 픽셀로 그린다.
  - 엔진 WindowControl 서비스가 없는 offscreen context에서는 칸을 끈다.
- 글로벌 오프셋 칸은 정수 ms(범위 int32, 단위 `ms`) 숫자 상자다. 적용은 저장이다.
  - 소수는 정수로 반올림하고(1.5는 2), int32 밖의 수는 끝값이 된다. 단계와 끌기 Canvas 1px은 1ms다.
- +100ms는 음원에 비해 노트·틱·마디선·BPM·YME 지점/영역 끝점을 100ms 늦춘다. 음원 시작은 차트 타이머 0ms 그대로이고
  효과 보간의 구간 길이는 유지한다. 다음 플레이·에디터 진입부터 쓴다.
- `MusicalTimeline`의 실행용 정수 µs 오프셋으로 컴파일한다. 원본 YMP/YME와 Pattern Offset은 고치지 않는다
  (에디터 Copy/Replace/타이밍 수정/저장 포함). 패턴별 개별 오프셋은 여기에 더해진다([개별 오프셋](Gameplay/Audio.md#개별-오프셋)).

책임(`Client/Presentation/OptionsPanel/Submodules`):

| 클래스 | 맡은 일 |
| --- | --- |
| `OptionsPanel` | 서랍 틀, 분류 막대와 섹션 배치·스크롤, 여닫기, 입력 분배, 저장과 안내 칸. 선택을 엔진 API에 넘긴다 |
| `OptionsGroup`(섹션마다 하나 이상) | 자기 칸을 만들고 고치고 자기 입력을 처리해 저장한다. 옵션을 더할 때는 그 묶음 클래스만 고친다 |
| `OptionsContext` | 묶음이 패널을 보는 유일한 인터페이스(저장, 안내 칸, 배치 위치, 키보드 편집·펼친 드롭다운은 하나씩) |
| `OptionsHeading`, `OptionsPercentSlider`, `OptionsPanelStyle` | 작은 제목, 백분율 줄(Audio·Display: 엔진 슬라이더와 저장), 치수·색·글자 모양 |
| `App/OptionSettings` | 지속 값의 검증과 메모리 반영(`Save`), 종료 때 원자적 파일 쓰기(`WriteFile`). 창·오디오 핸들을 갖지 않는다 |

## 툴팁

엔진 `Tooltip`([공용 부품](../Design/UI.md#공용-부품)). View마다 하나를 가지고 컨트롤에 이름·보조 글자·단축키를 등록한다.
모양은 `UiTheme::Tooltip`, 단축키 글을 칩으로 나누는 규칙은 `ui_kit::Hint`다. 엔진 동작 계약은 엔진
`Visual2DArchitecture.md`의 "툴팁"이다.

- 남색 판에 흰 13px 글(큰 툴팁 15px), 보조 글은 흰 66%. 키 칩은 Barlow 12px, 흰 14% 칩에 흰 26% 윗줄.
- 컨트롤 아래에 놓고 공간이 없으면 위로 연다. 이름만 있는 긴 툴팁은 최대 폭(300, 큰 툴팁 380)에서 여러 줄로 나눈다.
  `TooltipSide::Right`는 컨트롤 오른쪽(공간이 없으면 아래), `large`는 큰 글자다. 지금은 곡 선택의 기록 줄만 둘 다 쓴다.
- 단축키는 이름 오른쪽의 글자 칩이다. `Ctrl+O`는 `+`로 이은 칩 둘, `Esc / Enter`는 `/`로 나눈 대안.
- 색 띠(`TooltipBand`)는 Barlow 13px 굵기 800 글자를 띠 가운데에 둔다. 스타일 글자색은 `theme::Ink`다. 띠가 글자색을 주면
  그 색을 쓴다. 지금은 곡 선택 JudgeLevel 칸만 쓰고, 그 띠는 Rec. 709 luma 0.5 미만 바탕에 흰색, 나머지에 `theme::Ink`를 준다
  ([곡 선택](SongSelect.md)).
- 포인터가 컨트롤(또는 그 자식)에 0.5초 머물면 나타난다. 사라진 지 0.3초 안에 다른 컨트롤로 옮기면 0.06초 뒤에 바뀐다.
  시간 값은 `UiTheme.h`의 `ui_dwell`에 있고, 재는 것은 엔진의 `Visual2DInputRouter`다.
- 누르기·휠·키 입력에 사라지고 포인터가 다른 컨트롤로 옮길 때까지 다시 나타나지 않는다.
  화면 전환, 팝업·서랍·덧붙임 메뉴가 덮은 동안에도 숨긴다. 키보드 포커스로는 나타나지 않는다(포커스 체계 없음).
- 이름은 항목명이라 영어이며 `[Tooltips]` 키에서 읽는다.
- 줄 힌트: 포인터를 받지 않는 컨트롤 안의 한 줄(곡 카드의 곡명·아티스트)도 등록할 수 있다. 포인터가 그 줄 위에 있을 때만
  나타나고 카드 누르기는 그대로다.
- 쓰는 곳: 곡 선택, 타이틀 음악 플레이어, 옵션 서랍, 결과 화면. 등록한 컨트롤은 각 View에 있다.
  검색칸은 툴팁이 없다.

## 드롭다운

엔진 `Dropdown`(목록은 `PopupList`, 겹침 층에 연다)을 `UiKit`으로 만든다. 옵션 서랍, 곡 선택(정렬·기록·모드), 곡 필터,
Play options가 쓴다. 엔진 동작 계약은 엔진 `Visual2DArchitecture.md`의 "목록과 드롭다운"이다.

| 모양(`UiTheme`) | 값 글자 | 쓰는 곳 |
| --- | --- | --- |
| `FormDropdown` | 14px 600 잉크 | 옵션 서랍, 곡 필터 모드, Play options 게이지 |
| `CompactDropdown` | 13px 600 잉크 | 정렬, 기록 선택 |
| `ModeDropdown` | 16px 900 코발트 글자 | 아래 띠의 모드 |

- 상자는 값과 오른쪽 꺾쇠다. 바탕·밑줄은 쓰는 화면(스킨 부품, 입력칸 색)이 정한다. 항목이 없으면 흐린 `No items`,
  꺼진 상자는 열리지 않는다.
- 목록: 줄 34, 8.5줄이 보이고 넘치면 휠이나 [스크롤바](#스크롤바)(12px)로 스크롤한다. 흰 판에 상자 쪽 가장자리 코발트 선 3,
  고른 항목은 체크와 굵은 코발트 글, 가리킨 항목은 옅은 코발트 칠과 왼쪽 막대. 최대 너비 360, 아래 공간이 없으면 위로,
  위아래 모두 없으면 넓은 쪽에 짧게 열고 나머지는 스크롤한다.
- 항목을 누르거나 Enter: 상자 노드의 `SelectionChanged`. 목록 밖 누르기·휠, Esc, Tab: 고르지 않고 닫힌다(`Dismissed`).
  그 누르기는 아래 컨트롤에 가지 않는다.
- 열린 목록이 키보드를 받는다: ↑↓, Home·End, PgUp·PgDn(8줄). 친 글은 상자 자리의 검색 칸(흰 바탕, 값과 같은 글꼴, 꺾쇠 앞까지)에 보이고
  목록은 그 낱말이 모두 든 항목만 남긴다(osu!lazer 드롭다운과 같음). 비교는 엔진 `SearchText`: Unicode 대소문자 무시, 전각 공백도 낱말 구분, 한글은 자모 낱자로 비교해 조합 중(ㅎ·하·한·한ㄱ)에도 결과가 튀지 않는다. 맞는 항목이 없으면
  `No matches` 한 줄. Esc는 검색 글을 먼저 비우고, 비어 있으면 닫는다. 동작 계약은 엔진 문서의 "검색"이다.
- 목록이 열린 동안 키와 휠은 목록의 것이다. 곡 선택·타이틀은 멈추지 않고(애니메이션, 기록, 옵션 서랍) 자기 처리기에는 키와
  휠을 뺀 입력을 준다. 목록에서 고른 값은 같은 프레임에 화면에 반영된다.
- 곡 선택·타이틀이 가려지거나 경고 대화상자가 뜨면 열린 목록을 닫는다. 옵션 서랍은 목록이 열린 동안 본문을 휠로 스크롤하지 않는다.
- 스킨 그림을 쓰지 않는다.
- 미구현: 키보드로 열기([UI 미구현 목록](../Design/UI.md#미구현-목록)).

## 스크롤바

곡 목록, 옵션 서랍 본문, 즐겨찾기 폴더 탭(가로)은 엔진 `ScrollView`·`Scrollbar`를 `UiKit`으로 만든다.
스크롤 위치의 주인은 `ScrollView` 하나다. 막대·휠·화면 코드(포커스 곡 보이기, 섹션 이동)는 모두 그것을 읽고 바꾼다.
모양(색, 잡는 폭)은 `UiTheme`, 휠 한 칸의 거리는 쓰는 화면이 정한다. 드롭다운 목록도 같은 스크롤바를 쓴다(휠 한 칸 34).

| 쓰는 곳 | 방향 | 잡는 폭 | 휠 한 칸 | 휠을 받는 곳 |
| --- | --- | --- | --- | --- |
| 곡 목록 | 세로 | 12px | 64px(곡 하나) | 목록 위(카드 위 포함) |
| 즐겨찾기 폴더 탭 | 가로 | 8px(탭 아래 틈) | 48px | 탭과 관리(별) 버튼 위 |
| 옵션 서랍 본문 | 세로 | 12px(서랍 오른쪽 끝) | 36px | 서랍 어디서나(옵션이 직접 읽음) |

- 막대는 잡는 폭의 절반 두께로 가운데에 그린다. 길이는 보이는 비율이며 최소 32px이다. 스크롤할 것이 없으면 레일과 막대를
  숨기고, 내용이 다시 늘면 다시 보인다. 화살표는 없다.
- 막대는 쉴 때 코발트 42%, 포인터 아래 62%, 잡는 동안 100%이고 레일은 7%다.
- 막대를 누르면 누른 자리를 유지한 채 끌고, 레일을 누르면 막대 가운데가 그 자리로 와서 따라간다.
  끄는 동안 포인터가 영역을 벗어나도 따라가며 버튼을 떼면 끝난다.
- 휠은 포인터 아래 컨트롤이 쓰지 않으면(버튼·카드·탭) 둘러싼 스크롤 영역으로 올라간다(엔진 휠 규칙).
- 곡 선택에서 패널이나 옵션 서랍이 보이는 동안 목록·탭은 휠을 받지 않는다. 옵션 서랍은 드롭다운이 펼쳐진 동안 본문을
  휠로 스크롤하지 않는다. 막대로 움직여도 손으로 스크롤한 것이라 레일로 고른 섹션 표시가 풀린다.
- 스킨 그림을 쓰지 않는다. Play options 등 스크롤바가 없는 팝업은 휠로만 스크롤한다.

## 버튼·스위치·탭·슬라이더

엔진 `Button`(`ButtonStyle`)·`Switch`·`TabGroup`·`Slider`를 `UiKit`으로 만든다. 엔진 동작 계약은 엔진
`Visual2DArchitecture.md`의 "버튼·스위치·탭·슬라이더"다. 모양은 `UiTheme`이 갖는다.

| 모양(`UiTheme`) | 생김새 | 쓰는 곳 |
| --- | --- | --- |
| `PrimaryButton` | 코발트 평행사변형(스킨 `Common/Buttons.Slant` 모양을 버튼 색으로 칠함, 기울기 0.375, 없으면 상자), 흰 14px 800 | 모달·경고의 주 버튼 |
| `SecondaryButton` | 흰 72% 바탕, 코발트 글자 | 모달의 Cancel |
| `GhostButton` | 바탕 없음, 코발트 글자·아이콘, 가리키면 옅은 코발트 | 모달의 닫기·Reset, 옵션 서랍 닫기, 키 설정 닫기·지우기 |
| `Switch` | 켜짐 코발트, 꺼짐 회청색, 흰 손잡이 | Play options 줄, 곡 필터·기록 필터 줄 |
| `FormTabs` | 13px 800, 고른 탭은 코발트 글자와 밑줄 | Play options 단위·모드 옵션 |
| `SegmentedTabsLook`(`OptionsPanelStyle`) | `FormTabs` 글자, 흰 칸에 옅은 코발트 테두리, 고른 탭은 코발트 바탕에 흰 글자, 밑줄 없음 | 옵션의 프레임 제한 |
| `CompactTabs` | 12px 800, 같은 색 | 기록 필터 Any/On/Off·모드 옵션 |
| `PercentSlider` | 옅은 코발트 레일, 코발트 채움, 남색 손잡이(스킨 `Options/Slider.*` 그림이 있으면 그 그림), 값 `n%` | 옵션 음량·키 빔 불투명도·배경 밝기 |

- 버튼: 놓을 때 그 위면 누른 것이다. 누른 채 밖으로 나가면 누른 모습이 남고, 밖에서 놓으면 누르지 않은 것이다.
  꺼진 버튼은 누를 수 없고 흐린 글자다. 코발트 바탕 버튼은 꺼지면 바탕이 40%(`theme::BrandOff`)로 옅어지고 글자는 흰색 그대로다.
- 스위치: 누르면 스스로 뒤집고 알린다. 화면은 초안을 바꾼 뒤 초안대로 다시 보인다(값이 없는 줄은 꺼진 채 누를 수 없다).
  이름이 붙은 스위치는 이름까지 줄 전체가 스위치다(노래·기록 필터 줄, 에디터 양식). Play options 줄은 줄 버튼이 같은 일을 한다.
- 탭: 고르면 탭 묶음이 알린다. 고른 탭을 다시 누르면 알리지 않는다. 넘치면 가로로 휠 스크롤한다.
- 슬라이더: 끄는 동안 값이 바뀔 때마다 보이고, 놓을 때 한 번 확정한다(옵션은 그때 저장). 양 끝 밖으로 끌면 끝에서 멈춘다.
- Back·GO 같은 하단 띠 블록과 경고 대화상자 버튼은 스킨 부품·`UiAlert`가 그린다.

## 경고 대화상자

`Client/Presentation/UiAlert.*`. 엔진 대화상자 틀(`Modal`: 화면을 덮는 막과 가운데 판, 겹침 층 `Modal` 단)에 그린다.
먼저 열린 대화상자 위에 뜨고, 뜰 때 펼친 목록·메뉴·툴팁만 닫는다(아래 대화상자는 그대로 남아 답한 뒤 이어진다). 버튼은
`UiKit` 버튼(주 버튼 `PrimaryButton`, 나머지 `AlertButton`, 되돌릴 수 없는 동작 `DangerButton`)이다. 나머지 두 버튼의 2px
밑줄은 가리키거나 누르는 동안 진해진다(코발트, 빨강). 긴 진단은 엔진 `ScrollView`가 스크롤한다. 치수는 `UiAlert.cpp`에 있다.

- 심각도(오류·주의·알림)는 띠와 아이콘 색으로 보인다. 아이콘은 스킨의 `Icons.alert`(알림은 `Icons.info`).
- 제목과 버튼 이름은 영어, 설명은 선택 언어다. 원문 진단(경로·오류)은 고정폭 상자에 두고 길면 그 안에서 휠로 스크롤한다.
  `Ctrl+C`가 진단 전체(없으면 설명)를 클립보드에 복사한다(글을 마우스로 고를 수 없다).
- `Enter`는 주 버튼(오른쪽 끝), `Esc`는 취소 버튼(버튼이 하나면 그 버튼)을 고른다(엔진 `Modal::KeyChoice`, 모든 대화상자의
  같은 규칙). 되돌릴 수 없는 동작(Discard 등)은 빨간 글자로 왼쪽 끝에 둔다. 대화상자를 연 프레임의 키는 답으로 쓰지 않는다.
- 막을 눌러도 닫히지 않는다. 열린 동안 화면은 자기 입력을 처리하지 않고, 아래 창의 입력칸은 키보드 포커스를 잃는다.
  에디터는 화면 위 입력칸을 그리기만 한다.
- 화면이 경고보다 좁을 때만 줄인다. 창 크기가 바뀌면 바로 가운데에 다시 둔다.

쓰는 곳: 결과 화면의 기록 저장 실패(Close·Retry, [Results](Gameplay/Results.md#화면-배치와-책임-경계)), 곡 선택에서 기록을 열지
못함(OK, [곡 선택](SongSelect.md)), 에디터 곡 선택의 osu! 가져오기 실패(OK), 에디터의 미저장 확인(Discard·Cancel·Save)과
저장·Create·붙여넣기 실패(Close, [차트 에디터](ChartEditor.md#입력칸과-대화상자)).
입력칸 하나의 잘못은 상태 문구로 알린다. osu! 가져오기 완료 안내는 없다. 시작 실패는 게임 창이 없으므로 Windows 메시지 상자다.

## 공통 UI 색상

`Client/Presentation/UiColors.h`가 공통 색을 소유한다(리디자인 팔레트는 `ui_colors::theme`). 각 화면의 Layout/Style은 그 색을
자기 표시 역할에 잇는다. 노트 종류·판정 구간·키빔의 의미 색은 게임플레이 표시 정책이 소유한다.

## Option.ini

`YOUMUGame`이 `App/OptionSettings`를 소유하고 옵션 패널에 빌려준다. 설정 파일은 이것 하나다.

- 위치: EXE와 같은 폴더. 없으면 첫 실행 때 기본값으로 만든다. UTF-8(BOM 허용).
- 주석: `;`/`#`로 시작하는 줄(앞 공백 허용). 값 뒤에 붙인 `; …`는 값의 일부로 읽힌다.
- 저장할 때 파일 전체를 다시 쓴다. 손으로 넣은 주석과 모르는 키는 사라진다. 읽을 때 모르는 섹션·키는 무시한다.
  `[Mode.<mode ID>]`의 줄은 모르는 것도 그대로 남는다.
- `[Diagnostics]`에는 게임이 키마다 받는 값과 기본값을 적은 영어 주석 한 줄을 키 위에 쓴다(빌드 속성과 무관).

| 섹션 | 키 | 기본 | 값·범위 | 비고 |
| --- | --- | --- | --- | --- |
| `General` | `Language` | Windows UI 언어 | `ko`, `en`, `ja` | 설명 언어 |
| | `SkinSet` | 없음 | `Skins` 아래 폴더 이름 하나(`/` `\` 불가) | 옛 파일에서 읽기만 한다. [`Skins/skin.ini`](Assets.md#스킨-조합)로 옮긴 뒤 뺀다 |
| | `GlobalOffsetMs` | `0` | int32 정수 ms | |
| | `SongsPath` | 빈 값 | UTF-8 경로 | 새 곡을 넣는 폴더의 경로. `[Songs]`가 없는 파일에서는 하나뿐인 [Songs 폴더](#songs-폴더) |
| `Songs` | `Folder1`, `Folder2`, … | `<SongsPath>`와 그 이름 | `<경로>\|<이름>`, 32개까지 | [Songs 폴더](#songs-폴더) |
| | `ImportFolder` | 첫 폴더 | 폴더 이름 | 새 곡을 넣는 폴더 |
| | `Shown`, `EditorShown` | 빈 값 | 폴더 이름 | 게임·에디터 곡 선택이 보일 폴더. 빈 값은 All |
| `Display` | `Width`, `Height` | `1280`, `720` | 1~16384 px | 게임 화면(client 영역) 크기 |
| | `WindowMode` | `windowed` | `windowed`, `borderless` | |
| | `WindowX`, `WindowY` | 없음 | 정수 px | 없으면 모드의 기본 배치. 기본 파일에는 쓰지 않는다 |
| | `Notation` | `first` | `first`, `romanized` | 옵션의 `Song text` |
| | `DifficultyScale` | `level` | `level`, `sr` | 보이는 난이도의 단위([난이도](SongSelect.md#난이도)) |
| | `DifficultyGoal` | `96` | `perfect`, `fullcombo`, `99`, `96`, `90`, `85` | 보이는 난이도의 기준 |
| | `DifficultyType` | `total` | `total`, `physical` | 보이는 난이도가 [최종인지 피지컬인지](Difficulty.md#재는-값) |
| | `KeyBeamOpacity` | `100` | 0~100 % | 모든 모드의 키빔 |
| | `BackgroundBrightness` | `100` | 0(검정)~100(그림 그대로) % | 플레이·로딩 배경 |
| | `RenderRate` | `double` | `display`, `double`, `unlimited` | 옵션의 "프레임 제한". 기본값은 값이 없을 때만 쓴다 |
| `Audio` | `Output` | `Automatic` | `Automatic`, `WASAPI`, `WASAPIExclusive` | [출력, 장치, 버퍼](Gameplay/Audio.md#출력-장치-버퍼). 예전 값 `ASIO`는 `Automatic`과 기본 장치로 읽는다 |
| | `DriverIndex` | `-1` | -1 이상 | 엔진이 보고한 장치 번호(0부터). `-1`은 기본 장치 |
| | `DriverName` | 빈 값 | 한 줄 | |
| | `MasterVolume`, `MusicVolume`, `EffectsVolume` | `100` | 전체 0~100 %, 음악·효과음 0~200 %(예전 최대 300 % 때 저장한 201~300은 경고 없이 200으로 읽음) | [음량](#음량) |
| | `PhantomAudioBufferLength` | `Default` | `Default`, 1~65536 샘플 | 버퍼. `Default`는 장치의 기본 버퍼. 고르면 바로 적용 |
| | `StrictClockSync` | `0` | `0`, `1` | 장치 시계가 밀어낸 소리를 제자리로 옮긴다. 고르면 바로 적용 |
| | `MusicLoading` | `whole` | `whole`, `double` | [음악 불러오기](Gameplay/Audio.md#음악-불러오기) |
| `Controls` | `RestartKey` | `192`(백틱) | 십진 Virtual-Key | 연주 키·ESC·Space·F7, 플레이 화면 키(로컬 오프셋 −/+, Debug 정지 F9) 불가 |
| | `SkipKey` | `32`(Space) | 십진 Virtual-Key | [SKIP](Gameplay/Presentation.md#skip). Space, 또는 `RestartKey`와 같은 조건이고 재시작 키가 아닌 키. 옵션 창에 칸 없음 |
| `Pause` | `ResumeLeadInMs` | `500` | 0~3000, 500 단위 | 옵션 창에 칸 없음([Pause](Gameplay/Pause.md)) |
| | `RewindMeasures` | `4` | 1~65535 | 위와 같음 |
| `Editor` | `SplitHeight` | `360` | 240~392는 8 단위, 최대 396. 논리 px | 에디터 Compose의 경계 위 높이. 옵션 창에 칸 없음 |
| | `RowOrder` | `Timing,Speed,Volume,AudioFX,HitSounds,Zones` | 행 이름 목록(쉼표) | 에디터 효과 행의 위부터의 순서. 위와 같음 |
| `Diagnostics` | `DeviceRemovedData` | `0` | `0`, `1` | [크래시 진단 기록](CrashDiagnostics.md) |
| | `GraphicsValidation`, `GraphicsAdapter`, `AllowTearing`, `SwapChainBuffers`, `WaitableSwapChain`, `RenderRateOverrideHz` | `0`, `Default`, `1`, `2`, `0`, `0` | [그래픽 장치 시험 설정](CrashDiagnostics.md#그래픽-장치-시험-설정) | 시작할 때만 읽음. 옵션 창에 칸 없음 |
| `Keys.<mode ID>` | `<binding ID>` | 모드 기본값 | 십진 Virtual-Key 목록(쉼표) | 첫 값이 메인 키. 바꾼 줄만 기록 |
| `Mode.<mode ID>` | `<이름>` | 모드가 정함 | 한 줄의 글자 | 모드가 자기 것으로 두는 옵션. 이름과 뜻은 그 모드의 코드만 안다. 모드가 쓸 수 없는 값은 없는 것으로 읽고 경고하지 않는다 |
| `Mode.Taiko` | `DifficultyTool` | `keyboard` | `keyboard`, `drum` | 보이는 난이도의 [기준 타법](SongSelect.md#난이도)의 도구(`App/TaikoSettings`) |
| | `DifficultyStyle` | `Easiest` | `Easiest`, 측정기의 타법 이름(예: `분업롤링1`) | 그 도구의 타법. 모르는 이름과 다른 도구의 타법은 `Easiest`로 읽는다 |

키별 동작:

- Songs 폴더 목록: 저장에 성공하면 곡 목록을 비동기로 다시 읽고 진행 중이던 옛 목록의 검색 결과는 버린다.
  플레이·에디터·리트라이는 진입 때의 곡 루트를 복사해 쓴다.
- `WindowMode`: `windowed`는 테두리 있는 창. `borderless`는 테두리 없이 게임 화면을 원래 크기로 모니터 가운데에 놓고 나머지를
  검게 덮는다. 어느 모드든 해상도가 모니터 전체 크기면 테두리 없이 가득 채운다. 고르면 바로 적용·저장하고 저장에 실패하면 되돌린다
  (창 배치 규칙은 엔진 [WindowControl](../../Dependencies/PhantomCore/Docs/WindowControl.md)).
  - 전용 전체 화면은 없다. 가득 채워도 Windows가 합성하는 창이라 찢어지지 않는다. 엔진이 이 상태를 유지하려고
    오른쪽 아래 1픽셀을 검게 덮는다.
- `WindowX`, `WindowY`: 게임 화면 왼쪽 위가 그 모니터 왼쪽 위에서 떨어진 픽셀. 한 줄만 있으면 다른 축은 0.
  어느 모니터인지는 저장하지 않는다. 화면에 들어가지 않는 값은 엔진이 가장 가까운 위치로 고친다.
  - 옵션의 "Screen position" 칸은 테두리 없음이고 게임 화면이 모니터보다 작을 때만 옮길 수 있다. 사각형은 놓을 때,
    X·Y 숫자 칸은 Enter를 누를 때 창을 옮기고 고쳐진 위치를 저장한다. "Center"는 저장된 위치를 지운다.
    저장에 실패하면 이전 위치로 되돌린다. 끌기 계산은 에디터의 BG 위치와 같은 `Presentation/PositionDrag`다.
  - 창 모드에서는 칸이 꺼진다. 제목 표시줄을 끌어 옮긴 위치를 `YOUMUGame`이 엔진 `TakeUserMove`로 받아 같은 두 줄에 저장한다.
- `BackgroundBrightness`: 로딩 화면의 플레이 설정 판에서 바꿔도 여기에 저장된다. 옵션의 슬라이더는 놓을 때 저장한다.
- `RenderRate`: `display`는 모니터 주사율의 1배, `double`은 2배, `unlimited`는 Update마다 한 번 그린다. 옵션에서는 `1x`·`2x`·`Unlimited`
  탭이다. 새 설치는 `double`이다. 이 줄이 있는 `Option.ini`는 그 값을 쓴다(저장할 때마다 이 줄을 쓴다). 줄이 없거나 값이
  틀리면 `double`이다. 고르면 바로 저장하고
  다음 Update에 적용한다. 판정은 입력의 QPC 시각을 쓰므로 그리는 빈도와 무관하지만, `unlimited`는 입력 시각 오차가
  프레임 한 장의 시간까지 늘 수 있다.
  다른 프로그램 창이 앞에 있으면 어느 값이든 초당 30회 이하로만 그린다(옵션 없음). Update·입력·오디오는 그대로 돈다.
- `DriverIndex`, `DriverName`: 드라이버를 고르면 둘 다 저장하고, 목록의 `Default`를 고르면 `-1`과 빈 이름을 저장한다. 다음 실행에 번호가 바뀌었으면 이름으로 찾아 복원하고, 장치가
  사라졌으면 기본 장치를 쓴다. 다른 출력 방식으로 fallback한 경우 이전 방식의 번호·이름을 적용하지 않는다.
  번호만 지정하려면 `DriverName`을 비운다. 패널의 행 번호와 드라이버 번호가 같다고 가정하지 않는다.
- `PhantomAudioBufferLength`: 고르면 바로 그 버퍼로 다시 열고 저장한다. 요청하는 값이다: 출력이 그 길이를 열지 못하면 가까운 길이로 연다
  ([출력, 장치, 버퍼](Gameplay/Audio.md#출력-장치-버퍼)).
- `MusicLoading`: 고른 뒤에 불러오는 음악부터 플레이·미리듣기·에디터가 따른다.
- `Pause`: 일시정지 메뉴에서 마지막으로 고른 값. 플레이 화면을 나갈 때 저장한다.
- `Editor`: 채보가 아니라 사람의 배치라서 모든 채보에서 같다. 잘못된 값도 경고 없이 쓸 수 있는 값으로 읽는다.
  - `SplitHeight`: 쓸 수 있는 가장 가까운 높이로 맞춘다. 정수가 아니면 기본값이다.
  - `RowOrder`: 모르는 이름과 되풀이된 이름은 버리고, 빠진 행은 기본 순서로 뒤에 붙인다.
- `Keys.<mode ID>`: 빈 칸을 허용하는 레이아웃(Taiko)의 빈 칸은 `0`으로 저장한다. 키 값은 8~254.
  설치되지 않은 모드의 유효한 키 설정도 보존한다. 첫 파일에는 Keys 섹션이 없다. 예: `[Keys.Taiko]` 아래 `LeftKat=68,70`.

저장([UI-01.33](../Design/Decisions.md#ui-01-화면과-키-설정)):

- 모든 옵션 변경(옵션 서랍, Alt+휠 음량, 창 위치 끌기, 일시정지 값, 에디터 배치)은 `OptionSettings::Save`로 값을 검사하고 메모리에만
  반영한다. 파일은 건드리지 않는다.
- `YOUMUGame::OnClientShuttingDown`이 `SaveOptionsAtExit`(`App/ExitSave`)로 한 번 쓴다. 아직 가져가지 않은 창 끌기 위치를 받고
  `OptionSettings::WriteFile`을 부른다. 엔진은 창 닫기·Alt+F4·메뉴 종료 모두 이 경로를 지난다.
  그 Load 뒤로 바뀐 값이 없으면 쓰지 않는다. 쓰지 못하면 로그(`Option.ini was not saved: …`)에 남긴다(화면이 없음).
- Windows가 세션을 끝내면(종료·다시 시작·로그오프) 엔진이 `YOUMUGame::OnSessionEnding`을 부르고, `SaveAtSessionEnd`가 그 자리에서
  저장한다. 그 뒤에는 `Shutdown` 없이 프로세스가 끝날 수 있다.

  | 순서 | 하는 일 | 한도 |
  | --- | --- | --- |
  | 1 | 옵션을 종료 때와 같이 쓴다(`SaveOptionsAtExit`) | 없음(파일 하나) |
  | 2 | 큐에 남은 기록 저장이 끝나기를 기다린다(`RecordWriter::WaitForQueued`) | 3초(`SessionEndRecordWait`) |

  - 저장만 한다. 화면·오디오·Scene은 건드리지 않고 게임은 계속 돈다. 종료가 취소되면 엔진이 부르지 않는다.
  - 다시 불려도 이미 쓴 것은 다시 쓰지 않는다. 그 뒤에 바꾼 옵션은 다음 호출이나 게임 종료 때 쓴다.
  - 한도를 넘기면 로그에 남기고 돌아온다(남은 저장은 계속된다). 시작과 끝, 쓰지 못한 것은 로그에 바로 내려 쓴다.
  - 창 위치는 끌기가 끝난 순간의 값이다. 끄는 중이거나 최소화된 창의 위치는 쓰지 않는다.
- crash나 강제 종료 때는 그 실행의 변경을 잃는다. crash 처리기는 `Option.ini`를 쓰지 않는다.
- 쓸 때는 임시 파일(`Option.ini.tmp`)로 바꿔 쓴다([ARC-01.11](../Design/Decisions.md#arc-01-구조와-소유권)). 전원이 꺼져도 예전 파일이나
  새 파일 중 하나가 남는다.
- 값 검사에서 거부되면 쓰던 값과 언어를 유지하고 바꾼 오디오 선택의 복구를 시도한다. 복구도 실패하면 그 오류를 함께 보인다.

잘못된 값 처리:

- 잘못된 값(범위 밖, 형식 오류, 미설치 미들웨어, `=` 없는 줄, 8192바이트를 넘는 줄)은 그 키만 기본값으로 읽고 나머지는 그대로 쓴다.
  `[Diagnostics]`도 같다. `[Pause]`와 `[Editor]`는 경고하지 않는다.
- 설치된 모드의 알 수 없는 binding·개수, 키 충돌, 예약 키도 잘못된 값이다.
- 재시작 키와 연주 키의 충돌은 파일을 다 읽은 뒤 본다. 재시작 키를 먼저 기본값으로 돌리고 그래도 겹치면 연주 키를 기본값으로 돌린다.
  그다음 SKIP 키를 보고, 맞지 않으면 SKIP 키만 Space로 돌린다.
- 파일을 열지 못하면 모든 값이 기본값이다. 파일이 없으면 기본값으로 시작하고 종료 때 만든다.
- 어느 경우든 실행을 계속한다. 옵션 패널 안내 칸과 로그(`Option.ini was not read: …`)에 기본값을 쓴 키와 원인을 한 줄씩 보인다.
  읽은 파일은 `Option.ini.bad`로 복사해 둔다(다음 쓰기가 파일을 다시 쓰므로). 이후 값이 반영되면 경고를 지운다.

### Songs 폴더

`App/SongFolders`가 목록과 규칙을 갖는다([FMT-01.26](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본)).

```ini
[Songs]
Folder1=|Songs
Folder2=E:\Songs|Backup
ImportFolder=Songs
Shown=Backup
EditorShown=
```

- 빈 경로는 개발/배포 기본 폴더, 상대 경로는 EXE 폴더 기준이다. 순서는 드롭다운의 순서다.
- 이름은 한 줄 64자까지다. 앞뒤 공백은 뗀다. 이름의 기본값은 경로의 마지막 폴더 이름, 드라이브면 그 이름이다.
- 다른 폴더와 이름이나 자리가 겹치는 줄(대소문자 무시, 안팎으로 겹치는 폴더 포함)은 그 줄만 빼고 경고를 남긴다.
- `ImportFolder`가 없는 이름이면 첫 폴더, `Shown`·`EditorShown`이 없는 이름이면 All이다.
- 고치는 화면은 옵션의 [Songs 폴더 목록](#songs-폴더-목록)이다.
- `[Songs]`가 없는 파일은 `[General] SongsPath`를 첫 폴더로 읽는다. 저장할 때는 새 곡을 넣는 폴더의 경로를 `SongsPath`에도
  쓴다. `[Songs]`를 모르는 빌드가 그 폴더 하나로 돌게 하기 위해서다. 그 빌드가 파일을 저장하면 `[Songs]`는 사라진다.

## 검증

`Tests/Presentation`의 `RunOptionsPanelTests.ps1`(옵션 패널, `OptionSettings`), `RunLanguageFileTests.ps1`(언어 파일 파싱·서식),
`RunGraphicsSwitchesTests.ps1`(`[Diagnostics]` 시험 설정).
