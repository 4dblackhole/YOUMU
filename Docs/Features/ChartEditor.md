# 차트 에디터

YMP/YME 채보를 편집하는 화면이다. 탭은 Compose·Audio·Metadata 셋이고 플레이 모습은 Compose의 Realtime 보기 위쪽 Preview로 본다.
진입은 타이틀 → Editor → [에디터 곡 선택](EditorSongSelect.md)의 난이도 또는 [새 난이도](#새-난이도)다.
결정: [EDIT-01·02](../Design/Decisions.md#edit-01-에디터), [UI-01](../Design/Decisions.md#ui-01-화면과-키-설정),
[UI-02](../Design/Decisions.md#ui-02-ui-리디자인). 시안: [UI 리디자인](../Design/UI.md#차트-에디터).

## 화면 구성

배치 수치는 `EditorLayout.h`(1280×720 논리 화면), 실시간 시간축은 `EditorTimeAxis.h`가 소유한다. 16:9보다 좁으면 16:9 배치를
줄여 위아래 띠를 두고, 더 넓으면 32:9까지 시간축이 넓어진다.

| 줄 | y | 높이 | 내용(왼쪽부터) |
| --- | --- | --- | --- |
| 메뉴 줄 | 0 | 36 | File·Edit, 화면 탭(Compose·Audio·Metadata), 문서 이름(`대표 곡명 · 아티스트 [난이도]`), 새 난이도의 `New`, 저장 안 한 변경의 금빛 점, 모드 표시 |
| 본문 | 36 | 608 | 고른 화면 탭 |
| 재생 줄 | 644 | 32 | 보기 탭(Realtime·Score), 재생/일시정지, 첫 노트·마지막 노트로 이동(Z·X와 같음), 현재 시각, 재생 속도, Metronome, 타임라인, 곡 길이 |
| 아래 줄 | 676 | 44 | Back, 상태 문구(입력 오류·화면 구성 오류), Save(새 난이도는 Create) |

- 재생 줄은 모든 화면 탭에서 같은 자리다. 보기 탭은 Compose의 것이라 다른 화면 탭에서는 꺼진 채 자리를 지키고 고른 보기를 유지한다.
- 현재 시각은 ms 입력칸이다. 재생 중에는 꺼져 틀이 흐려지고 흐르는 시각만 보인다.
- 세 줄은 엔진 컨트롤이다(`EditorShell`, 재생 줄은 `EditorTransport`). 버튼은 누른 채 그 위에서 뗄 때 실행하고, 밖으로 나가 떼면
  실행하지 않는다. Back·Save 모양은 스킨의 `Buttons.SlantRight`·`SlantLeft` 그림, 타임라인·박자 분할은 엔진 슬라이더다
  (`Editor` 스킨 부품, [Assets](Assets.md)). 저장 안 한 변경이 있으면 Save 글이 `saveDirty`다.
- 멈춘 동안 시각 칸은 ms를 정수로 반올림해 쓴다(0.5는 0에서 먼 쪽, -0은 0, 큰 값도 지수 표기 없음). 소수를 입력하면
  그 시각으로 정확히 옮기고 다시 정수로 보인다. 타임라인 손잡이는 범위(채보 끝, 재생이 연 음악 길이)가
  바뀌면 다시 놓인다.
- Curves·Find가 열린 동안 막(`Editor.DialogScrim`)이 셸과 탭의 엔진 컨트롤 위에 서서 화면 전체를 어둡게 하고 그 아래의 누르기를
  받는다. 대화상자는 막 위의 자기 그림 층에 그리고 그 입력칸은 막 위로 올라간다. Alt+F·F10·Alt+E는 메뉴를 열지 않는다
  (대화상자가 엔진 대화상자로 옮기기 전까지).
- 저장(Create 포함)에 성공하면 화면 가운데를 가로지르는 반투명 검은 띠(`EditorSavedBand`, 높이 96)에 `Saved`와 YMP 파일 이름을
  보인다. 2초 뒤 0.3초 동안 흐려지며 사라지고, 보이거나 흐려지는 중에 다시 저장하면 처음부터다.
  띠는 누르기를 받지 않아 아래의 칸·노트를 그대로 누를 수 있고, 화면 탭을 바꿔도 이어진다. 대화상자보다는 아래다.
  실패하면 띠 없이 경고만 보인다.
- 끌기(선택 사각형 등)는 셸 위로 지나가도 이어지고 셸 위에서 떼어도 끝난다. 셸 컨트롤 위의 새 누름만 그 컨트롤 것이다.

### Compose

자리는 `editor_layout::RealtimePlaces`·`ScorePlaces`가 정한다(1280×720, 경계 높이 H = 360).

| 자리 | Realtime | Score |
| --- | --- | --- |
| Tools | 왼쪽 위 288×H | 왼쪽 위 288×248 |
| Preview | 가운데 열. 그림은 16:9(최대 704×396), 양옆은 어두운 색 | 없음 |
| Inspector | 오른쪽 위 288×H | Tools 아래 288×360 |
| 줄 머리 | 왼쪽 184. 레인 머리와 효과 행 6개(레인 아래부터, 높이 16~22) | 없음 |
| 눈금자·레인·띠 | 20 · 96 · 12, 화면 오른쪽 끝까지 | 없음 |
| 그래프 | 띠 아래, 목록 앞까지. 고른 효과 행 하나 | 없음 |
| 목록 | 띠 아래 오른쪽 288. H 360에서 5행 | 없음 |
| 악보 | 없음 | Tools 오른쪽 전부 |

- 넓은 화면에서는 가운데(Preview 열, 시간축, 악보)만 넓어진다.
- Tools: 노트 도구 띠(모드가 그리는 그림), Beat(글·분할·입력칸·슬라이더), Line break(Score에서만 켜짐), 롱노트 끝을 기다릴 때의
  안내. 도구 띠 말고는 엔진 컨트롤이고 뗄 때 실행한다.
- Realtime: 눈금자(마디 번호·박·눈금, 누르면 그 시각) → 레인 → 띠 → 고른 효과 행의 그래프를 같은 시간축에 놓는다.
  금빛 세로선이 현재 시각(판정선), 음수 delay로 잘린 구간은 빨간 빗금이다.

  | 레인 안(위에서부터) | 높이 | 내용 |
  | --- | --- | --- |
  | 글 줄 | 14 | 롱노트 헤드 위의 종류와 연타 수·틱 간격 |
  | 노트 | 62 | 노트, 그리드, 판정원. 큰 노트가 높이에 꼭 맞는 배율(`LaneScale`) |
  | 음악 파형 | 20 | 현재 시각 둘레의 음원 파형. 배경소리가 없으면 빈 띠 |

  레인 안이면 높이와 관계없이(파형 포함) 그 시각의 노트를 놓고 고르고 지운다. 마디선은 파형 위까지 긋는다.

  | 효과 행 | 그래프 | 머리의 값 |
  | --- | --- | --- |
  | Timing | BPM·마디 길이·delay 칩 | BPM · 마디 길이 |
  | Scroll speed | Whole 곡선, Separate 금빛 표지 | Whole |
  | Volume | 대상별 곡선 | HitSound |
  | Audio FX | Reverb send·Low-pass·High-pass(쓰는 효과만) | 기본값이 아닌 것 |
  | Hit sounds | 동/캇 소리 바뀜 | 동 · 캇 소리 |
  | Zones | Syncopation·Highlight·Bar lines 세 줄 | 켜진 것이 색으로 보이는 네모 셋 |

- 효과 행의 머리를 누르면(뗄 때) 그 행을 고른다(금빛 표지). 고른 행의 그래프와 목록이 보인다. Inspector는 그 행의 변경을
  고를 때 그 칸을 보인다. 고른 행은 편집 세션에만 남고 처음은 Timing이다. 레인 머리의 이름 줄을 누르면 Inspector가 노트로 돌아간다.
- 띠(레인 아래 12): 모든 효과 행의 변경 위치를 종류 색의 눈금으로 보인다(고른 변경은 금빛, 줄 머리에서 위의 행이 위에).
  눈금을 누르면 그 행을 고르고 그 변경을 고른다(현재 시각은 그대로). 그래프의 점·칩도 같다.

  | 종류 | 색 |
  | --- | --- |
  | Timing | BPM `#1F4C99` · Length `#3F6FA8` · Delay `#B7790B` |
  | Scroll speed | Whole `#1F4C99` · Separate `#B7790B` |
  | Volume | HitSound `#2A93E8` · TickSound `#E39A1E` · Feedback `#7C8DA6` |
  | Audio FX | Reverb `#14A39A` · Low-pass `#E0603A` · High-pass `#7A5AE0` |
  | Hit sounds | 동 `#E0353F` · 캇 `#2380DA` |
  | Zones | Syncopation `#A640E6` · Highlight `#F29A1E` · Bar lines `#1F4C99` |

  색은 `UiTheme::ComposeLooks`의 `kinds`·`zoneColors` 한 곳이고, 목록·띠·타임라인·그래프가 같은 색을 쓴다(`EditorChangeMarks`).
- Realtime 시간축: 현재 시각(ms)이 판정선이고 노트의 컴파일 시각 차이(차트 offset·delay 포함)가 간격이다.
  속도는 Base BPM 고정이며 Whole·Separate 효과를 적용하지 않는다(Preview만 적용). 같은 시간 차이는 같은 화면 거리다.
  노트·롱노트·마디선·그리드·선택·스냅·그래프가 이 축을 함께 쓴다.
- Spacing(레인 머리 −/+, Ctrl+휠): 25·35·50·70·100·140·200·280·400%. 처음 50%. 레인·서클 크기는 그대로이고 시간축
  배율만 바뀐다. 100%는 게임과 같은 간격(Base BPM의 16분음표 = 일반 노트 지름의 85%)이다.
- Realtime 그리드: 현재 마디의 앞 1마디부터 뒤 63마디까지, 마디당 최대 4096개. 틱 색은 약분한 박자 위치의 분모로 정하고
  같은 위치는 더 큰 음표의 색이다(색·굵기는 `TaikoRealtimeView.cpp`).
- 레인 밖 클릭은 노트를 추가·삭제하지 않는다(입력 검사와 그리기가 같은 레인 사각형).
- 구간 선택 표시: 눈금자에 `시작 → 끝 · n notes`, 금빛 가장자리.
- Score: 패턴만 4마디씩 줄을 바꾸는 악보. 박마다 같은 폭이며 BPM·속도 효과와 무관하다. YMP 줄바꿈(`---`)이 있는 마디는
  새 줄에서 시작하고 그 뒤로 다시 4마디씩 채운다. 현재 줄 위로 한 줄을 남기고 현재 시각을 따라간다.
  잘린 위치는 빨갛고 눈금에 붙지 않는다.
- Score의 `---  Line break`(한국어 `줄바꿈`) 버튼: 커서가 있는 마디를 새 줄의 시작으로 만들거나 그 줄바꿈을 지운다.
  이미 있으면 켜진 모양, Undo 한 번, 1마디는 거부(항상 줄의 시작).
- Preview: 현재 시각의 플레이 화면(1280×720)을 그림 크기로 줄여 보인다(`EditorPreviewPane`: 플레이 화면 좌표의 노드를 줄이고
  그림 밖을 잘라 냄). 기어·입력 패널·레인에 Whole 누적 거리, 노트별 Separate 배율, Bar lines 꺼짐을 적용한다.
  지나간 노트는 사라지고 롤 헤드는 판정원에 머물며 자동 연주로 친 쪽 키가 켜진다. 누를 수 없고 편집 표시는 없다.
  BG 파일을 읽지 못하면 BG 없이 그린다(로그에 파일 이름).
- 노트 그림은 선택한 스킨의 InGame PNG(없으면 내장 기본본)에 플레이의 노트 색을 곱한다(`TaikoEditorNoteLook.h`의 `ColorOf`,
  모든 보기 공통). 풍선·뎅뎅의 헤드는 색이 든 PNG 그대로다. 몸통도 같은 표의 색이다: 풍선은 Don 적색, 버즈는 동·캇 색,
  롤·뎅뎅은 금색. 롱노트 헤드에 종류와 요구 연타 수 또는 틱 간격을 적는다.
  틱 간격 표시는 4분음표가 한 박이고 파일의 `TickDivision`은 온음표 분할이다(16 → 1/4박).

### Inspector와 목록

Inspector는 노트나 고른 효과 행 하나를 고친다. Copy·Paste·Delete도 같은 대상에 듣는다.

| 하는 일 | Inspector |
| --- | --- |
| 목록의 행, 띠의 눈금, 그래프의 점·칩을 누름, `+` | 그 변경(효과 행의 칸) |
| 효과 행의 머리를 누름 | 그대로(고른 변경이 있었으면 그 선택은 풀린다) |
| 레인·악보·레인 머리를 누름, Esc, 고른 변경이 없음 | 노트(고른 효과 행과 그 그래프·목록은 그대로) |

- 목록(오른쪽 아래, 머리 20·행 20): 고른 행의 변경을 시각 순서로 보인다(같은 시각은 파일 순서). 행 = 종류 색 막대 4 · 위치 76 ·
  종류 92 · 값. 종류마다 현재 시각에 걸린 행(그 시각까지의 마지막 변경)은 옅은 코발트, 고른 행은 옅은 금빛, 주 행은 진한 금빛,
  잘라 내는 delay는 빨간 글. 변경이 없으면 `—`.
- 행 클릭은 한 행을 고르고 그 시각으로 옮긴다. Ctrl+클릭은 더하기/빼기, Shift+클릭은 주 행부터 시각 순서로 그 사이(옮기지 않음).
  주 행이 Inspector의 칸으로 고치는 행이다. 고르면 목록이 그 행이 보이도록 넘어간다. 목록 위의 휠은 목록을 넘기고 마지막 행에서 멈춘다.
- 목록 머리: 이름, `+`(현재 시각의 Beat 눈금에 초안의 종류, 아니면 행의 첫 종류로 추가하고 고름), Delete(고른 변경을 지움,
  고른 것이 없으면 흐림). `+`의 값은 그 시각에 걸린 값이다(Zone은 반대 상태, Length는 그 마디의 길이로 마디 시작에, Delay는 0).
- Inspector 맨 아래: Revert(주 행의 값을 칸에 다시), Apply(주 행을 칸 내용으로 바꾸고 그 행을 다시 고름, Undo 한 번).
- 칸은 초안이다. Enter나 포커스가 떠날 때 초안에 들어가고 Apply를 눌러야 문서에 들어간다. 효과 행의 칸은 엔진 컨트롤이고
  종류·Area처럼 칸의 구성이 바뀔 때만 다시 만든다(`IComposeChannel::ShowPanel`).
- 위치 칸(마디·박)의 시계 버튼: 현재 시각에서 가장 가까운 Beat 눈금의 마디·박을 칸에 넣는다. Area의 끝 위치 칸에도 있다.
  칸만 바꾸며 Apply를 눌러야 문서에 들어간다.

Inspector가 노트를 고치는 동안(`TaikoEditorNotePanel`, 모드가 `IEditorModeForm`에 칸을 말함):

| 고른 노트 | 보이는 것 |
| --- | --- |
| 없음 | 채보 요약: 노트 수, 종류별 수(없는 종류는 흐림), 길이(타임라인의 끝), BPM 범위 |
| 하나(롱노트는 두 끝이 하나) | 이름과 같은 묶음의 종류 그림, Position · End(마디, 박, 시각 ms), Hits 또는 Tick, Hit sound, Speed · Volume |
| 여럿 | 노트 수, 종류별 수 |

- 종류 그림을 누르면 초안의 종류만 바뀐다. Speed(Scroll · Note)와 Volume(HitSound, 틱 노트는 TickSound)은 그 노트 시각의 값이고 읽기만 한다.
- Hits: `−` 값 `+`, Auto. 빈 칸은 Auto이고 길이로 정하는 수(온음표 하나에 12, 적어도 1)가 흐리게 보인다. `−` `+`와 칸 안의 ↑ ↓는
  1~1024 안에서 하나씩, 수가 없으면 Auto 값에서 시작한다. Auto는 칸을 비운다.
- Tick: `1/` 칸과 틱 수(`× N`, 버즈는 머리를 빼고 셈).
- 시각 ms, Auto 값, 틱 수, Revert · Apply의 켜짐은 입력하는 동안 바로 따라간다. 고친 것이 있을 때만 Revert · Apply가 켜진다.
- Enter는 칸을 초안에 넣고 Apply까지 한다. 다른 칸으로 가면 초안에만 들어간다. Revert는 노트의 값으로 되돌린다.
- 거부된 Apply는 초안을 남기고 상태 줄에 이유를 쓴다. 다른 노트를 고르면 초안은 버려진다.
- 칸은 고른 것의 종류(없음·하나·여럿, 노트의 묶음, 종류별 수의 있음·없음)가 바뀔 때만 다시 만든다.
- Timing: BPM·Length·Delay. 음수 delay는 잘라 내는 구간을 경고한다. 마디 길이는 마디 단위로 적용한다(이월 규칙).
  마디 밖으로 넘친 노트는 초과분을 다음 마디로 이월한다. 마디 밖 BPM·효과가 생기거나 롱노트 시작·끝이 역전·일치하는
  변경은 전체를 거부하고 원본을 보존한다.
- Scroll speed(Whole·Separate), Volume, Audio FX: Area 스위치와 끝 위치·To·Curve를 둔다.
  - Volume 대상: HitSound·TickSound·UserInputFeedback. Music·UI 대상은 검증 오류.
  - Audio FX 버스: Music·HitSound·TickSound·UserInputFeedback.
  - Curve: Linear·Exponential·Harmonic과 YME `[Interpolation]`의 사용자 곡선. `Curves…`가 곡선 편집 창을 연다.
  - 목록 표시: 지점형 효과는 변경값 하나, Area 효과만 `시작값 → 끝값`.
- Zones: Syncopation·Highlight·Bar lines의 On/Off. Syncopation On은 Exclude 칩(1/4·1/8·1/16·1/12·1/24·1/32)과
  직접 입력(4분음표 ÷ n, n은 1~1024, `|`로 구분)을 둔다. 목록에는 `−1/8|1/16`처럼 적는다. Highlight는 언어 파일의 이름으로 적는다.
- Hit sounds: 대상(Taiko는 Don sound·Kat sound, 각각 독립 지시문)과 히트사운드 표의 인덱스. 대상 목록은 모드가 준다.
  모드의 대상에 없는 히트사운드 변경은 목록에 남아 지울 수 있고 다른 수정·저장에서도 보존한다.
- 노트: 선택한 노트 하나의 종류, 시작/끝 마디·박, 연타 수·틱 분할, 히트사운드, Apply·Revert([조작](#조작)).

효과 문법은 [YME](../Formats/Yme.md)가 기준이다.

곡선 편집 창(YME `[Interpolation]`):

- 왼쪽 목록(Linear·Exponential·Harmonic은 읽기 전용), 이름과 식, 식 검사 결과와 멈춘 위치(몇 번째 글자),
  넣기 칩(u·From·To·연산자·괄호·Bezier), 미리보기 그래프(점선은 Linear).
- Apply는 표를 편집 기록 한 번으로 저장한다. 이름을 바꾼 곡선은 쓰던 효과가 따라가고, 지운 곡선을 쓰던 효과는 Linear가 된다.
  Inspector의 칸에는 고른 곡선이 들어간다.
- 창이 열린 동안 Esc는 창만 닫는다.

### Audio·Metadata

Audio 탭:

- 위 줄: Metronome 스위치(캡션까지 줄 전체를 누르면 뒤집힘), 보이는 범위 −/+(현재 시각 기준, 0.25~120초),
  Offset −1/+1 ms와 입력칸(숫자 글은 고정 소수점).
  엔진 컨트롤이고 버튼은 뗄 때 실행한다. 재생·메트로놈·범위(Transport)나 문서, 문구, 화면 폭이 바뀔 때만 값을 다시 보인다.
  스킨이 바뀌면(테마 번호) Audio·Metadata 양식을 새 모양으로 다시 선언한다.
- 음악 파형, 음악 FFT, 예상 히트사운드 FFT 세 영역을 같은 시간축으로 둔다.
- 파형 위 파란 눈금은 4분음표 박(마디 첫 박 강조), 히트사운드 FFT 위 파란 눈금은 예상 타격 위치.
- 세 영역에서 왼쪽 버튼을 끌면 같은 선택 영역을 표시하고 파형 아래에 시작·끝·길이를 소수 셋째 자리 ms로 적는다(내부 정수 us).
  역방향 끌기는 정렬하고 영역 밖은 보이는 범위에 맞춘다. 선택은 문서·dirty·revision·FFT 타일을 바꾸지 않는다.
- 패턴 offset: 양수는 음악의 0ms를 유지한 채 노트·타이밍·효과를 늦춘다. 문서 변경이며 글로벌 옵션 offset과 별개다.
- 메트로놈: 기본 꺼짐, 켜면 재생 때 함께 들린다. 설정은 편집 세션에만 남고 재생 줄과 Audio 탭의 스위치가 함께 쓴다. 토글은 음악을 다시 로드·seek하지 않고
  cue만 바꾼다. 클릭은 FFT 분석에 넣지 않는다. 클릭 WAV 두 개는 내장 Default Skin의 `Editor`에 있다
  ([에디터 메트로놈](Assets.md#에디터-메트로놈)).
- 예상 히트사운드 규칙과 분석 수치는 [오디오 분석](#오디오-분석)에 있다.

Metadata 탭:

| 묶음 | 칸 |
| --- | --- |
| Pattern | Name·Name (romanized), Chart by(제작자 요약 한 줄과 [목록 창](#목록-창) 버튼), Tags(쉼표 구분), JudgeLevel, HP, Base BPM, Offset |
| Files | Music YMM과 Effect file(표시만), BG 미리보기와 x·y |
| Hit sounds | 히트사운드 표(소유 파일은 YME, 사운드 상대 경로도 YME 폴더 기준) |

- 로마자 이름 칸은 파일과 같이 이름 바로 아래이고 비워 둘 수 있다.
- Chart by는 제작자를 대표부터 쉼표로 이은 한 줄이다. 넘치면 `…`로 끝나고, 없으면 `—`다. 제작자가 몇 명이든 아래 칸은
  제자리다. `Edit list`가 목록 창을 연다(열: Name·Romanized).
  - 로마자 이름은 제작자마다 하나이고, 대표를 바꾸거나 이름을 고쳐도 그 사람을 따라간다.
  - 이름이 빈 행은 제작자가 아니다. 이름의 앞뒤 공백은 버린다. 이름이 있는 행이 하나도 없으면 로마자 이름만 있는 첫 행은 남는다.
- JudgeLevel(Accuracy Difficulty)과 HP는 1.00~100.00, JudgeLevel은 0.01 단위.
- YMM은 편집 중인 [곡 폴더](Assets.md#곡-폴더-배치)의 것이고 BG는 그 곡 폴더의 `BG` 기준이다. 진입할 때 복사한 Songs 루트를
  쓰므로 도중에 폴더 설정이 바뀌어도 따라가지 않는다.
- BG 미리보기와 Preview의 BG는 이미지 전체를 원본 비율로 영역 안 가운데에 넣는다(늘리지 않음,
  `Presentation/BackgroundLayout`). 남는 쪽은 바탕색이고 offset은 적용하지 않는다. offset 위치는 플레이 화면에서 확인한다.
  Metadata 미리보기만 그릴 상자가 덮는 화면 픽셀만큼 읽고(`ContainedThumbnail`), Preview의 BG는 원본 크기로 읽는다
  ([그림을 읽는 크기](Assets.md#그림을-읽는-크기)). 미리보기는 창이 커져 더 큰 단계가 필요하면
  다시 읽고, 앞 단계 그림은 놓지 않는다(경로마다 단계 수만큼).
- 칸과 버튼은 엔진 컨트롤이다. 모드가 목록만 말하고 에디터가 만든다(`IEditorModeForm`). 문서·배치·문구가 바뀔 때만
  값을 다시 보이고, 히트사운드 줄 수나 화면 폭이 바뀌거나 양식이 새로 만들어지면 양식을 다시 선언한다.
  버튼(Edit list·히트사운드 표)은 뗄 때 실행한다. 여러 줄인 히트사운드 표만 Windows 글 편집 창이다.
- 확정한 글이나 목록이 값을 바꾸지 않으면 기록하지 않는다(Undo 없음).

### 새 난이도

에디터 곡 선택의 [New Difficulty](EditorSongSelect.md#새-난이도-생성)는 파일 없이 Metadata 탭의 만들기 전 상태로 들어온다.

- 초안: Taiko, 120 BPM, offset 0ms, 4/4. 노트·타이밍 명령·YME 효과는 비어 있다.
- 메뉴 줄에 `New`, 저장 버튼은 Create, Compose·Audio 탭은 Create 전까지 잠긴다.
- Create는 고른 곡의 곡 폴더에 YMP/YME를 처음 쓰고(이름·폴더 검사, 기존 폴더는 덮어쓰지 않음, HP·JudgeLevel 등 형식 검사)
  쓴 파일을 이어서 연다. Create 전에 적은 히트사운드 표도 새 YME에 저장한다.
- 거부되면 이유를 상태 문구에 두고 입력한 값은 그대로다. Create 전에 나가면 파일을 만들지 않는다.
- 새 곡(YMM) 만들기는 없다.

### 입력칸과 대화상자

- 입력칸은 엔진 입력칸이다(`UiTheme`·`UiKit`, IME·선택·복사는 엔진 입력칸 계약, Unicode). 에디터의 입력칸 노드는 모두
  `Editor.Fields` 노드 하나 아래에 있고, 필드 키(이름·위치)마다 노드를 다시 쓰며 그 빌드에 선언되지 않은 칸은 숨긴다.
  칸은 흰 상자 전체를 덮어 상자 안 어디를 눌러도 키보드 포커스를 받는다(에디터의 키보드 라우터, 글은 안쪽으로 들어감).
  Enter나 다른 곳을 누르면 확정, Esc는 문서 값으로 되돌린다.
  입력 중인 칸이 숨거나(빌드가 선언하지 않음) 없어져도 칸을 떠난 것이라 다음 Update에 확정한다.
  확정이 거부되면(형식·범위) 상태 문구에 이유를 두고 입력한 글을 남긴다. 입력한 값의 해석 실패는 예외가 아니라 값으로 알린다.
- 입력칸에 포커스가 있으면 에디터 단축키(Space·Delete·도구 키·Z/X·←/→)는 동작하지 않는다.
- 여러 줄인 히트사운드 표만 Windows 글 편집 창을 쓴다.
- 확인과 실패는 공용 경고 대화상자([경고·오류](../Design/UI.md#경고오류))다. 저장 안 한 변경이 있을 때 Back·Esc는
  `Discard`·`Cancel`·`Save`를 묻고, Save가 실패하면 에디터에 남는다. 저장 실패와 채보 형식이 아닌 클립보드의
  `Paste failed`도 같은 대화상자다.

#### 목록 창

여러 줄인 값을 행마다 고치는 공용 창이다(`UiListDialog`, 평평한 모달). 모드가 열·행·적용 함수를 `IEditorContext::EditList`로
넘기면 그 Update 끝에 열린다.

- 행마다 입력칸과 ✕, 대표가 있는 목록은 ★가 있다. 첫 행의 ★는 금빛(대표)이고, 다른 행의 ★를 누르면 그 행이 첫 행이 된다.
- ✕는 글이 있든 없든 그 행을 지운다. 하나 남은 행은 지우지 않고 비운다.
- Add는 끝에 빈 행을 더하고 그 칸에 키보드 포커스를 준다. 목록은 6행 높이에서 스크롤한다.
- Apply에 적용 함수가 거부하면 이유를 창에 보이고 열린 채로 둔다. 받아들이면 편집 한 번(Undo 한 번)이다.
- Cancel·✕ 단추·Esc(입력 중에도)는 고친 것을 버린다. Enter는 입력 중이면 입력을 끝내고, 아니면 Apply다.
- 칸보다 긴 글(1000자)은 잘려 보이고, 고치지 않으면 원래 글 그대로 넘긴다.
- 열린 동안 에디터는 키·휠·누르기를 받지 않는다.

## 찾기·바꾸기

Edit 메뉴의 `Find / Replace`(Ctrl+F)가 가운데 창을 연다. 찾기 레인과 바꾸기 레인은 창을 열 때의 Beat 눈금으로
1~4마디(−/+) 길이다. 한 마디는 온음표 하나(4/4)이고 칸은 Beat 눈금 한 칸이다. 처음 구간은 한 박(4분음표)이다.

- 레인 칸을 누르면 지금 고른 짧은 노트 도구(W 동/캇, E 큰 동/큰 캇/보라)의 노트를 놓고 우클릭은 지운다.
  롱노트 계열은 패턴에 넣지 않는다.
- 금빛 두 막대(레인 위아래로 튀어나온 부분을 끌기)가 패턴 구간이다. 구간은 노트 앞뒤 공백을 포함하고 양 끝도 구간이다.
- 일치: 채보의 같은 길이 구간이 패턴의 노트(종류·위치)만 정확히 가지고 다른 노트가 없어야 한다. 구간에 롱노트가 걸치면
  일치하지 않는다. 예: 1/2로 `_ d d _`를 그리면 `dddd k`나 `k d d`(앞에 캇)는 찾지 않는다.
- 범위: 창을 열 때 Q로 고른 구간이 있으면 그 안에 구간 전체가 들어간 것만, 없으면 채보 전체. 앞에서부터 찾고,
  앞 일치와 노트를 나누는 일치는 건너뛴다(공백만 나누는 것은 허용).
- ◀/▶는 일치한 노트를 선택하고 첫 노트로 이동한다. `Replace`는 지금 일치 하나를, `Replace all`은 모두를 Undo 한 번으로 바꾼다.
  바꾸기 패턴은 찾은 구간의 시작에 같은 위치로 놓고, 놓은 노트가 기존 노트(롱노트는 통째로)에 겹치면 대체한다.
  롱노트의 끝과 같은 시각의 일반 노트가 새로 생기면 바꾸지 않고 상태 줄에 마디와 박자를 보인다.
- Esc나 ✕가 창을 닫는다. 패턴은 다시 열 때 남아 있다.

소유: 창은 `EditorFindDialog`, 일치·바꾼 패턴 계산은 화면과 분리된 `EditorFindReplace`.

## 선택·복사·붙여넣기·편집 기록

선택:

- Q 선택 도구로 Score/Realtime의 박자 구간을 끈다. 구간의 빈 앞뒤 간격도 보관한다. 롱노트가 걸치면 시작·끝을 함께 고른다.
  다중 선택은 노트 종류를 하나로 바꾸지 않는다.
- 구간의 금빛 가장자리를 끌면 그 끝만 옮기고 옮긴 구간으로 노트를 다시 고른다. 가장자리 위에 노트가 있으면 노트 클릭이 먼저이므로
  레인 위아래로 튀어나온 부분을 잡는다.
- Alt+클릭은 노트를 하나씩 선택에 더하거나 뺀다(롱노트는 시작·끝 함께). 고른 노트가 하나면 Inspector가 그 노트를 보인다.
- 목록의 선택은 [Inspector와 목록](#inspector와-목록)과 같다.

복사·붙여넣기:

- Ctrl+C는 노트 선택 또는 Inspector가 고치는 효과 행의 선택을 복사한다. 다른 종류의 목록으로는 붙여넣지 않는다.
- Ctrl+V는 실제로 겹치는 항목만 교체하고 복사본의 빈 구간에 있는 기존 노트는 보존한다.
  Ctrl+Shift+V(공백 포함 붙여넣기)는 복사 구간 전체를 지운 뒤 붙여넣는다.
- 붙여넣은 결과에 롱노트의 끝과 같은 시각의 일반 노트가 새로 생기면 전체를 거절하고 `Paste failed` 대화상자에 마디와 박자를
  보인다. 모드가 `IEditorMode::FindRefusedNote`로 판단한다.
- 목적지는 현재 시각에서 가장 가까운 Beat 눈금이다. 묶음 전체가 Undo 한 번이다. 겹친 롱노트·Area 효과는 통째로 교체한다.
- 간격은 유리수 박자(`MusicalTimeline::WholeNotesBetween`/`AddWholeNotes`)로 보관한다. 복사한 뒤 원본 타이밍을 고쳐도
  상대 박자 간격은 유지하며 BPM·delay는 마지막 us 변환에만 쓴다.
- 마디 길이 변경은 마디 시작에만 붙여넣을 수 있다. 형식 검증에 실패하면 문서와 기록을 그대로 두고 오류로 알린다.
  클립보드가 채보 형식이 아니면 `Paste failed` 대화상자다.

삭제·기록:

- Delete는 Inspector가 고치는 대상의 선택(Inspector가 노트를 고치는 동안은 노트)을 묶어서 지운다.
- Undo/Redo는 노트·BPM·마디 길이·효과·메타데이터의 최근 32동작이다. 선택·재생·스크롤은 기록하지 않는다.
  Undo 뒤의 새 편집은 Redo 분기를 버리고, 저장 시점으로 돌아오면 Dirty가 풀린다.
- 첫 저장이 자동으로 정한 YME 참조도 기록에 넣으므로 메타데이터 Undo/Redo로 사라지지 않는다.

저장(File → Save, 아래 줄 Save, Ctrl+S는 같은 Workspace 명령):

- YMP와 `Effect file`이 가리키는 YME를 쓴다. `Effect file`이 비어 있으면 같은 이름의 YME를 만들고 YMP에 참조를 적는다.
- 쓰기 전에 파싱 왕복 검증을 하고, YMP·YME·각 `.editor.tmp`·`.editor.bak` 여섯 경로가 모두 다른지 검사한다
  (대소문자·상대 경로 정규화·hardlink 별칭 포함, YMP와 YME가 같은 파일인 경우 포함). 통과 전에는 폴더 생성이나 파일 변경이 없다.
- 실패하면 이번 저장이 만든 임시 파일을 지우고 원본 복구를 시도한다. 문서와 기록은 그대로여서 다시 저장할 수 있다.
- 저장 전부터 있던 복구 파일은 보존하고 저장을 거부한다. 강제 종료나 복구 실패로 복구 파일이 남았으면 원본을 확인한 뒤
  직접 지운다.

## 조작

| 키·조작 | 동작 |
| --- | --- |
| Alt+F, F10 / Alt+E | File / Edit 메뉴(열린 메뉴면 닫음). 첫 항목을 가리키고 열린다. ↑/↓로 고르고 Enter로 실행 |
| Ctrl+S | 저장(새 난이도는 Create) |
| Ctrl+Z / Ctrl+Y, Ctrl+Shift+Z | Undo / Redo |
| Ctrl+C / Ctrl+V / Ctrl+Shift+V | 복사 / 붙여넣기 / 공백 포함 붙여넣기 |
| Ctrl+F | 찾기·바꾸기 |
| Delete | 선택 삭제 |
| Q | 선택 도구(진입 시 활성). 미완성 롱노트 배치를 취소한다 |
| W·E·R·T·Y·U | 노트 도구 묶음 |
| Space | 재생/일시정지(모든 탭). Ctrl/Alt 조합과 열린 메뉴에서는 동작하지 않는다 |
| Z / X | 첫 노트 / 마지막 노트로 이동(아래) |
| ←/→ | 1ms 이동 |
| 휠 | Score·Realtime·Audio에서 Beat 한 눈금씩 이동. 효과 목록 위에서는 목록 넘기기 |
| Ctrl+휠 | Realtime Spacing |
| Esc | 메뉴·창 닫기 → 선택·배치 취소 → Inspector를 노트로 → Back 순으로 하나만 |

메뉴:

- File: Save, 현재 YMM·YMP·YME 각각의 폴더 열기. Edit: Undo·Redo·Copy·Paste·공백 포함 붙여넣기·Find / Replace.
- 에디터 Canvas의 엔진 팝업 메뉴다(Windows 네이티브 메뉴가 아님). 항목 오른쪽 끝에 단축키를 보인다.
- 메뉴가 열린 동안 뒤쪽 입력(키·누르기·휠)을 막는다. 바깥 누르기(왼쪽·오른쪽)나 Esc는 메뉴만 닫는다.
- 열린 메뉴에서 ←/→로 다른 메뉴로 옮기지 않는다. Esc로 닫고 Alt+F / Alt+E로 연다. ↑는 첫 항목에서 멈춘다.
- 다른 메뉴가 열린 채 Ctrl 단축키를 누르면 메뉴를 닫고 그 단축키를 실행한다.

노트 도구:

W 동/캇, E 큰 동/큰 캇/보라, R 롤/큰 롤, T 틱롤/큰 틱롤, Y 풍선/뎅뎅, U 동 버즈/캇 버즈.

- 선택된 버튼이나 키를 다시 누르면 묶음 안의 다음 변형으로 순환한다. 다른 묶음에서 돌아오면 이전 변형을 기억한다.
  버튼 아래 점이 현재 변형이다. 우클릭을 떼면 그 묶음의 변형 목록(엔진 팝업 메뉴, 현재 도구에 체크)을 연다. 목록이 열린
  동안 에디터 키·누름은 목록의 것이고, Esc·밖 누름·탭이나 Inspector 대상 바꿈이 닫는다.

노트 놓기·지우기(Score·Realtime 레인):

- 좌클릭으로 추가, 노트 우클릭으로 삭제. 롱노트는 두 번 클릭한다. 도구를 바꾸거나 Esc를 누르면 미완성 배치를 취소한다.
- 새 노트의 구간(롱노트는 시작~끝)과 하나라도 겹치는 기존 노트를 모두 지우고 새 노트로 대체한다(Taiko는 레인 하나).
  롱노트는 머리·몸통·끝 어디가 겹쳐도 통째로 대체한다(보기에서 빠진 겹친 롱노트 포함). 지운 노트와 새 노트는 Undo 한 번이다.
- 같은 위치에 같은 종류의 일반 노트를 다시 놓으면 기존 노트(ID·히트사운드 옵션)를 그대로 둔다.
- 놓은 노트(그대로 둔 노트 포함, 롱노트는 두 번째 클릭 뒤)를 고른다. Inspector가 바로 그 노트를 보인다.
- 두 번째 끝점 검증이 실패하면 문서를 보존하고 미완성 시작점을 유지한다.

노트 고르기·고치기(Q):

- 노트 헤드·끝점·몸통을 누르면 그 노트를 고르고 Inspector가 그 값을 보인다([Inspector와 목록](#inspector와-목록)).
  끝점을 눌러도 같은 시작 노트를 고친다. 마디 번호는 1부터, 박은 YMP와 같은 온음표 기준 N/D, 컴파일된 ms는 읽기 전용이다.
- 종류는 같은 도구 묶음 안에서만 바꾼다(큰 캇 → 큰 동/보라). 롱노트의 끝점 연결 ID는 유지한다.
- 거부(원본·revision 보존): 다른 묶음으로 바꾸는 초안, 범위 밖 위치, 시작·끝 역전이나 일치, 다른 노트와의 금지된 겹침
  (롱노트끼리는 끝=시작도 겹침, 롱노트의 끝과 같은 시각의 일반 노트도 거부,
  [GAME-06](../Design/Decisions.md#game-06-한-레인의-롱노트-겹침)). 채보에 이미 있던 그런 노트는 자리를 옮기지 않는 편집을 막지 않는다.
- 노트 더블클릭(Windows 더블클릭 간격 안에 같은 자리)은 그 노트의 시각으로 이동한다. 끝점은 끝 시각, 몸통은 시작 시각.
- 빈 그리드 클릭은 선택을 푼다. Score에서는 누른 시각으로 이동하고 Realtime에서는 현재 시각을 유지한다.

Beat 눈금:

- 온음표를 나눈다(YMP 위치와 같은 단위). 1/4는 4분음표, 1/16은 16분음표, 1/3은 2분음표 셋잇단, 기본 1/16.
  슬라이더는 1/1~1/16, 입력칸은 1/17~1/1024.
- 눈금은 마디마다 마디선에서 다시 시작한다. 한 칸은 그 자리 BPM의 그 음표 길이이고, 길이가 칸의 배수가 아닌 마디는
  마지막 칸이 짧다. 그리기·스냅·휠 이동·붙여넣기 목적지·시계 버튼·왼쪽 위 위치 표시가 같은 눈금을 쓴다.
- 왼쪽 위 위치 표시는 지금 시각에서 가장 가까운 눈금의 `마디 · 분수`다. 분수는 마디 안 온음표 분수를 약분해 쓴다(2/16 → 1/8).
- Score의 굵은 박자선은 4분음표 자리다.
- YMP에 저장하는 노트 위치의 분수는 온음표 기준 그대로다.

재생과 이동:

- Space는 현재 시각부터 음악과 예상 히트사운드를 재생한다. 재생 중 seek는 재생 상태를 유지한다.
- 재생 끝은 음원 끝과 마지막 노트 테일 중 늦은 쪽이다. 배경소리가 없는 곡은 예상 히트사운드만 재생하고,
  마지막 노트(테일)가 있는 마디의 다음 마디 시작이 끝이다. 끝이거나 끝을 지난 시각의 Space는 아무것도 하지 않는다.
- 배경소리 파일이 열리거나 디코드·재생되지 않으면 배경소리가 없는 곡과 같다: 히트사운드만 재생하고 끝·X·타임라인도 위의
  규칙을 따른다. 상태 줄에 이유를 한 번 보인다. 파일 목록이 바뀌면 다시 읽는다.
- Z: 첫 노트 → 이어서 누르면 0ms → 다시 첫 노트. X: 마지막 노트(롱노트 테일 포함) → 음원 끝(배경소리가 없으면 위의 끝)
  → 다시 마지막 노트. Z/X를 바꿔 누르거나 다른 seek·Space를 쓰면 순서가 처음으로 돌아간다.
- 음원 끝은 분석 결과에서 읽는다. 분석이 준비되지 않았으면 현재 시각을 유지하고 상태 문구를 보이며, 끝난 뒤 X를 다시 누르면 된다.
- 재생 속도(재생 줄 −/+): 0.25~2.00x, 0.05씩(Shift는 0.25씩), 값을 누르면 1.00x, 1.00x가 아니면 금빛 밑줄.
  모든 탭 공통, 새 세션은 1.00x, Option.ini/YMP에 저장하지 않는다. Pause·seek 뒤에도 유지한다.
  음악·히트사운드·메트로놈·재생 커서에 같은 배속을 쓴다. Voice pitch로 바꾸므로 음높이도 함께 변한다(time-stretch 없음).
  분석 파형/FFT의 시간축은 바뀌지 않는다.
- 타임라인(재생 줄, 모든 탭 공통): 트랙 클릭이나 손잡이 끌기로 현재 시각을 ms 단위로 바꾼다. 범위는 음원 전체 길이와
  노트 시각(음수 포함)을 덮는다. 배경소리가 없으면 마지막 노트 마디의 다음 마디 시작까지다.
  트랙 위에 모든 효과 행의 변경 위치를 종류 색의 눈금으로, 아래에 Highlight가 켜진 구간을 호박색 띠로 보인다(누를 수 없음).
- 슬라이더 끝을 지난 곳도 휠·좌우키·눈금자·직접 입력으로 갈 수 있고 그리드가 보이며 노트를 놓을 수 있다.
  요구 사항은 "마지막 노트의 마디 뒤로 적어도 4마디 보장"이고, 지금 구현은 마디 탐색 한계까지 열려 있다.
- 직접 입력·좌우키·슬라이더·선택 도구의 이동은 같은 `Seek` 검증을 쓴다. 리듬 clock의 정수 us나 마디 탐색 범위를 벗어나면
  이전 시각을 보존한다.
- 글로벌 오프셋(진입 때 고른 값, ms)은 플레이와 같은 `MusicalTimeline`의 실행용 시간에 적용한다. 노트·틱·마디선·효과 표시·
  히트사운드 예측이 같은 좌표를 쓰고, 저장 원본과 Dirty는 바꾸지 않는다.
- YME의 볼륨·DSP 효과 미리 듣기는 없다.

## 내부 구조와 검증 경계

### 모드와 파일 형식의 교체 경계

```text
EditorScene                     조립 흐름만
  EditorWorkspace               문서·모드·worker 연결·재생 객체를 단독 소유, 공통 편집 상태
    EditorRevisions             바뀐 부분(EditorChange)마다 번호. 변경 함수가 자기 부분만 올림
    IEditorMode                 도구/배치/그리기/좌표/히트사운드 정책
      Modes/Taiko/TaikoEditorMode
        TaikoComposeView        Compose 보기마다 그리기·좌표→위치(Realtime/Score)
        TaikoPreviewView        Preview 그림(플레이 화면 좌표, 누름 없음)
    IEditorDocument             공통 편집용 데이터와 파일 형식별 수정/저장
      ChartEditor               현재 YMP/YME 구현(YOUMU.Chart/Editing)
    EditorAnalysisController    IEditorAudioSource의 파일/marker 비동기 분석, marker 캐시
    EditorPlayback              에디터 전용 Voice/Clip, DSP 기준 재생/seek/정지
    EditorMetronome             박자 눈금과 클릭 cue 캐시
  EditorView                    화면 구성, 탭 배열, 포인터 라우터 하나(경고 열림 때 휠 포함)
    EditorSurface               함께 다시 그리는 그림 하나(노드 하나): 그림, 누름 영역, 그림 lease, 글 캐시. 모드에 주는 그리기 계약의 구현
    EditorStage                 한 빌드의 그림(EditorVisual)과 누름 영역. 나중에 더한 영역이 위
    EditorShell                 메뉴 줄·재생 줄·아래 줄(Back·상태 문구·Save)·저장 띠(EditorSavedBand, 저장 수가 늘면 보임). 부분마다 자기 번호가 바뀔 때만 노드를 고침
      EditorMenuBar             File·Edit 버튼과 엔진 팝업 메뉴, 화면 탭, 문서 이름. 고른 의도와 탭만 돌려줌, 문서·모드·Scene을 모름
      EditorTransport           재생 줄: 보기 탭·재생·이동·시각·속도·Metronome·타임라인·길이
    EditorShellView             셸 버튼의 명령(EditorShellCommands)·배속 걸음·박자 분할 슬라이더
    EditorCurvesDialog / EditorFindDialog
    EditorListWindow            목록 창(UiListDialog)을 모드의 요청(EditorListRequest)으로 열고 답을 넘김
    IEditorTab                  탭 본문의 그리기·입력 계약(Submodules/Tabs)
      EditorFormTab             자기 양식(EditorForm)을 가진 탭: 액션·포커스 확정·컨트롤 위 누름·현재 탭일 때만 보임
        EditorComposeTab        Tools 양식, 줄 머리 양식, Inspector 양식(효과 행이나 모드의 노트 칸)과 그 위의 모드 그림,
                                그림 넷(도구 띠·시간축이나 악보·목록·Preview).
                                그림마다 EditorSurface와 자기 번호. 도구 변형 메뉴(엔진 팝업)
          EditorComposeChannels 시간축 그림(눈금자·그래프·파형·잘린 구간·구간 선택)
          EditorLaneHead        레인 머리(노트 수, Spacing)
          EditorPreviewPane     플레이 화면 1280×720을 줄여 잘라 내는 노드 자리와 그 그림
          IComposeChannel       효과 행마다 머리·그래프·목록·Inspector 양식(Tabs/Channels)
        EditorAudioTab          파형·스펙트럼(EditorAudioSelection)과 도구 줄 양식(EditorAudioControls, 자기 번호일 때만)
        EditorMetadataTab       모드의 Metadata 그림(빌드마다)과 양식(EditorForm + EditorModeForm, 자기 번호일 때만)
    EditorTextFields            키별 엔진 입력칸 노드(빌드마다 선언)
    EditorForm                  엔진 컨트롤 묶음(글·칸·버튼·스위치·선택)과 명령. 다시 쓰는 패널이 씀
    EditorFieldEdit             두 입력칸 소유자가 함께 쓰는 칸 규칙(확정·거부·Esc·포커스 중 문서 값 대기·숨김도 떠남)
    IEditorModeDrawing          모드에 주는 Box/Text/Image/Region 그리기 계약(빌드마다). 도구 띠는 이것만 받고
                                변형 목록은 ToolMenuAt·ChooseToolVariant로 말한다
    IEditorModeForm             모드가 칸·버튼 목록만 말하는 양식 계약(Metadata, 노트 Inspector).
                                EditorModeForm이 EditorForm으로 만든다. 입력 중 알림·Enter·↑↓·흐린 값도 이것으로
  EditorInput                   공통 입력 연결, 남은 키·휠·포인터를 현재 탭에 전달
```

- 변경 함수는 자기 부분의 번호(`EditorChange`: 문서·시각·선택·배치·초안·악보·재생·상태·모드·타임라인 범위·패널 목록)만
  올리고 다시 그리기를 요청한다. 모드의 `RequestRebuild`는 모든 부분을 올린다.
  화면은 아직 요청이 있으면 전체를 한 번에 다시 만든다. 초안 편집(`EditTimingForm`·`EditEffectForm`)은 `Forms`만 올린다.
- 새 탭은 `IEditorTab`을 구현하고 `EditorTab`과 View의 탭 배열에 한 칸을 더한다(`EditorTabBase`·`EditorTabDrawing`).
- 모드는 `IEditorContext`로 읽기 전용 문서·악보 설정을 받고 Replace/AddNote/DeleteNote/Seek 같은 명령만 넘긴다.
  다른 모드·진입 요청·분석 worker·공통 탭 내부를 참조하지 않고 Scene 전환을 부르지 않는다.
- 거절한 명령(겹치는 노트, 범위 밖 시각, 아직 모르는 음악 길이)은 `EditError` 값을 돌려주고 아무것도 바꾸지 않는다.
  View가 그 값으로 상태 문구나 알림을 고른다. 예외는 입출력 실패 같은 실제 오류에만 쓴다.
- `EditorModeFactory`가 진입 요청의 `mode`로 모드를 만든다. 등록된 모드는 Taiko 하나다. 빈 ID·미지원 ID와,
  Taiko로 열었는데 다른 모드가 적힌 문서는 오류다. 에디터 안에서 모드를 바꾸는 UI는 없다.

Taiko 모드(`Client/EditorScene/Submodules/Modes/Taiko/`)가 도구·배치·노트 모양·세 보기·스냅·YMP 메타데이터 편집·오디오 파일 해석을
소유한다.

- 플레이와 공유하는 옵션 해석·기본 사운드 ID·예상 cue 생성은 `YOUMU.Modes/Taiko/Submodules/`, 문구는
  `Client/Texts/EditorScene/Taiko/`에 있다. 공통 화면에는 Taiko 노트 enum·도구 개수·묶음을 넣지 않는다.
- `TaikoPlayableNotes`가 revision마다 한 번 플레이와 같은 짝 규칙(`PlayableInSourceOrder`)을 채보 전체에 적용한다.
  겹쳐서 플레이가 지우는 롱노트는 앞 롱노트가 화면 밖이어도 그리지 않는다. 그 줄은 문서와 저장 파일에 남는다(GAME-06).

새 모드 추가:

- `Modes/<Mode>/`에 `IEditorMode` 구현과 문구 표를 만들고 factory에 잇는다. 도구 개수·그리기 모양·방향은 모드가 정하고
  `DrawChart`가 만든 좌표를 그 모드의 `EditScore`가 해석한다.
- Metadata는 `DrawMetadata`(읽기만 하는 그림)와 `ShowMetadata`(양식의 칸·버튼)다. 모드는 엔진 노드·UiKit을 모른다.
- `OpenDocument`는 파일 형식에 맞는 `IEditorDocument`를 돌려준다. 새 난이도를 지원하면 `NewDocument`(파일 없는 초안)와
  `CreateDocument`(파일을 쓰고 그 파일을 여는 요청 반환)를 구현한다. 기본 구현은 둘 다 거부한다.
- `AudioFiles`의 `Music` 키는 음악 파형/FFT용이고 나머지 키는 `AudioMarker.sound`와 대응하는 히트사운드다.
  Taiko cue ID는 플레이와 같고 사용자 표의 사운드는 `Chart.HitSound.<index>`다. 메타데이터 화면과 오디오 파일 해석은
  모드 소유이므로 YMM 경로를 강제하지 않는다.

새 파일 형식 추가:

- `IEditorDocument`의 Pattern/Effects/Notes/Timeline은 편집용 공통 표현이다. "공통 표현으로 바꾼 뒤 YMP로 저장"하는 계약이 아니다.
  adapter가 원본의 추가 필드·지시문을 보관하고 수정·검증·롱노트 연결·저장을 그 형식의 규칙으로 구현한다.
- `FindNote`의 끝점 해석, `UpdateNote`, 구간 조회(`NotesInTimeRange` 등), 부분 수정 명령, 표시 값(`EffectValueAt`·`CurveValueAt`)은
  필수 구현이다. 전체 노트를 돌려주는 기본 구현은 없다.
- 미구현: BMS 파싱·저장, 7키/스크래치 배치와 도구. BMS에는 모드·문서 adapter 외에 YMM/YMP 중심인 곡 카탈로그의 검색·진입
  연결도 필요하다.

### 공통 처리와 검증

#### 문서(`YOUMU.Chart/Editing/ChartEditor`)

엔진과 무관한 편집 상태와 YMP/YME 저장을 소유한다.

- 노트 위치·마디 길이는 Rational이다(BPM이 바뀌어도 원본 키는 그대로). 부동소수점은 렌더링·마우스 스냅 경계에서만 쓴다.
- `sourceOrder`는 편집 중 안정적인 노트 ID다(배열 인덱스가 아님). 삭제한 ID는 다시 쓰지 않는다.
- 롱노트는 플레이와 같은 짝 규칙(`ResolveLongNotes`, GAME-06)을 쓴다. 플레이가 지우는 겹친 롱노트도 자기 끝과 짝지어 두어
  선택·삭제·구간 조회가 통째로 다룬다.
- 모든 변경은 후보 문서를 검증한 뒤 성공한 것만 교체한다. 실패하면 문서·revision·dirty·캐시를 보존한다.
- 조회가 준 노트 포인터는 다음 편집(revision)까지만 빌린다.
- `NotesInTimeRange`는 (시간, ID) 순으로 채우며 양 끝이 화면 밖이어도 몸통이 보이는 롱노트를 포함한다.
- 표시 값은 예외를 던지지 않는다. YME 곡선이 로드 검증 표본(129점) 사이에서 값을 내지 못하면 그 곡선의 마지막 정상값,
  없으면 `From`을 돌려주고 첫 실패를 `AutomationError`(`경로:행 [대상] 오류`)에 남긴다(`AutomationFallback`, revision이 바뀌면 비움).
  Workspace는 상태 문구에 한 번만 보인다. 노트에 저장하는 Separate 배율은 표시 값이 아니므로 값이 없으면 그 편집을 거부한다.

#### 오디오 분석

`YOUMU.Editor/Audio/EditorAudioAnalysis`가 PCM의 FFT·파형만 계산한다(엔진을 참조하지 않음).
`EditorAnalysisController`가 엔진 `TryDecodeAudioPcm`을 주입한다.

| 항목 | 값 |
| --- | --- |
| 개요 분석 | 10ms 간격, 2048점 Hann FFT, 96개 로그 대역 |
| 주파수 범위 | 20Hz ~ 20kHz(파일의 Nyquist 이하) |
| 레벨 | −90~0dBFS, 타일은 0~255의 8비트, 화면은 16단계 색 |
| 다채널 | 채널별 FFT 전력 평균(위상 상쇄로 사라지지 않음) |
| 파형 | 픽셀마다 원본 PCM의 정확한 min/max |
| 스펙트로그램 타일 | 128열, 화면 실제 픽셀에 맞춘 STFT를 비동기 계산. 창은 확대할수록 짧아진다(32~2048점) |
| 타일 캐시 | `EditorSpectrumCache` 32MiB, 넘으면 가장 오래 안 보인 타일부터 버림 |

- 저음 대역의 창은 그 주파수 4주기보다 짧아지지 않는다. 그래서 수백 Hz 이하는 확대해도 1ms 단위로 보이지 않는다.
  창 길이 규칙의 나머지는 `EditorAudioAnalysis`에 있다.
- 줌을 줄여도 짧은 타격을 놓치지 않게 시간/주파수 구간의 최대 강도를 쓴다. 겹치는 히트사운드도 구간별 최대 강도이며
  실제 믹스의 FFT가 아니다.
- 캐시 무효화: 분석한 파일이 바뀌면 전부, 예상 타격이 바뀌면 히트사운드 타일만. 줌·화면 크기·주파수 범위가 바뀌면 다시 계산한다.
- 재생과 분석은 같은 디코더·원본 sample rate·샘플 0을 쓴다([엔진 오디오](../../Dependencies/PhantomCore/Docs/AudioPlayback.md#공통-pcm-시간축)).
- 분석 대상은 편집 중인 곡 폴더 `Music`의 YMM이 가리키는 음원이다. 음원이 없으면 히트사운드만 분석한다.
- 열 수 없는 파일(없음·잠김·권한 없음)은 예외가 아니라 `<id>: <이유>; ` 문구로 분석 오류에 모인다. 데이터가 깨진 파일은 예외다.
- 분석과 타일은 worker 스레드 하나(`AudioAnalysisWorker`, `YOUMUGame` 소유, Scene은 비소유 참조)에서 돈다. worker는 Scene·renderer에
  접근하지 않는다. Scene 종료·탭 이동·줌은 필요 없어진 작업을 취소할 뿐 UI 스레드에서 완료를 기다리지 않는다.
- 노트·BPM 편집은 음원을 다시 읽지 않는다. 파일 경로나 히트사운드 표가 바뀌어 실제 파일 목록이 달라질 때만 다시 분석한다.

예상 히트사운드(분석 marker와 재생 cue 공통):

- 노트 시작과 TickRoll/Buzz 틱을 컴파일 시각에 둔다. 틱은 모두 정확히 친 경우이고, 동·캇 자유인 TickRoll은 동 기준이다.
  헤드 기준 틱 간격에 정확히 맞는 테일도 플레이처럼 마지막 틱이다.
- 자유 롤 연타와 풍선 파열 시각은 만들지 않는다(편집 단계에서 정해지지 않음).
- Purple은 같은 시각의 Don·Kat 두 cue다. 노트에 명시한 사운드가 시각별 동·캇 변경보다 우선한다.
- `Action = Kat`, `TickDivision = 64` 같은 옵션의 공백·대소문자는 플레이와 같은 규칙으로 읽는다.

#### 재생(`EditorPlayback`)

- 모드가 준 파일·예상 cue만 쓰며 문서·화면·노트 규칙을 모른다. 음악은 [음악 불러오기](Gameplay/Audio.md#음악-불러오기)
  옵션의 방식으로 한 번 연다.
- 일시정지·seek는 음악 Voice를 paused로 유지하고 히트사운드만 멈춘다. 탐색 준비를 UI 스레드에서 기다리지 않는다.
- 음수 편집 시각에서는 음악이 타임라인 0ms에 시작한다. UI가 멈춰 지나간 cue를 몰아서 재생하지 않는다.
- 배속 변경은 seek·reload 없이 적용한다. 아직 안 울린 타격은 다시 예약하고 울린 타격은 반복하지 않는다
  ([시계 구분](Gameplay/Rules.md#한-개의-타이머)).
- 메트로놈(`EditorMetronome`)은 BPM·마디 길이·offset·글로벌 offset·delay를 같은 `MusicalTimeline`으로 컴파일한 눈금을 쓴다.
  별도 clock이나 프레임별 템포 적분은 없다.

#### 검증

| 대상 | 테스트 |
| --- | --- |
| 실제 차트로 숨은 에디터 렌더링 | `--smoke-editor` |
| 마디 이월, YMP/YME 저장 왕복, 보간, Whole 누적 거리의 플레이 일치, 동·캇 변경 경계 | `Tests/Rhythm`의 `ChartEditorTests` |
| FFT의 Hz/dBFS(반대 위상 스테레오 1kHz)·무음, 실제 MP3 분석 | `EditorAudioAnalysisTests`, `EditorAudioAnalysisIntegrationTests` |
| Audio 탭 draw packet, 타임라인 범위·슬라이더, 탭별 숨김, 언어 전환 | `EditorAudioViewTests` |
| Taiko 도구·배치·스냅, 편집 패널, Score·Preview, 찾기·바꾸기, 테스트 전용 모드·문서 adapter 연결 | `EditorModeTests` |
| 메뉴, 메트로놈, 재생 | `EditorMenuTests`, `EditorMetronomeTests`, `EditorPlaybackTests` |
| 목록 창: 빈 행, 대표 바꾸기, 닫는 방법마다 버림·적용, 거부, 새 난이도 저장 왕복, 많은 행 | `EditorListTests` |
| 저장 띠: 시간, 다시 저장, 실패, 띠 아래 누르기, 탭 전환·나가기, 1000번 저장 | `EditorSavedBandTests` |
| 새 난이도의 만들기 전 상태·Create·거부 시 초안 보존 | `NewDifficultyTests` |

러너는 `Tests/Presentation`의 `RunEditorPresentationTests.ps1`·`RunNewDifficultyTests.ps1`이다
([오디오 뷰 회귀](../../Tests/Presentation/README.md), [Verification](../Contributing/Verification.md)).
테스트 전용 모드는 게임에 등록하거나 배포하지 않는다.

## delay 표시와 편집 원본

음수 delay의 무효화·끝점 처리는 [공유 타이밍 규칙](../Formats/Timing.md#delay와-잘린-시간-구간)을 따른다.

- 타이밍 변경은 원본 위치·ID·롱노트 연결을 유지하고 실제 시각·유효성만 다시 계산한다. 원본 노트를 지우지 않는다.
- `TaikoChartNotes`가 플레이 생성·오디오 예측·에디터 표시/배치에 같은 source 순서의 헤드/테일 결합과 유지/제외 규칙을 적용한다.
- Score의 표시 마디 길이·좌표·스냅은 컴파일된 마디 시각을 쓴다. 잘린 마디 시작에서도 저장된 원본 박자값을 고른다.
- Realtime 마디선은 표시 마디 시작의 컴파일 시각과 등속 시간축을 쓴다.
- 무효 BPM·그리드는 그리지 않고 스냅 대상으로도 쓰지 않는다.
