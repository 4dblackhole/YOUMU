# 곡 선택 화면

곡·난이도를 고르고 기록을 보고 플레이(또는 에디터)로 들어가는 화면. 게임용과 에디터용이 같은 화면을 쓴다.
설계: [UI-02](../Design/Decisions.md#ui-02-ui-리디자인)([UI 리디자인](../Design/UI.md#곡-선택)).
에디터용에만 있는 것(osu! 가져오기, `+` 새 난이도)은 [EditorSongSelect](EditorSongSelect.md).

## 소유 코드

`Client/GameScene/MusicSelectScene/Submodules`. 칸마다 클래스 하나이고 칸은 자기 노드만 갖고 일어난 일만 알린다.
`MusicSelectView`만 `SongSelectionState`를 고치고 결과를 각 칸에 보인다. 칸끼리는 모른다.

| 칸 | 클래스 |
| --- | --- |
| 판·면·바깥 띠 | `SongSelectBoard` |
| 왼쪽 기록 | `SongRecordView`, 기록 필터 `RecordFilterPanel` |
| osu! 가져오기(에디터) | `OsuImportButton`, 창 `OsuImportPanel` |
| 가운데 곡 정보 | `SongInformationPanel`, 그림 `SongBackgroundPreview` |
| 검색·정렬·필터 | `SongBrowserPanel`, `SongSearchBar`, 창 `SongFilterPanel` |
| 컬렉션 탭·곡 목록 | `SongFavoriteTabs`, `SongFavoritesPanel`, `SongListView` |
| 하단 띠 | `SongSelectFooter`, 창 `PlayOptionsPanel`(`Client/Presentation`) |
| 우클릭 메뉴·삭제 확인 | `SongContextMenu`, `SongDeletionPrompt`, 판정·실행 `SongSelectMenu.cpp` |

- 선택 정책 `SongSelectionState`, 키 `SongSelectInput.cpp`.
- View → Scene 요청은 `SongSelectCommand` 값 하나이고 `MusicSelectScene`이 종류마다 `Run` 하나로 처리한다.
- 게임용·에디터용 차이(있는 칸, GO가 하는 일, Back 때 소리 유지)는 `ISongSelectRole`의 두 구현에만 있다.
- 플레이·에디터 진입은 `PendingLaunch`(로더+요청), 기록 열기는 `RecordLaunch`.
- 목록 로더·선택 상태·미리듣기는 `GameFlow/SongLibrary` 소유, Scene은 빌린다.

만들지 않는 것(폐기): 노트 종류 비율 그래프, NPS 그래프, 분석 버튼·패널, BEST 칸, 조건식 직접 입력.

## 배치

1280×720 논리 화면(좌상단 원점)의 `FixedHeight` Canvas. 좌표·크기는 `SongSelectLayout.h`와 각 칸의 `.cpp` 상수가 원본이다.
글자 Nunito(한글·일본어는 Noto Sans KR), 숫자 Barlow Semi Condensed. 그림은 선택 스킨의 `[MusicSelect]`, 빠진 부품은
내장 `Default Skin`([skin.ini](Assets.md#skinini와-씬별-이미지)). 문구·곡 정보·입력·배치는 스킨과 무관하다.

- 3열: 왼쪽 기록, 가운데 곡 정보, 오른쪽 곡 목록. 아래는 하단 띠.
- 곡 정보와 곡 목록 아래에 반투명 면 하나(`Panels.Sheet`). 기록 열에는 면이 없어 곡 BG가 보인다.

### 기록 열

선택 패턴의 로컬 기록을 최신순 여섯 개씩 보인다.

- 맨 위: `PERSONAL RECORD` 선택기와 기록 필터 버튼.
- 줄: 랭크 글자(결과 화면과 같은 기준, `Presentation/RankName.h`), SCORE(천 단위 쉼표)와 옵션 약어, 정확도(소수 둘째 자리
  버림)·모드 옵션·날짜(UTC, `2026.11.08`).
- 옵션 약어(`Records/RecordOptionText`): 플레이를 바꾸는 옵션만 아래 순서로 쉼표로 잇는다. 메트로놈·음높이 유지는 적지 않는다.

  | Accelerate | JudgeLevel 직접 지정 | Mirror | Random | 변속 효과 무시 | 스크롤 속도 |
  | --- | --- | --- | --- | --- | --- |
  | `AC1.5x`(배율) | `JL` | `MR` | `RD` | `CS` | `SS2x`, BPM 단위 `SS180` |

  자리에 안 들어가면 뒤부터 빼고 `…`를 붙인다(`AC1.5x,JL,MR,…`).
- [모드 옵션](Gameplay/PlayOptions.md#모드-옵션)은 아이콘과 숫자다. Taiko는 Max strokes이고 기본값 2도 늘 보인다.
- 상태(Cleared·Practice·Failed, 중간에 그만두면 Failed)는 판의 오른쪽 끝을 따르는 색 띠(초록·남색·빨강, `Records.Band`를 칠함)다.
  색만으로 구분하지 않도록 툴팁 첫 줄에 상태 이름을 적는다.
- 클릭: worker가 결과 상세를 읽어 결과 화면을 연다. 다시 저장하지 않고(기록 저장 줄 없음),
  Back은 곡 선택, Retry는 선택 패턴을 그 기록의 플레이 옵션(Random 시드 포함)으로 플레이.
  못 읽으면 공용 경고 `Record not opened`가 원인을 보이고 기록은 그대로다.
- 우클릭: [기록 삭제](#기록-삭제).
- 툴팁(줄 오른쪽): 상태 이름 / `Judge 70.00`·`Combo 321` / 판정 수 8개 네 줄(MAX·PERFECT, GREAT·GOOD, BAD·OK, MISS·POOR) /
  기본과 다른 옵션 전체(약어 아님) / 모드 옵션마다 한 줄(`Stroke 2`) / 플레이 시각(`2026.11.21 23:14 UTC`)과 일시정지 메뉴를
  썼으면 `Pause menu used`. 플레이 모드는 넣지 않는다. 결과 상세가 없으면 판정 줄만 뺀다(`Records/RecordJudgements`).
- 기록 없음: `NO RECORD`(모든 언어에서 영어). 패턴이 없는 곡은 열을 비운다. 불러오는 중·조회 오류 문구도 첫 줄 자리에 놓는다.
- 한 쪽을 넘을 때만 아래에 이전/다음 화살표와 쪽 번호가 나온다.
- 기록 필터 버튼(돋보기)은 필터가 기록을 제한하는 동안 반전된다. 별도 패널을 열고 기록 영역은 그대로 둔다.
  조건·적용·취소는 [기록 필터](Gameplay/PlayOptions.md#기록-필터).

### 곡 정보 열

위부터 정사각 재킷, 아티스트, 곡명, 채보 제작자, 난이도 블록(패턴 이름 + 난이도 값 배지), 수치 3×2.

- 난이도 값: `SongCatalogPattern::calculatedDifficulty` 소수 둘째 자리, 미계산 `—`.
- 난이도 블록은 패턴 이름의 렌더러 측정 너비(`MeasuredSize`)만큼 넓어진다. 아티스트·제작자 아이콘 위치도
  이름의 측정 너비를 따른다. 측정 전 첫 프레임은 라틴 대문자·숫자를 0.72em으로 넉넉히 어림해 이름이 잘리지 않고,
  다음 프레임에 측정 너비로 맞춘다.

  | 블록 너비 | 값 |
  | --- | --- |
  | 최소 | 130.67(`layout::DifficultyBlock`) |
  | 최대 | 400(`layout::DifficultyBlockMaxWidth`)과 열의 글자 폭 중 작은 값. 넘는 이름은 잘린다 |
- 아티스트·제작자가 없으면 그 줄과 아이콘을 숨긴다. 패턴이 없으면 수치 표를 숨긴다.

  | 칸 | 값 | 없을 때 |
  | --- | --- | --- |
  | Base BPM | YMP `Base BPM`(Accelerate BPM 지정·BPM 단위 스크롤 속도·곡 필터·정렬과 같은 값) | 올바르지 않으면 `—` |
  | Length | timer 0부터 마지막 노트(롱노트는 꼬리)까지. 음원 길이와 무관, 곡 필터의 Length와 다른 값 | 노트 없으면 `—` |
  | Notes | 기본 플레이 세션의 논리 노트 수(롱노트 머리·꼬리는 하나, 틱·입력 수 아님) | 집계 불가 `—` |
  | JudgeLevel, HP level | 패턴 값, 소수 둘째 자리 | HP 미지정은 파서 기본 `9.00` |
  | Mode | 패턴의 게임 모드 | |

- Base BPM 칸 툴팁: 유효 타이밍 구간의 BPM 범위 `BPM 120–180`(변속 없으면 `BPM 150`, 모르면 없음). 목록 캐시에 보관한다.
- JudgeLevel 칸 툴팁([UI-02](../Design/Decisions.md#ui-02-ui-리디자인)): MAX·Perfect·Great·Good·Bad 순서로 위에서부터
  빈틈없이 쌓은 판정 색 띠. 지연·숨김·자리는 다른 툴팁과 같다([툴팁](TextManagement.md#툴팁)).
  - 띠마다 그 판정의 반폭을 `±4.5 ms`처럼 적는다. ms 소수 둘째 자리에서 반올림하고(0.005는 올림), 끝의 0과 점은 뺀다.
  - 값은 패턴의 JudgeLevel로 판정과 같은 `AccuracyRange`가 기본 범위(레벨 50 표)에서 계산한다
    ([판정과 점수](Gameplay/Rules.md#판정과-점수)의 표 × `50 / JudgeLevel`).
  - 플레이 옵션의 JudgeLevel 변경과 싱코페이션 범위는 넣지 않는다.
  - 색은 판정 색(`LaneKeyBeam::GradeColor`)이고, 글자는 어두운 바탕(Bad)만 흰색, 나머지는 `theme::Ink`다.
- 곡명·아티스트·난이도명·제작자는 이름 하나를 한 줄로 보이고 길면 잘린다. 표기는 옵션 `Song text`
  (`First notation`: 첫 번째 비어 있지 않은 이름, `Romanized`: 로마자 줄, [YMM](../Formats/Ymm.md#로마자-줄과-표시)).
  곡명이 없으면 YMM 파일명을 쓴다.
- 각 줄의 [툴팁](TextManagement.md#툴팁): 로마자 줄과 모든 이름을 ` · `로 이음.
- 정렬과 플레이·결과·타이틀 재생기에 넘기는 이름도 표시 중인 표기다. 옵션을 바꾸면 선택 곡을 유지한 채 곧바로 다시 정렬한다.

### 재킷과 전체 배경

- 재킷: 선택 YMP의 `BG:`를 곡 폴더 `BG`에서 읽어 원본 비율로 가운데를 정사각으로 잘라 채운다.
- 같은 이미지를 UI 뒤 전체 배경에도 쓴다. 화면은 16:9 이상 배치 전체이고 배치는 [배경 배치](Gameplay/Presentation.md#키빔과-배경)를 따른다.
- 그림은 창의 픽셀 크기로 한 번 읽고 재킷은 그것을 밉맵으로 줄여 그린다([그림을 읽는 크기](Assets.md#그림을-읽는-크기)).
  창이 커져 더 큰 단계가 필요하면 다음 Update에서 보이는 그림을 다시 읽고 앞 그림을 놓는다. 경로마다 그림은 하나다.
  그림은 Canvas의 화면 크기로 요청한다(다른 화면에 있는 동안 창이 바뀌어도 다시 들어올 때 첫 요청부터 맞는 단계).
- 처음 보는 그림은 작업 스레드에서 디코드한다. 준비 전에 다른 패턴으로 옮기면 결과를 버린다.
- 최근 배경 64장(`SongBackgroundPreview::RecentBackgrounds`)만 `ImageLease`로 갖고 더 오래된 `ImageLease`는 끝낸다.
  이유: 엔진 이미지 칸은 모든 화면이 함께 써서, 안 놓으면 칸이 차 새 그림과 다른 화면의 스킨이 안 올라간다.
  그림은 마지막 `ImageLease`가 끝날 때 놓인다. 같은 그림을 다른 화면(플레이, 에디터 곡 선택, 타이틀 앨범 아트)이 참조하면 남는다.
  놓인 곡으로 돌아오면 다시 읽는다.
- BG 미지정·읽기 실패·선택 없음: 빈 재킷(`Detail.JacketEmpty`), 전체 화면은 스킨 배경. 이전 채보의 배경을 남기지 않는다.

### 곡 목록 열

위부터 폴더 탭(All + 컬렉션, 오른쪽 끝 ★ 컬렉션 관리), 검색창(돋보기·곡 수), 정렬/필터 행, 곡 목록.

- 목록이 넘칠 때만 공용 [스크롤바](TextManagement.md#스크롤바)가 나온다. 활성 필터가 있으면 필터 버튼이 코발트로 찬다.
- 곡 카드: 곡명·아티스트 한 줄씩, BG 썸네일 없음. 선택 카드 안에 난이도 행(이름과 난이도 값)이 펼쳐진다.
- 재생 중 표시: 선택 곡의 소리가 재생 중이면 곡명 앞에 오르내리는 금빛 막대 세 개. 일시정지·정지 중이거나 아직 다른 곡이
  들리면 숨긴다.
- 카드의 곡명·아티스트는 이름이 여럿이거나 잘렸으면 모든 이름을 [툴팁](TextManagement.md#툴팁)으로 보인다.
- 키보드 포커스 그림은 아직 없다.

### 하단 띠

- 왼쪽 끝 `Back`, 오른쪽 끝 `GO`, 가운데 게임 모드 선택·`Play options`·옵션 톱니.
- 진입 오류는 GO 위 말풍선. 패턴이 선택되지 않으면 GO는 꺼진 모양.
- `Play options` 오른쪽에 기본과 다른 옵션 수의 [배지](Gameplay/PlayOptions.md#플레이-옵션-패널)(0이면 숨김).
- 버튼(Back·GO·게임 모드·옵션 톱니·기록 필터·컬렉션 관리)은 이름과 단축키 툴팁이 있다.
- 기록 선택기·정렬·게임 모드는 공용 [드롭다운](TextManagement.md#드롭다운).
- 영어 문구는 첫 글자만 대문자(`Personal record`). 언어를 바꾸면 문구를 즉시 갱신한다([문구 관리](TextManagement.md)).

## 화면비 대응

- 16:9~32:9: 논리 폭만 늘어난다. 기록 열은 왼쪽 끝, 곡 목록은 오른쪽 끝 기준, 곡 정보와 하단 띠의 가운데 묶음은 가운데.
- 면 그림은 16:9의 오른쪽 끝까지이고 더 넓으면 그림의 오른쪽 끝 색으로 잇는다(비스듬한 가장자리는 안 늘어남).
- 16:9보다 좁으면 16:9 배치 전체를 같은 비율로 줄여 가운데에 두고 위아래 `#04070D` 띠. 좁은 화면용 배치는 없다.
- 32:9보다 넓으면 32:9 배치를 유지하고 좌우에 같은 띠.
- 검색창과 Play options·곡 필터·기록 필터 창도 같은 비율로 줄어든다.
  옵션 서랍·컬렉션 패널은 아직 화면 크기에 직접 맞추는 배치다.

## 곡과 난이도 포커스

곡과 패턴을 별도 패널로 나누지 않는다. 포커스된 곡 카드 하나만 늘어나 그 곡의 패턴 목록이 펼쳐진다.

| 입력 | 동작 |
| --- | --- |
| `←` / `→` | 이전·다음 곡, 첫 난이도에 포커스 |
| `↑` / `↓` | 난이도 이동. 마지막에서 `↓`는 다음 곡의 첫 난이도, 처음에서 `↑`는 이전 곡의 마지막 난이도 |
| `Enter` / `Space` / `GO` | 곡과 난이도가 모두 유효할 때만 진입 |
| 난이도 행 클릭 | 다른 난이도는 선택만, 이미 선택된 난이도는 진입 |
| 곡 카드 클릭 | 포커스만 바꿈 |
| `Escape` / `Back` | 타이틀로 |
| 옵션 톱니 / `Ctrl+O` | 왼쪽 옵션 패널 열고 닫기. 보이는 동안 뒤쪽 곡·난이도·검색 입력은 멈춤 |
| `Play options` / `F1` | 플레이 옵션 패널(게임 곡 선택만). 열려 있으면 `F1`은 닫기(적용), `F2`는 패널 항목만 기본값(Reset) |
| `Ctrl+F` | 검색창 포커스, 기존 검색어 전체 선택 |

- 플레이를 마치고 돌아오면 같은 곡의 플레이한 난이도에 포커스가 남는다. 포커스된 카드는 늘 전체가 보이게 scroll한다.
- 패턴이 없는 곡도 나온다. 난이도 자리에 `NO DIFFICULTIES`(모든 언어에서 영어), 곡명·아티스트·재킷은 유지하고
  난이도·수치·기록 칸은 비운다. `GO`는 꺼지고 `↑`/`↓`는 그 곡을 한 칸으로 지난다.
- 곡이 하나도 없으면 목록 자리에 `NO DIFFICULTIES` 한 줄, 기록·정보 칸은 비운다.
- 검색·필터·폴더로 목록이 비면 문구 없이 빈 목록이다. 이때 기록·정보 칸도 빈다(설계의 "기록·정보 칸 유지"는 미구현).

## 검색과 정렬

### 검색

- 검색창은 엔진 입력칸이다(`SongSearchBar` 소유, `UiTheme` 검색 칸 스타일). IME 조합과 편집 키는
  엔진 [입력칸](../../Dependencies/PhantomCore/Docs/Visual2DArchitecture.md#키보드-포커스와-입력칸) 계약을 따른다.
- 검색창을 누르거나 `Ctrl+F`면 키보드 포커스를 받는다. 다른 곳을 누르면 확정하고 놓는다(그 누르기는 아래 컨트롤에도 간다).
- 확정 문자열이 바뀌면 그 Update에서 결과를 갱신한다. 조합 중 Enter/Escape는 IME에 넘기고 조합 밖에서는 검색 편집만 끝낸다.
- 포커스가 있는 동안 방향키·Space·Enter·Escape는 곡 이동·플레이·뒤로 가기를 하지 않는다(키보드 라우터의 `captured`).
- Scene이 숨거나 옵션·창·알림·메뉴가 덮으면 포커스를 놓는다.
- 대상: 곡명·아티스트의 모든 표기와 로마자 줄, YMM 곡 태그, YMP 패턴 태그.
- 규칙: 공백(전각 포함)으로 나눈 단어의 대소문자 무시(Unicode invariant lowercase) 부분 일치를 AND. 순서 무관, 단어가 서로
  다른 필드에 있어도 일치. 빈 검색어는 전체.
- 결과 단위는 곡이다. 패턴 태그로 일치해도 패턴 목록을 자르지 않는다.

### 정렬

`난이도순`, `곡 이름순`, `아티스트 이름순`, `Base BPM순`.

- `난이도순`: 난이도가 미계산이라 catalog 순서를 유지한다. 노트 수·판정 범위로 가짜 순위를 만들지 않는다.
- `Base BPM순`: 각 곡의 첫 패턴 `baseBpm` 오름차순(다른 패턴·변속 범위는 안 씀). 동률은 catalog 순서, 패턴이 없거나
  유효한 값이 없으면 뒤.
- 검색 결과에도 적용한다. 정렬·언어를 바꿔도 선택 곡과 정렬 항목을 유지한다.

### 곡 필터

정렬 옆 `필터` 버튼이 모달 창을 연다. 맨 위 Game mode는 catalog에 있는 값 중 하나 또는 전체를 고르는 드롭다운, 아래는 줄마다
스위치·이름·Minimum·Maximum.

| 줄 | 값 | 빈 값·모름 |
| --- | --- | --- |
| Note count | 0 이상 정수, 기본 플레이 세션의 논리 노트 수 | 집계 미상 패턴은 범위를 지정하면 제외 |
| Base BPM | 0 이상 유한한 수, 패턴의 `baseBpm`(변속 범위 아님) | |
| JudgeLevel | 1–100 | |
| Difficulty | 유한한 수, `calculatedDifficulty` | 미계산은 어느 범위에도 안 맞음. 계산값이 없으면 줄 전체가 꺼진 모양 |
| HP | 1–100, 패턴의 HP(누락 시 9.00) | |
| Length (s) | 0 이상의 초, 첫 노트부터 마지막 노트 항목까지(롱노트 끝 포함) | 노트 없는 패턴은 범위를 지정하면 제외 |
| Tag | 태그 하나(한 칸) | 곡·패턴 태그 중 하나와 대소문자 무시 전체 일치 |

- 빈 경계는 제한 없음, 경곗값 포함. 최소 > 최대이거나 입력이 유효하지 않으면 오류 줄을 보이고 기존 조건을 유지한다.
- 켜진 줄은 같은 패턴에서 AND. 일치하는 패턴만 카드에 보이고 그런 패턴이 없는 곡은 빠진다. 검색·정렬과 함께 적용한다.
- 줄 스위치: 빈 줄에 값을 넣으면 저절로 켜진다. 끈 줄은 값을 남긴 채 조건에서 빠지고 값을 고쳐도 다시 켜지지 않는다.
  값을 모두 지우면 처음 상태로 돌아간다. 값이 없는 줄은 켤 수 없다. 꺼진 줄의 값도 적용할 때 검사한다.
  창을 다시 열면 값과 스위치가 그대로다.
- `Apply`·조합 밖 Enter: 확정. `Reset`: 편집 중인 조건만 비움(적용해야 반영). `Cancel`·✕·조합 밖 Escape·Scene 숨김: 취소.
- 열린 동안 뒤쪽 검색·목록·플레이·옵션 단축키를 막는다.
- 조건은 선곡 상태에만 두고 파일로 저장하지 않는다.
- `calculatedDifficulty`는 미계산(0과 구별)이 초기값이다. 저장하지 않으며 난이도 알고리즘과 척도는 미정이다.

검증: `SceneStateTests`(검색, BPM 정렬, 필터 AND), `RunMusicSelectViewTests`(검색칸 입력·IME·키 차단·짧은 스트레스, 드롭다운, 필터 창과
줄 스위치, 모달 격리), `SongCatalogTests`(채보 길이, 캐시 복원). 실제 IME 후보 선택과 클립보드는 자동 검사 밖이다.

## 우클릭 메뉴

게임·에디터 곡 선택에서 곡 카드나 난이도 줄을 우클릭하면 뜬다.

- 우클릭은 그 곡(과 난이도)을 고르지만 시작하지 않는다.
- 엔진 팝업 메뉴(`UiTheme::ContextMenu`: 모서리 4의 남색 판, 30px 흰 Segoe UI 13px 줄, 가리킨 줄은 코발트, 묶음 사이 9px와
  가는 선)다. 포인터 오른쪽 아래에 열고 자리가 없으면 왼쪽·위로 연다. ↑↓·Enter로도 고른다.
- 항목을 누르면 실행. 메뉴 밖 클릭(왼쪽·오른쪽)이나 Esc는 닫기만 하고 아래 컨트롤을 누르지 않는다. 메뉴 위 오른쪽 클릭은
  메뉴를 둔다. 휠은 메뉴를 둔 채 아래 곡 목록을 스크롤한다.
- 열린 동안 곡 선택의 키와 툴팁은 쉰다. 목록을 읽는 중에는 열지 않는다.

| 항목 | 난이도 줄 | 곡 카드 | 하는 일 |
| --- | --- | --- | --- |
| New difficulty | ○ | ○ | 그 곡의 [새 난이도](EditorSongSelect.md#새-난이도-생성)(게임 곡 선택에서도) |
| Edit | 게임 곡 선택만 | — | 그 난이도를 에디터로 연다. 에디터를 나가면 에디터 곡 선택으로 간다 |
| Delete difficulty… | ○ | — | 그 난이도를 휴지통으로 |
| Delete song… | ○ | ○ | 곡 폴더 전체를 휴지통으로 |
| Open folder | ○ | ○ | 탐색기로 곡 폴더를 연다 |
| Collections… | 패턴이 있을 때 | 패턴이 있을 때 | 고른 패턴의 [컬렉션](#컬렉션즐겨찾기-폴더) 관리 창 |

삭제는 공용 알림으로 먼저 묻는다.

- 제목 `Delete difficulty?`/`Delete song?`, 설명은 휴지통으로 가며 되살릴 수 있다는 문장, 상세에 곡(과 `[난이도]`) 이름과
  지울 경로(Songs 기준, 폴더는 끝에 `/`).
- 왼쪽 끝 `Delete`만 지운다. `Cancel`·Enter·Esc는 아무것도 안 바꾼다. 다른 알림이 위에 뜨면 묻던 삭제는 버린다.
- 난이도(`GameFlow/SongDeletion`의 `PlanDifficultyDeletion`): 그 YMP와, 같은 곡의 다른 차트가 안 쓰는 YME.
  차트 세트 폴더에 그 둘뿐이면 폴더째, 다른 파일이 있으면 그 파일과 폴더는 남긴다.
- 곡(`PlanSongDeletion`): YMM이 있는 `Music`의 상위 곡 폴더 전체.
- 지울 경로는 모두 Songs 폴더 안이어야 한다(대소문자 무시). Songs 자체나 그 밖은 거부하고 오류 알림.
- 확인하면 미리듣기 음원을 놓고 `TryRecyclePaths`(SHFileOperation, 되돌리기 가능)로 보낸 뒤 목록을 다시 읽는다.
  휴지통에 못 넣는 항목(네트워크 드라이브 등)은 Windows가 영구 삭제 전에 한 번 더 묻는다. 실패하면 `Not deleted` 알림.
- 기록 DB·컬렉션·곡별 오프셋은 그대로 둔다(대상이 없는 항목은 표시되지 않을 뿐).

### 기록 삭제

기록 줄 우클릭은 메뉴 없이 바로 공용 알림으로 묻는다.

- 제목 `Delete record?`, 설명은 기록 DB에서 지우며 되돌릴 수 없다는 문장.
- 상세: 곡과 `[난이도]` 이름, 랭크·SCORE·정확도, 상태와 기본과 다른 옵션, 플레이 시각.
- `Delete`만 지운다. `Cancel`·Enter·Esc·다른 알림은 곡 삭제와 같다.
- 확인하면 기록 칸의 worker가 `PlayRecordStore::Delete`(그 `Id` 한 줄)와 지금 쪽 다시 읽기를 한 작업으로 한다
  (지운 기록이 다시 보이지 않음). 기록 필터는 유지한다. 쪽이 비면 앞 쪽을 보인다.
- 못 지우면(쓰기 금지 DB 등) 기록은 그대로 두고 `Record not deleted` 알림.
- 이미 연 결과 화면은 결과의 사본을 가져, 그 기록을 지워도 바뀌지 않는다.

소유: `SongContextMenu`(항목을 엔진 메뉴로 열고 고른 번호를 돌려줌), `SongSelectMenu.cpp`(우클릭 판정과 항목 실행), `SongDeletionPrompt`(질문과 승인된 답),
`MusicSelectScene`(Edit·휴지통·탐색기 실행).
검증: `TestSongDeletionPlan`(지울 경로 계획과 거부), `RunMusicSelectViewTests`의 `TestSongContextMenu`·`TestRecordDeletion`,
`TestRecordFilters`(`Delete`가 한 줄만 지움). 실제 휴지통 이동과 탐색기 열기는 자동 검사 밖이다(사용자 파일을 건드림).

## 컬렉션(즐겨찾기 폴더)

osu!의 컬렉션과 같다. 화면 이름 `Collections`(한국어 `컬렉션`), 코드 이름 `SongFavorites*`.

- 게임·에디터 곡 선택의 목록 맨 위에 `전체`와 컬렉션 탭. 넘치면 휠이나 탭 아래 가로 스크롤바로 옮긴다.
- 컬렉션을 고르면 거기 든 패턴과 그 곡만 보인다. 검색·곡 필터와 AND. 빈 컬렉션은 빈 결과.
- 순서는 이름순(대소문자 무시, 숫자는 값 순서: `Folder 2` < `Folder 10`).

관리 패널(탭 줄 오른쪽 끝 ★):

- 체크 칸: 현재 패턴 넣고 빼기(선택 패턴이 없으면 이것만 꺼짐). 이름 행: 이름 변경·삭제·내보내기 대상 선택.
- 생성·이름 변경은 이름 대화상자(`UiNameDialog`: 평평한 모달과 엔진 입력칸, 컬렉션 창 위). 열리면 입력칸이 포커스를 받고
  글이 모두 골라진다. 앞뒤 공백을 정리하고 빈 이름·제어문자(ASCII C0)·다른 컬렉션과 대소문자만 다른 이름은 거부한다(이유는
  상태 줄, 창은 남음). Enter·OK는 받고 Esc·Cancel·✕는 닫는다. 입력칸에 포커스가 없어도(OK를 누른 뒤) Enter·Esc가 같다.
  IME 조합 중 Enter는 조합을 끝낼 뿐이다. 입력칸보다 긴 이름(1,000 UTF-16 단위 초과)은 잘린 채 열리고 상태 줄에
  이유가 뜬다. 잘린 그대로는 받지 않고, 고친 이름만 받는다.
- `Import`: 컬렉션 파일(`*.json`)을 골라 편집 사본에 더한다. 같은 이름(대소문자 무시)이 있으면 채보를 합치고(라벨은 비어
  있던 것만 채움) 없으면 새 컬렉션. 상태 줄 `Imported: 이름 (채보 수)` / `Merged into: 이름 (채보 수)`.
- `Export`: 고른 컬렉션의 편집 사본 내용을 저장 창에서 정한 곳에 바로 쓴다(적용 여부 무관).
- 모든 편집은 사본에 한다. `적용`/Enter로 함께 저장, `닫기`/Escape/Scene 숨김은 전체 취소.
- 이름·파일 대화상자의 확인/취소 키를 패널의 적용/닫기나 플레이 명령으로 다시 해석하지 않는다.
- 컬렉션 삭제는 그 파일만 지운다. 활성 컬렉션이 삭제되면 `전체`로 간다.
- 패널은 배경 탐색·플레이·옵션 단축키를 막는다.

### 저장과 공유

컬렉션 하나 = 사용자 Asset 폴더(`BuiltInAssets::UserAssetRoot()`)의 `Collections/<이름>.json` 하나.
파일을 그대로 주고받거나 Import/Export로 나눈다. 개발 빌드의 `Client/Assets/Collections/`는 git이 무시한다.

- 두 곡 선택 Scene은 진입할 때 폴더를 다시 읽어 같은 컬렉션을 공유한다. 탭 선택은 Scene마다 따로이고, 다시 읽어도 같은
  이름이면 고른 탭이 유지된다.
- 채보 식별: 경로가 아니라 YMP 파일 내용의 SHA-256(`Catalog/ChartHash.h`, 소문자 16진수 64자, catalog가
  `SongCatalogPattern::chartHash`로 계산해 디스크 인덱스에 보관). 곡 폴더를 옮기거나 다른 사람의 Songs에서도 찾고,
  채보 파일을 고치면 해시가 바뀌어 컬렉션에서 빠진다.
- 파일 이름: 컬렉션 이름에서 Windows 금지 문자(`<>:"/\|?*`, 제어문자)를 `_`로, 끝의 점·공백 제거, 장치 이름(`CON` 등)은
  앞에 `_`, 100자 초과분 자름, 빈 이름은 `Collection`, 겹치면 ` (2)`. 진짜 이름은 파일 안의 `name`.
- 적용: 바뀐 파일만 원자적으로 바꿔 쓴 뒤, 안 쓰게 된 파일을 지운다. 쓰다 실패하면 아무것도 지우지 않고 오류를 보이며
  디스크 상태를 다시 읽는다.
- 읽을 수 없는 파일은 건너뛰고 패널에 이름을 알리며 덮어쓰지 않는다. 폴더 자체를 못 읽으면 저장을 막는다.
- 같은 이름의 파일이 여럿이면 한 컬렉션으로 합치고, 다음 저장 때 파일 하나로 모으고 나머지를 지운다.
- 지금 없는 채보도 컬렉션에서 저절로 지우지 않는다. YMP/YMM은 바꾸지 않는다.

파일은 UTF-8 JSON(BOM 허용, 멤버 순서 무관, 중복·모르는 멤버는 거부).

```json
{
  "format": "YOUMU collection",
  "version": 1,
  "name": "練習",
  "charts": [
    {"sha256": "ba7816bf…", "title": "Angel Dream", "artist": "Takahashi yoko", "pattern": "Oni"}
  ]
}
```

`title`·`artist`·`pattern`은 없는 채보를 알아보게 하는 라벨이고 생략할 수 있다. 채보를 넣을 때 곡의 첫 이름·첫 아티스트·
패턴 이름을 적고, 패널을 열 때 라벨이 없는 채보는 목록에 있으면 채운다(적용하면 저장).

### 예전 favorites.json

`Option.ini` 옆 `favorites.json`(모든 폴더를 패턴 경로로 저장)은 처음 읽을 때 한 번 옮긴다.

1. 폴더마다 같은 이름의 컬렉션을 만들거나 합치고, 각 경로의 채보 파일을 읽어 해시로 넣는다.
2. 컬렉션 파일을 다 쓴 뒤 `favorites.json`을 `favorites.v1.json`(있으면 `favorites.v1 (2).json`…)으로 이름만 바꾼다.

- 그 경로에 채보 파일이 없는 항목은 컬렉션에 못 들어가고 `favorites.v1.json`에만 남는다.
- 못 읽거나 쓰다 실패하면 파일을 그대로 두고 패널에 알리며 다음에 다시 시도한다(합치기라 되풀이해도 같음).

소유: `SongFavorites`(폴더 읽기·저장·옮기기), `SongFavoritesValues`(편집 사본), `SongFavoritesJson`(JSON 경계),
`SongFavoriteTabs`(탭), `SongFavoritesPanel`(관리, 파일 창은 `CollectionFilePicker`로 바꿀 수 있음),
`SongSelectionState`(필터에 컬렉션 소속 결합).
검증: `TestSongFavoritesPersistence`(파일 이름, 저장·복원, 실패, 합치기, 내보내기·가져오기, 손상·미래 버전),
`TestSongFavoritesMigration`, `TestSongFavoriteSelection`, `TestSongCatalogIndex`(채보 해시),
`RunMusicSelectViewTests`(이름 입력, 관리·탭·모달, Export·Import).

## 실행 데이터

행에는 `SongCatalog`가 읽은 실제 제목·아티스트만 쓴다. 목록 탐색(점진 게시, 재진입, 루트 변경, 캐시, 취소)은
[자원 로딩](ResourceLoading.md)이 원본이다. 곡 선택 쪽 계약:

- 탐색 중에도 읽힌 패턴은 선택·진입할 수 있다. 새 난이도 생성·가져오기는 탐색 완료 뒤에만 된다.
- 목록이 바뀌어도 선택한 곡·패턴(경로 기준)과 검색·필터를 유지한다.
- 손상된 파일은 진단을 남기고 그 항목만 빠진다. 음원이 없거나 열리지 않는 곡은 목록에 남고 음악 없이 플레이한다
  ([음원은 선택 항목](../Design/Decisions.md)). 미리듣기가 실패하면 게임 로그에 한 줄 남기고 멈춘다.
- `GO`: `PlaySessionLoader` worker가 선택 패턴을 검증하고 세션을 만든다. 실패하면 Scene을 바꾸지 않고 GO 위 말풍선에 오류.
  성공하면 요청과 세션을 `GameplayLaunchStore::SetValidated`로 넘기고 `DestroyOnExit` 플레이 Scene으로 간다(같은 파일을
  다시 읽지 않음). 플레이 Scene은 `Snapshot()`으로 `GameplayLaunchRequest` 사본을 받는다.
- 에디터 진입(에디터 곡 선택의 GO, 게임 곡 선택의 Edit): `EditorDocumentLoader`가 같은 worker에서 모드의 `OpenDocument`로
  열고 `SetValidatedDocument`로 넘긴 뒤에만 에디터 Scene으로 간다. 안 열리면 같은 오류 말풍선.
  플레이 검사를 쓰지 않는 이유: 에디터는 노트 없는 채보도 열어야 하고 `ChartEditor`만 하는 검사(배경 경로, 마디 밖 타이밍
  지시)가 있다.
- 대기 중 다른 패턴으로 옮기거나 화면을 나가면 그 진입은 취소된다.
- 한 Update는 Scene 전환을 한 번만 요청한다. 진입 하나가 진행 중이면 다른 진입(GO, Edit, 새 난이도, 기록 열기)은 받지 않는다.

## 미리듣기와 타이틀 플레이어

`SongLibrary`는 `SongCatalogLoader`·`SongSelectionState`·`SongPreviewController`·Songs 루트를 묶는다. `YOUMUGame`이 둘을
갖는다: 타이틀(`YOUMULogoScene`)과 게임 곡 선택(`LobbySceneId`)이 함께 쓰는 것, 에디터 곡 선택용. 에디터 곡 선택은 타이틀의
곡을 이어받지 않고 그 화면의 선택 곡을 새로 재생한다. 켜진 화면이 목록 반영과 재생 갱신을 돌리므로 어느 쪽이 먼저 열려도 된다.

- 재생기는 곡을 음원 경로로 식별한다(catalog 인덱스 아님). 목록이 갱신·재정렬돼도 같은 곡이면 소리가 안 끊긴다.
  포커스한 곡 = 재생할 곡, 타이틀의 현재 곡 = 곡 선택의 선택 곡.
- [음악 불러오기](Gameplay/Audio.md#음악-불러오기) 옵션의 방식으로 열고 준비가 끝나면 200ms fade로 재생한다.
- 선택이 바뀌면 이전 로딩을 버리고 최신 선택을 연다. 버리는 clip은 `AudioSystem::DiscardClip`에 넘겨 디코딩을 멈춘다
  (곡을 빠르게 넘겨도 디코딩이 쌓이지 않음).
- 실패한 파일은 매 Update 재시도하지 않는다. 다른 선택·재생 버튼·Scene 재진입 때 다시 시도한다.
- 곡 끝: 곡 선택은 그 곡을 반복, 타이틀은 다음 곡. 화면이 바뀌는 즉시 그 화면의 규칙을 따른다.
- 곡 선택은 들어올 때 일시정지·정지된 곡도 다시 재생한다(포커스한 곡이 없으면 소리를 끔).
- 타이틀 ↔ 게임 곡 선택(Game Start, Back)은 곡과 소리를 그대로 잇는다.
- 로딩·플레이·결과·에디터 곡 선택·에디터·`.osu` 가져오기·새 난이도로 갈 때는 소리를 멈추되 곡 선택은 남긴다.
  결과에서 돌아오면 그 곡을 처음부터 재생한다.
- 검증: `RunTitlePlayerTests`, `SceneStateTests`(`MusicPlayerState`).
