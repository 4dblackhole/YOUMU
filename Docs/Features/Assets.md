# 내장·외부 자산과 배포

`YOUMU.Assets`는 기본 자산(Default Skin, 글꼴)을 한 팩으로 만들어 RCDATA 101로 게임 EXE에 링크한다. 실행 때 팩을 사용자
캐시에 풀어 PNG·소리 로더에 실제 파일 경로를 준다. 내장 글꼴만 EXE의 RCDATA bytes에서 바로 읽는다([내장 글꼴](#내장-글꼴)).
곡·사용자 스킨·언어파일·설정은 EXE 밖 파일이다.

## 포함 범위

- `Assets/Skins/Default Skin` 전체. 그림은 UI-02의 부품이다([스킨 부품](../Design/UI.md#스킨-부품)).
- `Assets/Fonts`의 글꼴과 각각의 OFL 라이선스: Noto Sans KR(가변 굵기), Nunito, Barlow Semi Condensed(Medium·Bold·
  ExtraBold·BoldItalic·ExtraBoldItalic). [Google Fonts](https://github.com/google/fonts/tree/main/ofl)의 파일을 수정 없이 넣었다.
- 곡, 사용자 스킨, 언어파일은 팩에 넣지 않는다. 빌드 스크립트의 명시적인 source group만 들어간다
  (사용자 데이터가 우연히 EXE에 들어가지 않게).

저장소의 Songs 폴더는 `Client/Assets/Songs` 하나다. Git은 폴더만 추적하고 안의 곡은 추적하지 않는다.

- 시험 곡 AngelDream Handshaking(MP3, YMM 1개·YMP/YME 5쌍, 이펙트 테스트 WAV 2개)은 PC에만 있다. 주 체크아웃의
  `Client/Assets/Songs/Takahashi yoko - Angel Dream Handshaking`에 두고, 다른 워크트리에 없으면 테스트가 거기서 복사한다
  (`Scripts/Verify/EnsureTestSong.ps1`).
- 판정 회귀가 이 채보의 결과 hash를 확인하므로 채보를 고치면 기준도 함께 고친다.

## 외부 자산 루트

`BuiltInAssets::UserAssetRoot`: EXE 위치 기준 `../../../Client/Assets`가 디렉터리로 있으면 그 경로, 없으면 EXE 옆 `Asset`.
`BuiltInAssets::Install`이 한 번 정해 실행 내내 갖는다(같은 규칙의 자유 함수 `FindUserAssetRoot`).
개발용 폴더의 존재로 구분하므로 배포 폴더는 저장소의 빌드 위치와 분리한다.

| 무엇 | 위치 |
| --- | --- |
| 저장소의 `bin/x64/<구성>`에서 실행 | 자산 루트 = `Client/Assets` |
| EXE를 다른 폴더로 복사해 실행 | 자산 루트 = `<EXE 폴더>/Asset` |
| 곡 | `<자산 루트>/Songs`. 옵션의 [Songs 폴더 목록](TextManagement.md#songs-폴더-목록)(`Option.ini`의 [`Songs`](TextManagement.md#songs-폴더))으로 바꾸거나 여러 폴더를 쓴다(빈 경로는 기본 경로, 상대경로는 EXE 폴더 기준) |
| 사용자 스킨 | `<자산 루트>/Skins/<스킨 이름>` |
| 고른 스킨 | `<자산 루트>/Skins/skin.ini`([스킨 조합](#스킨-조합)) |
| UI 문구(UTF-8, 편집 가능) | `<자산 루트>/Languages/{ko,en,ja}.ini` |
| 컬렉션 | `<자산 루트>/Collections/<이름>.json`([곡 선택](SongSelect.md#저장과-공유)) |
| 변환기 | `<자산 루트>/Submodules/`의 `OsuTaikoConverter.exe`, `OsuPackNames.exe`, `YmpToOsuConverter.exe`(저장소에서는 git 무시, 빌드가 마지막으로 빌드한 구성의 것을 복사) |
| `Option.ini` | 자산 루트와 무관하게 항상 EXE 옆 |
| 사용자 데이터 | EXE 옆 `Data/`: 기록 DB `Data/Result/plays.sqlite3`([PlayOptions](Gameplay/PlayOptions.md#로컬-기록)), 개별 오프셋 `Data/LocalOffsets.txt`([Audio](Gameplay/Audio.md#개별-오프셋)). 실행 중 만들어진다 |

- 언어파일이 없어도 내장 영어 문구로 실행된다. 영어 기본본은 Client 빌드의 생성 헤더이고 자산 팩에는 없다
  ([언어파일 교체](TextManagement.md#언어파일-교체)).
- `Client/Assets/Unused`의 예제 PNG는 복사하지도 로드하지도 않는다.

## Release 배포 절차

Visual Studio x64 개발자 PowerShell에서 빌드한다. 필요한 것은 [빌드와 검증](../Contributing/Verification.md#환경과-필수-검사)에 있다.
데모가 아닌 실제 배포 빌드는 두 줄에 `/p:YoumuGraphicsSwitches=false`를 더한다([빌드에서 끄기](CrashDiagnostics.md#빌드에서-끄기)).

```powershell
msbuild YOUMU.sln /m /p:Configuration=Release /p:Platform=x64
msbuild YOUMU.sln /m /p:Configuration=QA /p:Platform=x64
```

배포본의 배치(곡 없는 기본본). 사용자 파일 폴더는 비워 둬도 된다.

```text
demo/
  Y's Orchestral Unison - Melodic Ultimatum.exe
  Y's Orchestral Unison - Melodic Ultimatum QA.exe   언제나 감시 모드(빌림 검사)
  Option.ini                 없으면 처음 실행 때 기본값으로 생성
  README.txt
  Asset/                     Assets가 아닌 단수 Asset
    Languages/en.ini, ko.ini, ja.ini
    Submodules/OsuTaikoConverter.exe   .osu 가져오기에 필요
    Submodules/OsuPackNames.exe        .osu 가져오기에 필요(팩의 곡 이름)
    Submodules/YmpToOsuConverter.exe   사용자가 직접 실행(YMP → .osu)
    Songs/<곡 폴더>/          Music, Chart, BG (아래 "곡 폴더 배치")
    Skins/                   사용자 스킨셋
    Collections/             컬렉션 파일. 게임이 만들며 유저끼리 주고받을 수 있음
  Licenses/                  글꼴 셋의 OFL, stb-vorbis.txt
  ThirdPartyNotices/         SignalsmithStretch, SignalsmithLinear의 LICENSE.txt
```

- 넣는 것: `bin/x64/Release`의 게임 EXE, `bin/x64/QA`의 QA EXE.
  QA EXE는 인자 없이 [감시 모드](CrashDiagnostics.md#일반-실행과-감시-모드)로 돈다. 감시 모드 launcher(bat)는 두지 않는다.
- 고지: `Licenses`는 `YOUMU.Assets/Assets/Fonts/*-OFL.txt`와 `YOUMU.Assets/Assets/Licenses/stb-vorbis.txt`를 복사한다.
  `ThirdPartyNotices`는 빌드가 `bin/x64/<구성>/`에 만든 폴더를 그대로 복사한다. 두 폴더는 빼지 않는다.
- 빼는 것: `.lib`, `.pdb`, 테스트 EXE, 기본 스킨·글꼴의 외부 복사본.
- 두 EXE와 각각의 `.pdb`는 배포본과 짝지어 따로 보관한다(사용자가 보낸 덤프를 읽는 데 필요,
  [크래시 진단](CrashDiagnostics.md#덤프-읽기와-pdb-보관)).
- 변환기는 게임 EXE 옆이 아니라 `Asset/Submodules/`에 둔다(빌드가 `bin/x64/<구성>/Asset/Submodules/`에 복사).
  게임은 `.osu` 가져오기에서 `OsuPackNames.exe`와 `OsuTaikoConverter.exe`를 쓴다.
- 언어파일은 `Client/Texts/Languages`의 원본을 복사한다.
- `Option.ini`는 개발 PC의 것(장치명·키 등 개인 설정)을 배포하지 않고 새 기본 설정을 쓴다.
- 곡은 제공할 것만 [곡 폴더](#곡-폴더-배치)째 `Asset/Songs`에 넣는다. Songs 없이도 시작하지만 곡 목록은 빈다.
  음악·이미지의 배포 권한은 해당 계약으로 확인한다.
- 배포 파일은 깨끗한 폴더에 필요한 파일만 복사해 만든다.
- 기존 배포본 갱신: 게임 EXE와 QA EXE는 같은 커밋의 것으로 함께 교체한다. 변환기가 바뀌었으면 변환기 EXE도 교체한다.
  `Option.ini`, 사용자 Songs/Skins/Collections, 편집한 언어파일은 보존하고, 새 번역은 원본의 추가 키를 사용자 수정본에 병합한다.
- Release·QA는 C/C++ 런타임을 정적 링크(`/MT`, `Directory.Build.props`)하므로 Visual C++ 재배포 패키지가 필요 없다.
  `cl`을 직접 부르는 `Tests/Presentation/Run*.ps1`도 Release에서 `/MT`를 쓴다. 확인: `dumpbin /dependents`에 Windows 시스템 DLL만
  남아야 한다.
- 배포 위치에서 `--smoke-test`와 `--smoke-lobby`로 기본 시작과 빈 목록을 확인한다. `--smoke-editor`는 실제 채보가 필요해
  곡 없는 기본본에서는 쓰지 않는다.

## 빌드와 실행 흐름

1. 빌드: `YOUMU.Assets/Scripts/GenerateAssetPack.ps1`이 팩(`BuiltInAssets.fdpak`)과 그 hash(RCDATA 102)를 만들고
   `YOUMU.Client`가 링크한다. 실행 때 팩 전체를 hash하지 않는다.
2. 실행: `wWinMain`이 엔진 초기화 전에 `BuiltInAssets::Install`을 부른다. 팩을
   `%LOCALAPPDATA%/YOUMU/BuiltInAssets/<pack hash>`에 원자적으로 설치하고, 같은 hash의 완전한 설치가 있으면 다시 쓴다.
   이전 hash의 디렉터리는 자동으로 지우지 않는다.
3. 설치 실패나 리소스 누락은 시작 오류다. 불완전한 기본 자산으로 계속 실행하지 않는다.

`BuiltInAssets::Install`은 `noexcept`다. 실패하면 빈 `std::optional`과 오류 문구를 준다(검증: `RunFailureBoundaryTests`).
설치 단계(리소스 읽기, 팩 해석, 캐시 쓰기)는 예외 대신 `AssetResult<T>`(값 또는 실패 이유)로 실패를 알리고, 깨진 팩의 해석
(`ParseAssetPack`, 필드마다 오류 문구)은 `RunFailureBoundaryTests`가 확인한다. 메모리 부족은 `Install`이 받아 빈 값으로 돌려준다.
`Resolve`·`Embedded`·`ResolveSkin`의 호출부 실수(상대 경로가 아님, `Embedded`에 팩에 없는 이름)는 `FailContract`로 끝난다
([ERR-01.1](../Design/Decisions.md#err-01-계약-위반)). 던지는 것은 실행 중 망가진 캐시(`Resolve`가 파일을 못 찾음)뿐이다.

### 소유권

`BuiltInAssets`는 팩 루트(`Root`), EXE 폴더(`ExecutableDirectory`), 외부 자산 루트(`UserAssetRoot`)를 가지며 `Install` 뒤로
바뀌지 않는다. 전역 상태나 싱글턴이 아니다.

- `wWinMain`이 지역 값으로 소유한다. 게임 클라이언트보다 먼저 선언해 모든 Scene보다 오래 산다. `YOUMUGame`과 Scene은
  const 참조로 빌린다.
- 경로 해석: `Resolve`(팩 파일), `ResolveSkin`(사용자 스킨 우선, 파일마다 Default Skin으로 대체), `ResolveDefaultSkin`
  (외부 `Skins/Default Skin` 우선). 팩 파일이 실행 중 캐시에서 사라진 경우만 예외를 던진다.
- `Embedded`: 팩 파일의 bytes를 EXE 이미지의 RCDATA에서 빌려 준다. EXE 이미지가 소유해 프로세스 끝까지 산다.
- 로그 폴더는 `BuiltInAssets` 없이 자유 함수 `FindExecutableDirectory`로 정한다(로그가 내장 자산보다 먼저 열림).
- 테스트는 `Tests/Presentation/TestAssets.h`의 `InstallTestAssets()`로 각자 객체를 만든다.

### 내장 글꼴

- `UiFonts`는 내장 글꼴 7개(Nunito, Noto Sans KR, Barlow Semi Condensed 다섯 face)를 `BuiltInAssets::Embedded`의 bytes로 만든
  엔진 메모리 글꼴(`TextFontSource::Memory`)로 갖는다. 실행 중 캐시의 글꼴 파일이 지워져도 글자가 그려진다.
- 스킨 이미지는 캐시 파일을 읽는다.

## skin.ini와 씬별 이미지

스킨 루트에 UTF-8 `skin.ini`를 두고 씬별 폴더를 같은 레벨에 둔다. [히트사운드](#히트사운드)도 같은 파일에 적는다. 전체 키와 기본 경로의 원본은
[`Default Skin/skin.ini`](../../YOUMU.Assets/Assets/Skins/Default%20Skin/skin.ini)다.
사용자 스킨은 `<자산 루트>/Skins/<스킨 이름>`에 INI를 복사하고 바꿀 PNG와 소리만 넣는다.

```ini
[Folders]
Logo=Logo
InGame=InGame
Taiko=InGame
MusicSelect=MusicSelect
Result=Result
Common=Common
Loading=Loading
Options=Options
Editor=Editor

[Logo]
Background=sky.png
Menu.Button=Menu/bar.png
Menu.Button.Hovered=Menu/bar-hover.png
```

문법:

- `Folders.Logo`는 skin.ini 폴더 기준, `Logo.Background`는 지정된 Logo 폴더 기준이다. 씬 폴더는 `Images/Title`처럼 바꿀 수 있다.
- 절대·드라이브 경로와 `..`는 안 된다. `/`와 `\` 모두 구분자다(역슬래시는 이스케이프가 아님).
- 섹션·키는 대소문자를 구분한다. 경로는 한글·공백을 지원하고 따옴표로 감쌀 수 있다.
- UTF-8 BOM, CRLF/LF 허용. `;`/`#`로 시작하는 전체 줄만 주석이다. 중복 키는 첫 항목을 쓴다.
- 잘못된 경로·항목은 진단 뒤 그 요소의 기본본을 쓴다. 잘못된 UTF-8은 파일 전체를 무시한다.
- `키.Hovered`, `키.Pressed`, `키.Disabled`로 상태별 그림을 줄 수 있다. 생략한 상태는 기본 그림을 쓴다.
  기본 그림이 없는 키는 상태 그림만으로 켜지지 않는다.

섹션 `InGame`은 모든 모드가 함께 쓰는 플레이 화면이고 `Taiko`는 태고의 것이다. 태고의 키를 `[InGame]`에 적은 스킨도 같은
요소로 읽는다. `Folders.Taiko`가 없는 스킨은 `Folders.InGame`의 폴더를 쓴다.

스킨 하나에서 파일 찾는 순서(어느 스킨에서 찾는지는 [스킨 조합](#스킨-조합)):

1. 그 스킨의 씬 폴더·파일 설정. 빠진 설정은 내장 INI에서 가져온다.
2. 그 조합의 외부 파일이 있으면 쓴다.
3. 없으면 같은 요소의 내장 INI 경로와 PNG로 대체한다(사용자 파일명을 내장 경로에 붙이지 않음).

기본 스킨에는 모든 키의 파일이 있다(SkinTests가 확인). 아무것도 보이지 않는 요소도 투명한 PNG다(`MusicSelect`의 `PlayOptions`).
그림이 없을 때의 색은 기본 스킨의 파일도 읽지 못했을 때만 쓴다.

| 섹션 | 이미지 항목 |
| --- | --- |
| `Logo` | `Background`, `Sky.Feather`, `Menu.Button`, `Menu.ButtonSelected`, `SelectionCursor`, `Player.ArtFrame`·`PlayButton`·`SeekTrack`·`SeekFill`·`SeekKnob` |
| `Taiko` | 노트·롱노트·틱·특수 노트, 마디선 `MeasureLine`, 레인·판정원·키/불빛(주 키의 `KeyPressFlash`, 보조 키의 `KeySubPressFlash`), `Gear.Band`, `Judgements.*`, `Judgements.Recovery.*`, `Highlight.Glow/Ring` |
| `InGame` | `Progress.*`, `Hud.HpGauge.Frame/FillLow/FillClear/Fill/ClearMarker/Lock`, `Fail.Slash/Line/WordUpper/WordLower/Sound`([실패 연출](Gameplay/Presentation.md#실패-연출)), `Hud.ScorePanel/JudgeCountsPanel/TimingPanel/HitCountBadge`, `PauseBackdrop`, `Pause.*`, `Skip`, `Skip.Hovered` |
| `MusicSelect` | `Background`, `Panels.*`, `Detail.*`, `Records.*`, 탭·검색·정렬·곡 카드·난이도 행, 하단 띠(`Back`, `ModeSelector`, `PlayOptions`, `OptionSelect`, `Go`, `GoError`) |
| `Result` | `Background.Sky`, `Panels.*`, `Banner`, `BottomBar`, `ModeBadge`, `Mode.Taiko`, `Rank.*`, `Options.*`, 버튼 셋 |
| `Loading` | `Card`, `BarTrack`, `BarFill` |
| `Options` | `Drawer`, `Rail`, `RailButton`·`RailButton.On`, `KeyCard`, `Keys.Slot.Main/Sub/Empty/Waiting`, `Slider.Track`·`Slider.Fill`·`Slider.Thumb`(% 막대) |
| `Common` | `Icons.<이름>` 44개(흰색 36px 선 아이콘, 게임이 글자색을 곱함), `Buttons.Slant`·`Buttons.SlantRight`·`Buttons.SlantLeft`(흰색 버튼 모양, 게임이 버튼 색을 곱함) |
| `Editor` | `Timeline.Track/Fill/Thumb`, `Division.Track/Fill/Thumb`(에디터 슬라이더), `Tool.Marquee/Draw/Cursor/Balloon/DengDeng`([도구 아이콘](#에디터-메트로놈)), `Metronome.Beat/Accent`(소리) |

표의 `/`와 `*`는 여러 키를 줄여 쓴 것이다. 정확한 키는 내장 INI를 본다.

그리기 규칙:

- PNG는 기존 영역에 맞춰 그린다. 배치·입력 영역·런타임 글자는 바뀌지 않는다. 문구를 PNG에 굽지 않는다.
- 곡 선택·옵션 서랍의 부품과 타이틀 메뉴 막대(`BindSkinPart`)는 그림의 불투명도를 그대로 쓴다. 꺼진 상태 그림이 없는 부품만
  꺼졌을 때 0.45로 흐리게 그린다. 나머지 그림(`BindSkinImage`)은 대체 색의 알파를 그림에 곱한다.
- 부모 패널에 그림을 주면 내부 단색 채움만 숨긴다.
- 버튼 모양 그림과 슬라이더 막대는 양 끝을 높이에 맞춰 그대로 두고 가운데만 가로로 늘린다. 끝 폭은 `Buttons.*`가 높이의
  3/8(기울기 0.375), 막대가 높이의 절반이다. 가운데는 세로로 같은 줄이 이어지게 그린다.
- 그림 높이는 가장 흔히 그려지는 높이의 2배로 그린다(버튼 40 → 80, 막대는 레일 높이의 2배). 그보다 크게 줄여 그리면
  밉맵이 가장자리를 고르게 그리지만 더 흐려진다.
- 그림 폭은 두 끝의 합보다 1픽셀 이상 넓게 그린다(`Buttons.Slant` 높이 80이면 61 이상, 막대 높이 12면 13 이상). 더 좁으면
  엔진이 두 끝을 같은 비율로 줄여 가운데 1픽셀을 남기므로 끝 모양이 조금 좁아진다.
- 슬라이더 손잡이는 그림 크기의 절반 크기로 그린다. 슬라이더 부품은 그림의 색을 그대로 쓴다(꺼짐 그림이 있으면 그것을 그대로,
  없으면 0.45로 흐림).
- 스킨 그림 파일을 읽을 수 없으면(사용자 스킨의 깨진 파일) 기본 스킨의 같은 이름 그림을 쓴다
  (`Presentation/SkinVisualComponent.h`의 `LeaseSkinImage`: Client의 스킨 그림은 모두 이것으로 받는다).
  `LeaseSkinImage`는 기본 스킨의 경로를 요청과 함께 엔진에 넘긴다. 그래서 파일이 열리지 않을 때와 열린 뒤 worker의 읽기에서
  실패할 때 모두 같은 `ImageLease`가 기본 스킨 그림을 보인다. 기본 스킨 그림도 열리지 않으면 빈 `ImageLease`를 받아 아무것도
  그리지 않고 게임 로그에 한 줄 남긴다. 둘 다 열린 뒤 읽기에서 실패하면 그 자리는 비고 엔진 기록 한 줄이 로그에 남는다.
  플레이 화면은 로딩 단계에서 같은 규칙을 따로 적용해 오류 줄에 알린다([Presentation](Gameplay/Presentation.md)).
- 버튼 모양·슬라이더 그림이 디코딩되지 않으면 다른 스킨 그림처럼 기본 스킨의 같은 이름 그림을 쓰고, 그것도 안 되면 색으로 그린다.
- 누름 영역은 그림과 무관하게 컨트롤의 사각형이다.
- 판정 글자·진행바의 표시 계약은 [Presentation](Gameplay/Presentation.md)이다.

### 히트사운드

모드의 기본 히트사운드는 `[HitSounds]`의 `<모드 ID>.<이름>` 키로 정한다. 폴더는 `[Folders] HitSounds`다.

| 키 | 기본 파일(`HitSounds/` 아래) | 소리 |
| --- | --- | --- |
| `Taiko.Don` | `TaikoMode/don.wav` | 동 |
| `Taiko.Kat` | `TaikoMode/kat.wav` | 캇 |
| `Taiko.BigDon` | `TaikoMode/bigdon.wav` | 큰 동 |
| `Taiko.BigKat` | `TaikoMode/bigkat.wav` | 큰 캇 |
| `Taiko.BalloonPop` | `TaikoMode/pop.wav` | 풍선 터지는 소리 |

```ini
[Folders]
HitSounds=Sounds

[HitSounds]
Taiko.BalloonPop=burst.ogg
```

- 문법, 찾는 순서, 잘못된 항목과 없는 파일의 대체는 위 그림과 같다. 그래서 `[HitSounds]`가 없는 스킨도 기본 자리
  (`HitSounds/TaikoMode/pop.wav` 등)에 넣은 파일을 쓴다.
- 파일 형식은 `wav`, `mp3`, `ogg`(Vorbis)다.
- 디코딩되지 않는 스킨 파일은 기본 스킨의 같은 소리를 쓰고 게임 로그에 한 줄 남긴다.
- 플레이, 에디터 미리듣기·분석, MP4가 같은 파일을 쓴다(`SkinSetSelection::Sound`).
- 실패 소리(`[InGame] Fail.Sound`, 기본 `Sounds/Fail.wav`)와 메트로놈(`[Editor] Metronome.Beat`·`Metronome.Accent`)도 같은
  규칙이다.

선택과 갱신:

- `SkinSetSelection`(`YOUMUGame`의 값 멤버)이 INI와 파일 경로를 선택당 한 번 캐시한다(지연 캐시). 시작할 때·고른 것이
  바뀔 때는 캐시를 비우기만 하고, 그 뒤 처음 그림을 물을 때 그 자리의 스킨만 한 번 읽는다. Default Skin의 표는 처음 쓸 때
  한 번 읽고 둔다. 옵션 창의 스킨 변경만 그것을 바꾼다.
- 소리(`Sound`)는 처음 물을 때 디코딩까지 한 번 확인하고 결과를 둔다. 고른 뒤 스킨 폴더에 넣은 파일은 스킨을 다시 고르면
  쓴다.
- 살아 있는 타이틀·곡 선택은 스킨 변경 때 그림을 갱신한다(`SkinVisualComponent`). 플레이·에디터·리절트는 화면 진입 때 읽는다.
  스킨 부품은 보인 키의 그림을 지금 스킨 동안 `ImageLease`로 갖고, 스킨이 바뀌면 새 그림을 받은 뒤 앞 스킨의 `ImageLease`를 끝낸다.
  숨은 노드는 Update를 건너뛰므로 다시 보일 때 바뀐다(그때까지 앞 스킨 그림 하나의 `ImageLease`를 갖는다).
- 컨트롤 모양(`UiTheme`: 주 버튼, % 막대)도 스킨 변경 때 다시 채운다(`UiTheme::Refresh`, `Revision`). 옵션 서랍의 막대는 바로,
  대화상자의 주 버튼은 다음에 배치될 때, 나머지는 화면에 들어올 때 반영한다.
  에디터 노트도 `InGame` 키를 쓴다.
- INI를 고쳤으면 재실행하거나 다른 스킨을 골랐다 돌아와야 다시 읽는다.
- `Default Skin`은 외부 폴더가 없어도 목록에 있다.

### 스킨 조합

자리마다 다른 스킨을 쓸 수 있다([SKIN-01](../Design/Decisions.md#skin-01-스킨-조합)). 고른 것은 `Skins/skin.ini`에 있다.

```ini
[Skin]
All=White
MusicSelect=Arcade
Taiko=Default Skin
Taiko.Circle=Neon
Taiko.Circle.Highlight.Glow=Default Skin
```

- 줄은 `<자리>=<스킨 폴더 이름>`이다. 적지 않은 자리는 위의 자리를 따른다. `All`이 없으면 `Default Skin`이다.
- 자리는 점으로 이은 이름이고, 마지막 부분을 뗀 이름이 위의 자리다. 맨 앞 이름의 위는 아래 표다. 요소가 어느 자리에 속하는지와
  창에 보이는 묶음은 `Client/App/SkinTree.cpp`의 표가 정한다. 새 모드는 이 표에 자기 가지를 더한다.
- 창에 보이는 이름은 묶음도 요소도 언어 파일 `en.ini`의 `[SkinPlaces]`에 `<자리>="<이름>"`으로 적는다. 자리 이름(`skin.ini`의
  키)은 화면에 나오지 않는다. **기본 스킨에 요소를 더하면 그 자리의 이름도 적는다.** 이름은 한두 단어이고 같은 묶음 안에서 겹치지
  않는다. 빠지면 SkinTests가 실패한다.

| 위의 자리 | 자리 | 안의 자리 |
| --- | --- | --- |
| `All` | `Menus` | `Title`, `MusicSelect`, `Loading`, `Result`, `Options`, `Editor`, `Common`(아이콘과 버튼) |
| `All` | `Play` | `Play.Hud`, `Play.HpGauge`, `Play.Progress`, `Play.Pause`(SKIP 포함), `Play.Fail` |
| `All` | `Taiko` | `Taiko.Notes`, `Taiko.Gear`(레인과 기어), `Taiko.Circle`, `Taiko.Keys`, `Taiko.Judgements`, `Taiko.HitSounds` |

- `Menus` 안의 자리와 `Play`에서 나머지 이름은 그 스킨 `skin.ini`의 키 이름이다(예: `[MusicSelect] Detail.Jacket` →
  `MusicSelect.Detail.Jacket`, `[InGame] Pause.Row` → `Play.Pause.Row`).
- 찾는 순서: 그 자리에서 고른 스킨 → 위의 자리에서 고른 스킨 → … → `All`의 스킨 → 내장 `Default Skin`. 어느 자리에서
  `Default Skin`을 고르면 거기서 끝난다.
- 함께 만든 그림은 한 자리다. 그중 하나라도 가진 첫 스킨에서 함께 가져오고, 그 스킨에 없는 조각은 `Default Skin`의 것이다.

| 한 자리인 그림 | 자리 |
| --- | --- |
| 그림과 `.Hovered`·`.Pressed`·`.Disabled`·`.Selected` | 그 그림의 자리 |
| `Menu.Button`, `Menu.ButtonSelected` | `Title.Menu.Button` |
| `Detail.Jacket`, `Detail.JacketEmpty` | `MusicSelect.Detail.Jacket` |
| `SongCard`, `SongCardFocused` | `MusicSelect.SongCard` |
| `Difficulty`, `DifficultySelected` | `MusicSelect.Difficulty` |
| `RailButton`, `RailButton.On` | `Options.RailButton` |
| `Keys.Slot.Main`, `Sub`, `Empty`, `Waiting` | `Options.Keys.Slot` |
| `Hud.HpGauge.Fill`, `FillLow`, `FillClear` | `Play.HpGauge.Fill` |
| `Fail.WordUpper`, `Fail.WordLower` | `Play.Fail.Word` |
| `note`, `noteoverlay` | `Taiko.Notes.Note` |
| `bignote`, `bigcircleoverlay` | `Taiko.Notes.BigNote` |
| `LNBody`, `LNTail`과 각 `Overlay` | `Taiko.Notes.LongNote` |
| `BigLNBody`, `BigLNTail`과 각 `Overlay` | `Taiko.Notes.BigLongNote` |
| `Balloon`, `BalloonProcessing` | `Taiko.Notes.Balloon` |
| `DengDeng`, `DengDengProcessing` | `Taiko.Notes.DengDeng` |
| `Judgements.<판정>`, `Judgements.Recovery.<판정>` | `Taiko.Judgements.<판정>` |

`Skins/skin.ini`의 읽기와 쓰기(`Client/App/SkinChoiceFile`):

- 게임을 시작할 때 읽는다. 게임에서 고르면 바로 쓴다. 쓸 때 파일을 다시 읽어 바뀐 자리의 줄만 고친다. 주석, 모르는 줄,
  다른 섹션, 줄바꿈 방식은 그대로 둔다.
- UTF-8(BOM 허용), `;`/`#`로 시작하는 전체 줄이 주석이다. 자리 이름은 대소문자를 구분한다. 같은 자리가 두 번이면 쓸 수 있는
  첫 줄을 쓴다.
- 읽을 수 없거나 UTF-8이 아닌 파일은 쓰지 않는다. 이때 옵션에서 스킨을 바꾸면 저장 오류를 보이고 바꾸지 않는다.
- 없는 스킨 폴더를 적은 줄은 쓰지 않고(위의 자리를 따름) 파일에는 남긴다. 없는 폴더, 없는 자리 이름, 폴더 이름이 아닌 값은
  게임 로그에 적는다.
- 전체 스킨을 `Option.ini`의 `General/SkinSet`에 적어 둔 파일이면, `All`이 없을 때 그 이름을 `All`로 옮기고 옮긴 뒤에만
  `Option.ini`에서 뺀다. 옮기지 못하면 `SkinSet`의 스킨을 쓰고 그 줄을 남긴다.

고르는 창(옵션 Display의 `Mix skins`, `OptionsPanel/Submodules/SkinMixDialog`):

- 왼쪽은 자리의 트리와 자리마다 쓰는 스킨이다. 따로 고른 자리는 점과 진한 이름, 위를 따르는 자리는 흐린 이름이다. 묶음의 요소
  하나하나는 접혀 있고 화살표로 편다.
- 오른쪽 위는 고른 자리의 후보다: `Same as <위의 자리>`(`All`에는 없음), 기본 스킨, `Skins`의 모든 스킨. 오른쪽 아래는 바로
  아래 자리마다의 목록이다. 넘치면 스크롤한다.
- 고르면 바로 쓰고 저장한다. `Reset`은 고른 자리와 그 아래를 위를 따르게 되돌린다. `All`의 스킨은 되돌리지 않는다.
- 저장하지 못하면 창 아래에 이유를 보이고 바꾸지 않는다.

| 코드 | 소유하는 것 |
| --- | --- |
| `SkinMixDialog` | 창, 입력, 다른 자리로 옮기기, 고른 것의 저장 |
| `SkinMixModel` | 보고 있는 자리, 고를 수 있는 스킨, 자리의 이름. 노드가 없다 |
| `SkinMixTree` | 왼쪽: 트리의 줄과 접은 상태 |
| `SkinMixChoices` | 오른쪽: 후보와 아래 자리의 줄, 미리 보기의 시각과 소리 |
| `SkinMixSample` | 줄 하나의 미리 보기: 그림 칸이나 재생 버튼 |

- 자리에 적용되는 스킨은 `SkinSetSelection::InUseFor`, 그 자리에서 직접 고른 스킨은 `ChosenFor`만 답한다. 창은 규칙을 갖지 않는다.

미리 보기(`SkinPreviewCell`):

| 항목 | 규칙 |
| --- | --- |
| 칸 | 16:9. 그림은 비율을 지켜 칸 안에 전체가 보이게 맞춘다 |
| 보이는 것 | 그 자리와 그 아래의 그림을 하나씩 2초마다. 0.3초 동안 겹쳐 바뀐다 |
| 순서 | 모든 칸이 같은 시각에 같은 차례다. 후보들은 같은 요소를 보인다 |
| 후보의 그림 | 그 자리에 그 스킨을 고른 것처럼 찾는다. 그 아래에 따로 고른 자리는 섞지 않는다 |
| 소리 | 순회에서 뺀다. 소리만 있는 자리는 그림 대신 재생 버튼이고, 그 자리의 소리를 0.4초 간격으로 차례로 낸다(효과음 음량) |
| 읽기 | 보이는 줄만, 렌더러의 작업 스레드에서. 칸마다 보이는 것과 다음 것 두 장까지 갖는다. 다음 그림이 늦으면 보이던 것을 둔다 |
| 읽지 못한 그림 | 게임처럼 기본 스킨의 같은 그림 |

- 줄은 보이는 만큼만 만들어 다시 쓴다(`Presentation/RowPool`). 스킨의 파일 표는 프레임마다 한 칸씩 찾는다. 창을 닫으면 그림을
  모두 놓는다.

### 그림을 읽는 크기

- 밉맵과 크기 단계는 엔진 규칙이다([밉맵](../../Dependencies/PhantomCore/Docs/Visual2DPerformanceAndOwnership.md#텍스처와-descriptor),
  [필요 크기로 읽기](../../Dependencies/PhantomCore/Docs/Visual2DRendererLifecycle.md#이미지-캐시)).
- 채보 BG는 그려질 화면 픽셀만큼 요청한다(`Presentation/BackgroundLayout.h`의 `ImageFitFor`: 논리 크기 × 화면 배율).

| 곳 | 읽는 크기 |
| --- | --- |
| 곡 선택 전체 배경과 재킷 | 창의 픽셀. 재킷은 같은 그림을 밉맵으로 줄여 그린다 |
| 타이틀 앨범 아트 | 160×160 상자 × 화면 배율 |
| 에디터 Metadata BG 미리보기 | 그릴 상자 × 화면 배율 |
| 스킨을 고르는 창의 미리 보기 | 칸 × 창과 화면의 배율 |
| 에디터 Preview의 BG | Preview 그림의 화면 픽셀(`PlayBackground`) |
| 로딩·플레이 BG | 곡 선택과 같은 창의 픽셀. 곡 선택의 handle을 같이 쓴다([로딩 배경](Gameplay/Presentation.md#로딩-화면)) |
| 결과 BG | 원본 |

- 창이 커져 더 큰 단계가 필요할 때만 다시 읽는다. 작아지면 가진 그림을 그대로 쓴다.
- 스킨 그림은 원본 크기로 읽는다.
- 어느 화면도 갖지 않게 된 파일 그림은 엔진이 256장·192 MB까지 보관한다(`YOUMUGame`의 `KeptImages`,
  [엔진 이미지 캐시](../../Dependencies/PhantomCore/Docs/Visual2DRendererLifecycle.md#이미지-캐시)). 화면에 다시 들어갈 때 읽지 않는다.
  파일을 고치거나 바꾸면 다음에 받을 때 새로 읽는다. 다른 스킨의 그림은 오래된 순서로 밀려난다.

## Scene별 PNG

내장 원본은 `YOUMU.Assets/Assets/Skins/Default Skin` 아래 씬별 폴더(실제 폴더 = VS 필터)다. 부품은 UI 시안에서 1080p 기준
(논리 × 1.5)으로 뽑은 PNG다. 글자·실제 값·그래프·아이콘 색은 런타임 요소다.

| 경로 | PNG 크기 | 용도 |
| --- | --- | --- |
| `MusicSelect/Panels/Sheet.png` | 1377×1080 | 곡 정보·곡 목록 아래의 면(16:9 화면의 오른쪽 끝까지) |
| `MusicSelect/Panels/SheetEdge.png` | 54×1080 | 면 가장자리의 그림자 띠 |
| `MusicSelect/Records/Row.png`, `Band.png` | 504×78 | 기록 줄 판, 같은 크기의 흰 그림에 판 오른쪽 끝을 따르는 폭 9의 띠(게임이 상태 색으로 칠함) |
| `MusicSelect/Records/Selector.png` | 372×48 | 기록 선택 상자(정렬 선택 상자와 같은 모양, 불투명 바탕) |
| `MusicSelect/Detail/Jacket.png`, `JacketEmpty.png` | 309×309 | 재킷 틀(구멍이 뚫린 틀, 구멍 없는 빈 틀): 왼쪽 위의 한 변 196 정사각(안쪽에 폭 3의 흰 테두리)과 그 오른쪽·아래의 폭 10 그림자 |
| `MusicSelect/Detail/` | | 난이도 블록·값 배지 |
| `Options/Drawer.png`, `Rail.png` | 648×1080, 96×1080 | 서랍 바탕, 분류 막대(펼치면 가로로 늘림) |
| `Options/RailButton[.Hovered/.On].png` | 276×90 | 분류 버튼(펼친 폭 기준) |
| `Options/KeyCard[.Hovered].png` | 480×96 | Input 카드 |
| `Options/Keys/Slot.{Main,Sub,Empty,Waiting}.png`, `Slot.Sub.Hovered.png` | | 키 설정 칸 |
| `Common/Buttons/Slant.png` | 90×80 | 주 버튼 모양(양 끝 30이 기욺, 기울기 0.375, 흰색+알파) |
| `Common/Buttons/SlantRight.png`, `SlantLeft.png` | 각 60×80 | 한쪽 끝만 기운 모양(에디터 Back·Save) |
| `Editor/Timeline/Thumb.png` | 16×52 | 에디터 타임라인 손잡이(흰 테 안 노란 막대, 화면 8×26) |
| `InGame/Pause/Backdrop.png` | 1920×1080 | 일시정지 덮개(남색 58%, 화면 전체로 늘림) |
| `InGame/Pause/` 행·값 선택기·준비 중 띠 | 459×78, 204×54, 406×9 | 일시정지 메뉴 |
| `InGame/Pause/{Resume,Rewind,Retry,Retire}[.Selected].png` | 높이 45, 폭 136~169 | 행 이름과 아이콘(남색, Retire 빨강, `.Selected`는 흰색). 크기 그대로 그림 |
| `InGame/Skip[.Hovered].png` | 302×81 | [SKIP](Gameplay/Presentation.md#skip) 버튼(모양은 [UI](../Design/UI.md)). 크기·알파 그대로 그림 |
| `Result/Background/Sky.png` | 1920×1080 | 곡 BG가 없을 때의 하늘 |
| `Result/Panels/{Left,Right}.png` | 690×1080, 768×1080 | 양옆 열 뒤 흰 막 |
| `Result/Banner.png`, `Result/BottomBar.png` | 1920×108, 1920×96 | 위 머리 띠와 아래 띠(가로로 늘림) |
| `Result/ModeBadge.png`, `Result/Mode/Taiko.png` | 139×45, 48×48 | 모드 배지 바탕과 흰색 드럼 아이콘 |
| `Result/{BackButton,ExportButton,ReplayButton,RetryButton}[.Hovered/.Pressed].png` | 203×96, 245×96, 188×96, 360×126 | Back, Export MP4, Replay, Retry |
| `Result/Rank/Ring.png` | 516×516 | 랭크 원 틀 |
| `Result/Rank/{Y,X,SS,S,AA,A,B,C,D,E,F}.png` | 각 708×354 | 랭크 글자(투명 배경, 원본 비율 유지) |
| `Result/Options/Tile.png` | 69×75 | 모드·옵션 타일(흰 판, 게임이 칠함) |
| `Result/Options/{Accelerate,Mirror,Random,JudgeLevel,ScrollSpeed,IgnoreScrollEffects,MaxStrokes}.png` | 각 36×36 | 옵션 아이콘(흰 선) |

### 판정 글자 그림

경로: `Default Skin/InGame/Judgements`. 각 PNG는 판정 글자 하나만 담은 RGBA이고 1080p 기준 크기다(높이 27~30px, 폭은 글자
길이). 링은 없다.

| 파일 | 색 |
| --- | --- |
| `MAX.png` | 흰색 |
| `PERFECT.png` | 밝은 청록 |
| `GREAT.png` | 초록 |
| `GOOD.png` | 노랑 |
| `BAD.png` | 보라 |
| `MISS.png` | 회색 |
| `POOR.png` | 빨강 |
| `Recovery.MAX.png`~`Recovery.GOOD.png` | 같은 등급 글자의 면 아래쪽(높이의 35%부터)이 보라(`#B24AFF`), 테두리는 그대로 |

- `Recovery.*`는 [BAD 복귀 판정](Gameplay/Rules.md#bad-복귀-판정)의 GOOD~MAX 글자다(키 `Judgements.Recovery.MAX`~`GOOD`).
  일반 PNG를 고치면 `YOUMU.Assets/Scripts/MakeRecoveryJudgements.ps1`로 다시 만든다(`-Preview`는 확대 비교 그림).
- 교체할 때: 정확한 대문자 문구, 짙은 남색 윤곽, 투명 알파를 유지하고 글자 둘레에 여백을 두지 않는다.
  윤곽선 안에 글자 몸통과 떨어진 밝은 조각이 없어야 한다.
- 런타임은 픽셀 ÷ 1.5 크기로 그리고 글자 아래 끝을 판정원 위 끝보다 6 위에 둔다.
  표시 조건·수명은 [Presentation](Gameplay/Presentation.md#판정-인디케이터와-판정-글자).
- 인디케이터의 색 구간은 별도 요소이고 감싸는 반투명 판만 `InGame/Hud/TimingPanel.png`다.

### 진행 막대 그림

경로: `Default Skin/InGame/Progress`. 투명 배경 RGBA PNG 넷이고 따로 교체할 수 있다. 시간 문구는 런타임 글자다.
리플레이 조작 띠의 막대도 `Track`·`Fill`·`Marker`를 쓴다.

| 파일 | 크기 | 형태 |
| --- | --- | --- |
| `Background.png` | 1920×54 | 화면 아래 끝 전체 폭의 옅은 띠 |
| `Track.png` | 1670×9 | 옅은 남색 레일 |
| `Fill.png` | 1670×9 | 코발트 채움(잘라 보임) |
| `Marker.png` | 21×21 | 흰 원형 마커 |

교체할 때 비율·투명 여백·요소 분리를 유지하고 문구·그림자·장식을 합치지 않는다. 색은 제작 기준일 뿐이다.
배치·진행률·시간 계약은 [Presentation](Gameplay/Presentation.md#하단-플레이-진행바).

## 곡 폴더 배치

Songs 바로 아래 폴더 하나가 곡 하나다([FMT-01.8](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본)).
코드: `YOUMU.Chart/Catalog/SongLayout`, `SongCatalog`.

```text
Songs/
  <곡 폴더>/
    Music/
      <첫 아티스트> - <첫 곡명>.ymm    YMM은 하나만
      <음원 파일>                      선택 항목. YMM의 File:은 YMM 폴더 기준
    Chart/
      <첫 제작자> - <난이도명>/        차트 세트 폴더
        <이름>.ymp, <이름>.yme         같은 이름에 확장자만 다른 한 쌍
        Sounds/...                     YME 히트사운드(YME 폴더 기준)
    BG/
      bg1.png                          YMP의 BG: bg1.png
```

- YMP는 두 단계 위 곡 폴더의 `Music`에 있는 YMM 하나에 속한다. YMP 안에 YMM을 가리키는 항목은 없고 카탈로그는 Songs 전체를
  검색해 잇지 않는다. 폴더 이름 `Music`·`Chart`·`BG`는 고정이고 대소문자는 무시한다.
- `Music`에 YMM이 없거나 둘 이상이면 그 곡은 오류와 함께 목록에서 빠지고 YMP도 읽지 않는다.
- 음원이 없는 곡도 목록에 나오고 플레이·편집할 수 있다([배경소리](../Formats/Ymm.md#배경소리)).
- YMP는 `Chart/<차트 세트>/` 바로 아래에서만 읽는다. `Chart` 바로 아래의 YMP와, `Music`·`Chart`가 모두 없는 폴더
  (예전 배치 `Songs/Music`·`Songs/Patterns`·`Songs/BG` 포함)는 경고만 남기고 건너뛴다. 예전 배치를 옮기는 도구는 없다.
- 한 차트 세트 폴더에 YMP 여러 개를 둘 수 있다. 효과가 없는 난이도에도 빈 YME를 두고 YMP의 `Effect file`에 같은 폴더의 YME
  파일명을 적는다. 에디터는 선택한 쌍을 같은 위치에 저장한다.
- 곡 폴더·YMM·차트 세트 이름은 사람을 위한 관례이고 프로그램은 뜻을 해석하지 않는다(규칙에 맞는지 검사하지 않음).
  에디터의 새 난이도와 osu! 가져오기가 이 규칙으로 이름을 만든다. 제작자가 없으면 `Unknown`, 파일명에 못 쓰는 문자는 `_`.
- osu! 가져오기가 만드는 이름: 곡 폴더는 로마자 곡명의 앞 4자 + 음원 파일 바이트의 SHA-256(소문자 16진수 64자리)
  ([음원 식별](../Design/AudioIdentity.md)). 제목·아티스트가 같아도 음원이 다르면 다른 곡 폴더다. YMM·음원은
  [로마자 표시 규칙](../Formats/Ymm.md#로마자-줄과-표시)의 곡명 `Title`, YMP·YME는 `Title [난이도명]`.
  경로가 Windows 한계(폴더 247자, 파일 259자)를 넘으면 줄여 끝에 `...`를 붙인다
  ([이름 줄이기](../Design/AudioIdentity.md#이름-줄이기)).
- 곡·YMM·YMP·YME 파일에는 해시나 곡 ID를 적지 않는다.
- 기록·개별 오프셋·컬렉션은 채보 내용으로 찾으므로 곡 폴더를 옮기거나 이름을 바꿔도 이어진다.

## 자산 변경

- 기본 자산은 `YOUMU.Assets/Assets`에서 고친다.
- 새 배포 자산 종류를 더하려면 프로젝트의 `BuiltInAsset` 목록과 `GenerateAssetPack.ps1`의 source group을 함께 고친다.
- Scene에 물리 경로를 하드코딩하지 않고 `Client/App/AssetPaths.h`나 `YOUMUAssets.h`의 resolver를 쓴다.
- 사용자 곡과 스킨 선택 UI는 Client의 책임이다.

## 에디터 메트로놈

- `Default Skin/Editor`의 `MetronomeBeat.wav`·`MetronomeAccent.wav`: 내장 클릭 샘플. 48kHz 모노 PCM16, 50ms의 감쇠 정현파
  (일반 1400Hz, 마디 첫 박자 2200Hz). 외부 소스·라이선스 의존이 없다.
- `skin.ini`의 `[Editor] Metronome.Beat`·`Metronome.Accent`로 바꾼다([찾는 규칙](#히트사운드)). 재생 cue 전용이고 FFT 분석에는 넣지 않는다.
- `Tool.Marquee`·`Tool.Draw`·`Tool.Cursor`(`[Editor]`): 도구 막대의 Q 쪽(점선 사각형)·W 쪽(연필)·Select(커서) 아이콘
  (흰색 투명 PNG 96×96, 프로젝트에서 직접 제작). 막대가 켜짐·꺼짐 색으로 칠한다. Inspect는 `Common/Icons`의 `Icons.search`다.
- `Tool.Balloon`·`Tool.DengDeng`: 노트 도구의 풍선·뎅뎅 아이콘(투명 PNG 140×140, 프로젝트에서 직접 제작).
  노트 반지름의 2.8배 정사각형으로 그려진다. 풍선은 Don 노트가 보이는 색(노트 면 × Don 색)이다.
