# Taiko 플레이 옵션과 로컬 기록

한 시도의 옵션 패널, 결과를 담는 로컬 기록 DB, 기록 필터.
결정: [PLAY-01](../../Design/Decisions.md#play-01-플레이-옵션), [DATA-01](../../Design/Decisions.md#data-01-결과와-기록).

- 게임용 곡 선택 하단에 Game mode(등록 모드, 지금 Taiko)와 Play options가 있다. 전역 설정은 Ctrl+O.
- 옵션은 앱 실행 동안 곡 선택 Scene이 들고, 시작할 때 `GameplayLaunchRequest` → `PlaySessionOptions` → `PlaySession`/
  `PlayResultSummary`로 복사한다. 파일에 저장하지 않고 YMM/YMP/YME를 고치지 않는다.
- Seed를 정하지 않았으면(빈 칸) 곡 선택에서 플레이를 시작할 때마다 하나를 뽑는다([Random](#옵션과-기본값)).
- Result의 Retry, 플레이 중 다시 시작, 기록에서 다시 플레이는 선택 화면의 현재 값이 아니라 그 플레이의 옵션·시드를 쓴다.

## 플레이 옵션 패널

평평한 모달([UI-02](../../Design/Decisions.md#ui-02-ui-리디자인)). 바닥에 Reset과 `Done`뿐이다(✕·Cancel·Apply 없음). 배치값은 `PlayOptionsLayout`.
왼쪽에 세로 탭 둘, 오른쪽에 두 열의 카드다. 탭을 바꿔도 본문 높이는 그대로다(244, 창 폭 760).

| 탭 | 왼쪽 열 | 오른쪽 열 |
| --- | --- | --- |
| General(모든 모드) | Overall Speed(BPM/x 탭, 값, NSV), Accelerate(BPM/x 탭, 값, Pitch: BGM·Hitsound) | JudgeLevel(스위치, 값), HP, Metronome, Auto(`Export Auto MP4`, 스위치) |
| 선곡 화면 Game mode의 이름(지금 Taiko) | 그 모드의 [모드 옵션](#모드-옵션), 하나에 카드 하나(Taiko: Max Stroke 1–4) | Mirror, Random(스위치, 시도 확률 %, Seed) |

- 열 때마다 General 탭이다. 본문 스크롤 없음. 화면에 들어가지 않을 때만 창 전체를 줄인다.
- 숫자는 숫자 상자(엔진 `NumberBox`)다: 좌우로 끌면 한 칸씩, 누르면 입력, 입력 중에는 휠·↑/↓로 한 칸씩. Seed만 입력칸이다
  (uint64가 숫자 상자의 15자리를 넘는다).

| 값 | 범위 | 한 칸 |
| --- | --- | --- |
| Overall Speed x | 0.05–10.00 | 0.05 |
| Overall Speed·Accelerate BPM | 1–9999 | 1 |
| Accelerate x | 0.5–2.0 | 0.01 |
| JudgeLevel | 1.00–100.00 | 1.00(입력은 0.01까지) |
| Random 시도 확률 | 0–100% | 1 |

- BPM/x 탭을 바꾸면 고른 채보의 Base BPM으로 값을 바꾼다(130에서 x1.20 ↔ 156 BPM). 값 상자 오른쪽에 다른 단위로 본 같은 값이
  있다(Accelerate는 0.5–2.0x로 맞춘 배수). 고른 채보가 없으면(또는 Base BPM이 양수가 아니면) BPM/x 탭이 비활성이라 단위와 값이
  그대로이고, 다른 단위 값도 없다. 왕복 환산은 반올림으로 조금 어긋날 수 있다(Base 600에서 603 BPM ↔ x).
- 플레이어가 건드리지 않은 상자(끌기·한 칸·입력·단위 전환 없음)는 연 값 그대로 적용한다. 상자의 범위 밖이거나 자릿수가 많아도
  바꾸지 않는다(예: 0.03x, 1.125x, 12.5%). 건드린 상자만 상자의 값(범위·자릿수에 맞춘 값)을 쓴다.
- 모드 탭의 이름은 텍스트 표 `[Modes]`의 모드 ID 키다(`Modes.Taiko`). 표에 없는 모드는 모드 ID를 보인다.
- 고른 모드가 스스로 칠 수 없으면([오토플레이](AutoPlay.md)) Auto 스위치는 꺼진 모습이고 눌리지 않는다. 고른 값은 남아, 칠 수 있는
  모드로 돌아오면 다시 켜져 있다.
- Auto 카드의 `Export Auto MP4`는 패널에 지금 보이는 옵션으로 고른 채보의 오토플레이를 MP4로 만든다([MP4 내보내기](VideoExport.md)). 패널은
  열려 있고 옵션은 적용되지 않는다. Seed가 잘못됐으면 Done처럼 그 칸을 가리킨다.
- 꺼진 JudgeLevel·Random의 값은 그 자리에 흐리게 남고(비활성) 켜면 쓸 수 있다. 펼치고 접는 줄은 없다.
- HP는 게이지 세트가 고르게 하는 게이지(`IHpGaugeSet::Choices`)의 드롭다운이고 항목은 이름뿐이다: Floating(기본), Easy, Normal, Hard, Lunatic
  ([HP 게이지](../../Formats/Ymp.md#hp-게이지)). 이름은 텍스트 표 `[HpGauge]`가 소유한다.
- 항목명·버튼은 영어 한두 단어, 안내·오류 접두사는 EN/KO/JA 설명 언어다.
- 아이콘은 스킨 `Common/Icons`(speed, rate, judge, heart, metronome, keys, mirror, random, sliders, drum)다.

| 조작 | 동작 |
| --- | --- |
| 열기 | 하단 `Play options` 또는 `F1`(다른 패널·옵션 서랍이 닫혀 있을 때). 마지막 적용값을 보임 |
| 닫기 | `Done`·`F1`·Esc·Enter(Esc·Enter는 숫자 상자·입력칸 밖에서: 입력 중이면 먼저 그 입력이 받는다). 편집값 전체를 검증해 한 번 반영 |
| Reset | 버튼 또는 `F2`. 편집값 전체를 `ChosenPlayOptions{}` 기본값으로. 닫을 때 적용. `Option.ini`는 안 건드림 |

- 숫자 상자는 범위 안의 값만 가지므로 닫을 때 거절할 수 있는 것은 Seed뿐이다. Seed가 비어 있지 않고 0..18446744073709551615의 정수도 아니면
  창을 열어 둔 채 모드 탭으로 가서 Seed에 포커스를 두고 오류 줄에 표시한다. 마지막 적용값은 보존하고 Random은 켜지 않는다.
  입력 중인 숫자 상자의 글은 Enter와 같이 받는다(숫자면 범위에 맞춘 값, 아니면 원래 값).
- 열린 동안 선곡·검색·스크롤·플레이 진입·Ctrl+O를 막는다. 여닫은 프레임의 키를 선곡 화면이 다시 읽지 않는다.
- Scene 숨김·종료는 미완료 편집을 적용하지 않는다.
- 배지: 하단 Play options 옆에 기본과 다른 옵션 수(`ChangedPlayOptionCount`), 0이면 숨김. 하나씩 세는 것: 스크롤(단위나 값),
  Accelerate, 음정 유지(둘 중 하나라도), JudgeLevel 덮어쓰기, Mirror, Random, NSV, Metronome,
  기본이 아닌 HP gauge, Auto(스스로 칠 수 있는 모드에서), 선곡 화면 모드의 기본과 다른 모드 옵션.

### 옵션과 기본값

| 옵션 | 범위·단위 | 기본 |
| --- | --- | --- |
| Overall Speed | `x` 배수 또는 `BPM`(패널 범위는 위 표) | x 1 |
| Accelerate | 0.5..2.0x 배수 또는 목표 BPM(양수) | 1.0 |
| BGM / HIT 음정 유지 | 서로 독립 | BGM 끔(배속만큼 음높이 변함), HIT 켬 |
| JudgeLevel 덮어쓰기 | 1.00..100.00, 0.01 간격 | 없음(채보 값) |
| HP gauge | `IHpGaugeSet::Choices` | Floating |
| Mirror, NSV(ignore scroll effects), Metronome, Auto | 켬·끔 | 끔 |
| Random | 시드 uint64 또는 정하지 않음(빈 칸), 시도 확률 0..100% | 끔, 시드 정하지 않음, 100% |
| Max Stroke(Taiko) | 1..4 | 2 |

- 패널의 Pitch 스위치(BGM, Hitsound)는 "음높이가 바뀐다"로 읽는다: 켜면 Accelerate만큼 음높이가 바뀌고 끄면 유지한다([PLAY-01.18](../../Design/Decisions.md#play-01-플레이-옵션)).
  저장값은 음정 유지(`PreserveMusicPitch`·`PreserveHitSoundPitch`)이므로 스위치는 저장값의 반대를 보인다. 기본은 BGM 켬, Hitsound 끔이다.

- **Overall Speed**: BPM은 채보 Base BPM에 대한 비율로 전체 스크롤 거리를 조절한다.
- **NSV**(ignore scroll effects): YME의 속도 효과 셋(`#ScrollSpeed`·`#NoteSpeed`·`#OverallSpeed`)만 무시한다.
  BPM·음악·판정 시각은 그대로다.
- YME `#OverallSpeed`는 이 옵션의 Overall Speed(x든 BPM이든)에 곱한다([YME 속도](../../Formats/Yme.md#속도)).
- **Metronome**: 살아 있는 마디의 4분음표 박을 내고 마디 첫 박을 강조한다. 일시정지 때 예약한 클릭을 버리고
  복귀·되감기·재시작 때 다시 맞춘다.
- **Auto**: 모드가 채보를 스스로 친다([오토플레이](AutoPlay.md#시작과-끝)). 끌 때까지 켜져 있다. 저장하지 않으므로 기록·필터·기록 줄에는 없다.
- **Mirror**: 작은 동/캇, 큰 동/큰 캇, 동 버즈/캇 버즈의 색과 입력을 뒤집는다. 보라·롤·풍선·덴덴과 명시한 커스텀
  히트사운드는 그대로다.
- **Random**: 값은 **재배치 시도 확률**이다. 시도한 작은/큰/버즈 노트를 같은 그룹의 두 종류에서 균등 추첨한다(같은 색 가능).
  보라 제외. 롱노트를 짝지은 뒤 한 번만 추첨한다. uint64 시드와 정의된 `mt19937_64` draw. Mirror 먼저, Random 다음.
  - 0을 포함해 숫자를 적으면 그 시드다. 비워 두면 플레이 요청을 만들 때 uint64 전체에서 하나를 뽑는다(`OptionsForPlay`). 칸은 빈 채로 남는다.
  - 뽑은 시드는 그 플레이의 옵션에 들어가 세션·결과·기록·리플레이가 같은 값을 갖는다. `Export Auto MP4`도 영상마다 하나를 뽑는다.
  - Random이 꺼져 있으면 뽑지 않는다. 기록에는 적어 둔 시드가, 정하지 않았으면 0이 남는다.
- **Accelerate**
  - 목표 BPM은 채보 Base BPM(YMP `baseBpm`)으로 나눠 배수로 바꾸고 0.5..2.0x로 맞춘다(`PlayOptions::AccelerateMultiplier`).
    세션·오디오·결과·기록은 배수만 쓴다.
  - 실제 판정 시간 = 기본 판정 시간 / 배속. 판정 프로필을 다시 나누지 않는다. 입력·결과 그래프는 원본 차트 시간 좌표다.
  - BGM 음정 유지는 로딩 때 곡 전체를 한 번에 PCM 변환한다. 곡이 길수록, 배속이 느릴수록 로딩이 길다(Debug는 Release의
    십수 배). 끄면 변환 없이 시작한다.
  - HIT 음정 유지는 켜면 원래 샘플 음정·길이로 재생, 끄면 배속만큼 pitch를 바꾼다.
- **JudgeLevel**: 일반·Syncopation 판정과 결과·기록의 실제 JudgeLevel이 같은 값을 쓴다.
- **Max Stroke**: 각 열(Left Kat·Left Don·Right Don·Right Kat)에서 실제로 쓰는 할당 키 수. 기본 2 = 주 키와 첫 보조 키.
  슬롯 순서대로 할당된 키만 세고 빈 슬롯은 건너뛴다. 넘는 키는 그 시도 동안 판정·자유 타격음·키 점등이 없다
  (`LimitKeysPerBinding`). 키 설정(`Option.ini`)은 그대로다. 1이면 큰 동·큰 캇이 그림만 큰 일반 노트가 된다
  ([Rules](Rules.md#큰-노트와-max-stroke)). 그 밖의 판정·점수 규칙은 같다.

### 모드 옵션

한 모드에만 있는 정수 옵션은 모드가 선언한다. `PlayOptions`에 모드별 필드를 두지 않고 `modeOptions`(키 → 정수)에 담는다.
선곡 화면은 모든 모드에 `PlayOptions` 하나를 쓰므로 여러 모드의 키가 섞일 수 있다. 고르지 않은 키는 없고 기본값으로 본다.

- **선언**: `IPlayGameMode::OptionDefinitions()`의 `ModeOptionDefinition` 목록(기본은 빈 목록, 설치되지 않은 모드도 빈 목록).
  정의는 키(기록·조건식에서도 같은 이름), 문구·기록 툴팁·아이콘 키, 오류 문장의 이름, 최솟값·최댓값·기본값이다.
  Taiko는 `maxStrokes` 하나(`Taiko/TaikoModeOptions.h`, 1..4, 기본 2).
- **검사**: 모드의 `PrepareOptions`가 자기 키만 남기고 빠진 키를 기본값으로 채운다. 범위 밖이면 오류 값
  (`Invalid play options: max strokes 1..4 required.`)을 주고 옵션을 바꾸지 않는다. `PlayOptions::Problem`은 공통 옵션만 본다.
  Taiko 세션은 준비한 옵션으로 만들어 결과·기록에 기본값까지 남기고, 범위 밖이면 채보 첫 줄의 오류 진단으로 실패한다.
- **화면**: Play options의 Assist 열과 배지는 선곡 화면의 Game mode, 기록 필터·기록 줄·툴팁은 선택 패턴의 모드 정의로 줄과
  탭을 만든다. 결과 화면은 모드별 화면이 직접 타일을 만든다([Results](Results.md#화면-배치와-책임-경계)).

## 로컬 기록

- 실제 패턴의 결과 화면에 들어갈 때마다 한 번 저장한다. 디버그·스모크 결과, [오토플레이](AutoPlay.md#시작과-끝)의 결과, Pause Retry로 결과 없이
  초기화한 중간 시도는 저장하지 않는다.
- 완료·연습·중단을 구분하고 `pauseMenuUsed` 클리어 자격([Pause](Pause.md#hp리플레이와-기록의-연동-계약))을 따른다.
- 저장 내용: 옵션 스냅샷, 정확도(0.000001% 정수 단위), SCORE, 최대 콤보, 고른 게이지와 결과가 된 게이지, 모드의 결과 상세.
- 결과 상세는 `IPlayResult::SaveDetail`이 만든다. Taiko는 `TaikoResultArchive`: 판정·틱 개수, 노트 그룹 정확도, 타이밍 표본과
  통계, HP 게이지와 곡선, 종료 사유·시각, 제어 표지. 이것으로 결과 화면을 다시 만든다(`PlayRecord::LoadResult`).
- 기록마다 친 [채보 버전](#채보-버전)을 저장한다. 기록되는 플레이는 Retire를 포함해 모두 [리플레이](Replay.md)(입력·제어
  로그와 키 배치)를 함께 저장한다. 리플레이를 남기지 않는 시도는 기록만 저장한다.
- 노트별 결과와 채보 자체는 저장하지 않는다.
- 기록 목록 툴팁에 보이는 값은 모두 상세 밖에 저장한다. 상세에서만 나오던 판정 개수는 저장할 때 결과가 정한 이름과 순서
  (`IPlayResult::JudgementCounts`)로 `PlayJudgements`에 따로 쓴다.
- 목록 조회는 상세와 리플레이를 읽지 않는다. `PlayRecordStore::LoadDetail`·`LoadReplay`가 기록을 열 때 하나의 것만 읽는다.
- 기록칸 = 채보 버전 + 모드. 채보를 다른 폴더로 옮기거나 복사해도 같은 칸이다. 같은 경로라도 지금 채보 버전의 기록만 보인다.
- 기록은 원본에서 복구할 수 없으므로 다시 만들지 않는다. 자동으로 지우는 것은 [채보 버전](#채보-버전) 규칙이 지우는
  오래된 버전의 기록과 옛 스키마의 기록뿐이다. 그 밖에는 사용자가 곡 선택에서 확인한 기록 하나만 `PlayRecordStore::Delete`로 지운다
  ([기록 삭제](../SongSelect.md#기록-삭제)).
- 기록 옵션 스냅샷과 스키마는 차트 문법과 독립이다. 기록 필드의 뜻이나 배치, 점수 규칙을 바꾸면
  스키마를 올리고, 그 전 스키마의 기록은 옮기지 않고 리플레이와 함께 지운다(DATA-01.16). 스키마 9만 예외로 그대로 올린다.

### 채보 버전

패턴의 YMP·YME가 바뀌면 옛 기록이 보이지 않는다(DATA-01.15).

- 채보 버전 = YMP 바이트의 SHA-256과 YME 바이트의 SHA-256을 묶은 SHA-256(`ChartVersionOf`). YME가 없는 패턴은 YMP만이다.
  바이트가 하나라도 다르면 다른 버전이다. YMM은 보지 않는다.
- 보이는 기록은 지금 버전의 것뿐이다. 기록 목록, 결과 상세, 리플레이, 필터 등 기록을 읽는 모든 곳이 같은 규칙이다.
  어디서 친 기록인지는 보지 않는다.
- 패턴의 경로마다 지금 버전과 이전 버전을 적어 둔다(`PatternVersions`). 이전 버전의 기록은 숨겨 두고, 그보다 오래된 버전의 기록은
  리플레이·옵션 줄과 함께 지운다. 다른 경로의 지금·이전 버전이면 지우지 않는다. 파일이 없어진 경로의 줄도 남겨 둔다.

그 경로에서 새 버전 V를 처음 볼 때(위에서부터 먼저 맞는 줄):

| 조건 | 지금 버전 | 이전 버전 |
| --- | --- | --- |
| 지금 버전에 기록이 있음 | V | 바로 전의 지금 버전 |
| V가 이전 버전과 같음(되돌림) | V | 없음 |
| 그 밖(기록 없는 버전) | V | 그대로 |

- 기록 없는 버전은 이전 버전이 되지 않는다. 예: A의 기록이 있고 B(플레이 안 함)를 거쳐 C가 되면 A가 이전 버전으로 남는다.
- 남는 버전(지금·이전)이 아닌 기록은 지운다. 예: A·B를 플레이하고 A로 되돌린 뒤 C가 되면 A가 남고 B를 지운다.

새 버전을 보는 때:

| 때 | 버전 |
| --- | --- |
| 목록 탐색이 끝날 때([자원 로딩](../ResourceLoading.md)) | 탐색이 읽은 YMP·YME 해시(목록 캐시가 보관). 목록을 게시하기 전에 worker에서 한 트랜잭션으로 |
| 에디터 저장 직후 | 저장한 두 파일의 버전 |
| 결과 저장 | 플레이가 읽은 파일의 버전(세션이 파일마다 파싱 직전에 해시). 기록을 넣는 트랜잭션에서 먼저 |

- 판단할 수 없으면 아무것도 바꾸지 않는다: 목록에 없는 패턴(파일 없음·잠김·파싱 실패), 해시하지 못한 파일, 경로 키를 만들지 못한 패턴.
- 그 버전의 기록이 없는 경로는 `PatternVersions`에 줄을 만들지 않는다. 첫 기록이나, 기록이 있는 채보를 탐색이 그 경로에서 처음 본 때가
  줄을 만든다.
- 에디터 저장은 기록이 지워질 때만 먼저 묻는다([에디터](../ChartEditor.md)).
- 리플레이 일치 검사는 기록의 채보 버전과 지금 파일로 만든 세션의 버전을 비교한다([리플레이](Replay.md)).

**위치와 스키마**

- 게임 폴더(EXE 옆) `Data/Result/plays.sqlite3`(사용자가 찾기 쉽게). 개발 빌드는 `bin/x64/<구성>/Data/Result/`.
  테스트는 각자의 임시 DB 경로를 넘긴다.
- Windows 내장 SQLite, `user_version=10`(`PlayRecordStore::SchemaVersion`).
- `Plays`: 지금 [판정·점수 규칙](Rules.md#판정과-점수)의 기록. 모드별 열이 없다. `ChartVersion TEXT NOT NULL`은 기록의
  채보 버전이다. 마지막 열 `JudgedHpGauge INTEGER NOT NULL DEFAULT 0`은 결과가 된 게이지의 번호(`HpGauge`와 같은 번호)다.
  Floating으로 친 플레이는 성공한 가장 높은 게이지, 모두 실패하면 Easy다.
- `Plays.Pattern`은 친 자리(정규화된 절대 경로, 소문자)다. 기록을 찾는 데 쓰지 않는다. 색인 `ChartPlays ON Plays(ChartVersion, Mode)`로
  찾는다. 색인이 없는 DB(전에 만든 것)는 열 때 더하고, 쓸 수 없는 DB면 색인 없이 읽는다.
- `PatternVersions(Pattern TEXT PRIMARY KEY, CurrentVersion TEXT NOT NULL, PreviousVersion TEXT)`: 경로(`Plays.Pattern`과 같은 키)의
  지금·이전 버전.
- 색인 `PlayVersions ON Plays(Pattern, ChartVersion)`와 view `VisiblePlays`(그 경로에서 친 지금 버전의 기록)는 기록을 경로로 찾는
  빌드만 읽는다. 스키마가 같아 두 빌드가 한 DB를 함께 쓴다. 그 빌드는 옮긴 채보의 기록을 보이지 않고, 한 경로의 세 번째 버전에서 복사본이
  쓰는 기록도 지운다.
- `PlayModeOptions(PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, Key TEXT NOT NULL,
  Value INTEGER NOT NULL, PRIMARY KEY(PlayId, Key))`: 기록마다 그 모드의 모드 옵션 줄(Taiko `maxStrokes`).
- `Replays(PlayId INTEGER PRIMARY KEY REFERENCES Plays(Id) ON DELETE CASCADE, ChartHash TEXT NOT NULL, Data BLOB NOT NULL)`:
  기록마다 많아야 하나. `Data`는 [바이트 형식](Replay.md#바이트-형식)이다. `ChartHash`는 기록의 채보 버전이다.
- `PlayJudgements(PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, Position INTEGER NOT NULL, Key TEXT NOT NULL,
  Count INTEGER NOT NULL, PRIMARY KEY(PlayId, Position))`: 기록마다 판정 개수 줄. `Key`는 결과가 정한 텍스트 키
  (Taiko `Judgements.MAX` 등), `Position`은 결과의 순서다. 모드마다 판정의 이름과 수가 달라 열이 아니라 키/개수 줄이다.
- 저장은 패턴의 버전 전환·기록·옵션 줄·판정 개수 줄·리플레이를 한 트랜잭션으로 쓴다. 모드가 선언했지만 기록에 없는 옵션은 기본값으로 저장한다. 범위 밖 값이면
  저장하지 않고 오류를 낸다.
- 조회는 옵션 줄을 `PlayOptions::modeOptions`로, 판정 개수 줄을 `PlayRecord::judgements`로 읽는다. 범위 밖 저장값은 오류로
  알리고 기록은 보존한다.
- 삭제는 같은 트랜잭션에서 옵션 줄·판정 개수 줄·리플레이를 먼저 지운다(foreign key를 켜지 않아 cascade에 기대지 않음, 지운 Id는 재사용될 수 있음).

| 연 DB | 처리 |
| --- | --- |
| 스키마 1~8 | 파일과 딸린 `-journal`·`-wal`·`-shm`을 지우고 빈 스키마 10으로 시작(예전 규칙의 기록은 이어받지 않음) |
| 스키마 9 | 한 트랜잭션으로 `JudgedHpGauge` 열을 더하고 스키마 10으로 올린다. 모든 기록·상세·리플레이는 그대로이고 옛 기록의 값은 0이다. 실패하면 9인 채로 남고 오류를 표시한다 |
| 스키마 11 이상 | 오류 표시, 그 폴더의 파일을 지우지 않음 |
| 그 밖의 미지원 버전·손상 | 오류 표시, 보존 |
| 스키마 10을 그 전 빌드가 엶 | 미지원 버전 오류, 파일 그대로 |

- 열 때 같은 폴더에서 이전 빌드가 옆에 둔 파일도 지운다. 이름이 정확히 `plays.v<숫자>.sqlite3` 또는
  `plays.v<숫자> (<숫자>).sqlite3`, 또는 거기에 `-journal`·`-wal`·`-shm`이 붙은 것만이다. 다른 이름(예 `plays.backup.sqlite3`)은 둔다.
- 지우기가 실패하면 남은 파일을 두고 오류를 표시하며 게임은 기록 없이 계속한다.
- 예전 위치 `%LOCALAPPDATA%/YOUMU/Records/plays.sqlite3`(스키마 1)는 읽지도 지우지도 않는다.

**비동기 처리**

- 저장·조회는 worker에서 한다. 화면에는 [높은 기록부터](../SongSelect.md#기록-열) 여섯 개씩 페이지로 보인다.
  다른 패턴으로 옮긴 사이에 끝난 이전 조회는 게시하지 않는다.
- 저장은 `RecordWriter`(스레드 하나와 큐)가 한다. `YOUMUGame`이 소유하고 결과 Scene이 빌린다. 저장 전에 결과 화면을 나가도
  기다리지 않으며, 실패한 저장은 이유와 함께 게임 로그에 남는다(`record not saved: …`). 결과 화면을 나간 뒤의 실패도 같다.
- 게임을 닫을 때 큐에 남은 저장을 모두 끝낸다(기록을 버리지 않음, 저장마다 SQLite busy timeout 2초가 상한).
- Windows가 세션을 끝낼 때는 큐에 남은 저장을 3초까지 기다린다(`RecordWriter::WaitForQueued`). 넘기면 로그에 남기고 돌아온다
  ([옵션 저장](../TextManagement.md#optionini)의 세션 종료 표).

## 기록 필터

기록칸의 Filter records가 여는 모달. 기록은 왼쪽 기록 영역에 그대로 보인다.

맨 위의 `Current options` 스위치(기본 꺼짐):

- 켜면 지금 고른 플레이 옵션과 같은 기록만 보인다. 비교하는 옵션은 `DATA-01.18`이고 코드에서는 `RecordFilter.cpp`의
  `SameScoringOptions` 한 곳이다.
- 켠 동안 아래 줄은 모두 비활성이고 조건에 쓰지 않는다. 값은 남아서 끄면 그대로 다시 쓰인다. 적용할 때 값의 검사는 켜져 있어도 한다.
- Random이 켜져 있고 시드를 정하지 않았으면 시드는 비교하지 않는다. 확률이 같은 Random 기록은 시드와 상관없이 모두 보인다.
- Accelerate가 목표 BPM이면 고른 채보의 Base BPM으로 바꾼 배수로 비교한다. 채보가 바뀌면 조건도 다시 만든다.
- Play options에서 비교하는 옵션을 바꾸면 목록을 첫 쪽부터 다시 읽는다. 비교하지 않는 옵션만 바꾸면 보던 쪽 그대로다.

아래 줄:

| 열 | 항목 | 선택 |
| --- | --- | --- |
| Options | Mirror, Random, Metronome, Ignore scroll effects, BGM/HIT 음정 유지, JudgeLevel 덮어쓰기 여부 | Any/On/Off |
| Options | Scroll unit | Any/x/BPM |
| Options | 선택 패턴 모드의 모드 옵션마다(Taiko: Max strokes) | Any와 값 탭(Any/1/2/3/4) |
| Ranges | JudgeLevel(1..100), 재생속도(0.5..2.0x), 스크롤속도(양수), Random 시도 확률(0..100%) | Min/Max |
| Ranges | Random 시드 | uint64 정수 동등 |
| Results | Completed, Cleared, Pause menu used | Any/On/Off |

- 스크롤속도는 기록에 저장한 x/BPM 원래 값이다. 단위를 한정하려면 Scroll unit을 함께 고른다.
- 모드 옵션 필터는 키별로 한 값이고 그 모드의 정의로 검사한다(범위 밖은 `Max strokes must be within 1-4.`).
  선택 패턴의 모드가 바뀌면 그 모드가 선언하지 않은 키의 필터를 뺀다.
- 값 줄(범위 넷과 시드)의 줄 앞 스위치:
  - 빈 줄에 값을 넣으면 저절로 켜진다. 값이 없는 줄의 스위치는 누를 수 없다.
  - 끈 줄은 값을 남긴 채 조건에서 빠진다. 꺼진 줄의 값을 고쳐도 다시 켜지지 않지만 적용할 때 검사는 한다.
  - 값을 모두 지우면 처음 상태로 돌아가 다음 값에 다시 저절로 켜진다.
- 빈 경계·Any는 제한 없음. 조건은 경계를 포함해 AND로 묶는다. 조건식을 직접 쓰는 입력(AND/OR/NOT)은 두지 않는다.
- Apply는 기록 페이지를 처음으로 돌려 다시 조회한다. Reset은 `Current options`도 끈다. Cancel·✕·Escape·Scene 숨김은 편집을 취소한다.
- 잘못된 값·역전 범위는 적용하지 않고 오류 줄에 표시한다. 검색어·선택 곡/패턴·곡 목록 스크롤은 보존한다.
- 필터는 그 선곡 View 수명 동안만 유지한다(파일·DB에 저장하지 않음). 온라인 기록 연결은 미구현이다.

### 내부 조건 텍스트

`RecordFilter::Query`가 고른 항목을 조건 텍스트로 만들고 `RecordCondition`이 SQL로 바꾼다. 사용자 문법은 아니지만 기록 조회의
안전 경계라 유지한다.

- 필드 이름과 AND/OR/NOT/true/false는 대소문자 무시. 괄호와 `=`, `==`, `!=`, `<>`, `<`, `<=`, `>`, `>=`.
- 불리언과 시드는 동등·부등 비교만 된다.
- 값은 SQL parameter로 바인딩한다. 숫자는 double로 바인딩해 저장된 값과 정확히 같게 비교한다. 임의 SQL, 함수 호출, SELECT, 세미콜론, 알려지지 않은 필드는 거절한다.
- 그 모드의 모드 옵션 키(대소문자 무시, Taiko `maxstrokes`)도 숫자 필드다. `PlayModeOptions`에 대한 `EXISTS` 부분 질의로
  비교하고 키와 값 모두 parameter다. 모드 없이 검사하면(`PlayRecordStore::ValidateQuery`의 모드 생략) 알려지지 않은 필드다.

| 필드 | 값 |
| --- | --- |
| Random, Mirror, Metronome, IgnoreScrollEffects, PreserveMusicPitch, PreserveHitSoundPitch | true/false |
| JudgeOverride, Completed, Cleared, PauseMenuUsed | true/false(덮어썼는지, 실제 결과 상태) |
| JudgeLevel | 채보 기본값 또는 실제 덮어쓴 값 |
| Accelerate | 0.5..2.0 배속(목표 BPM이면 그 채보에 맞춰 바꾼 배수) |
| ScrollSpeed, ScrollUnit, ScrollBPM | 입력한 값 / 0=x, 1=BPM / BPM 입력 때만 값, x 입력은 NULL |
| HpGauge | 고른 HP gauge의 번호(`HpGaugeKind`): 1 Floating, 2 Easy, 3 Normal, 4 Hard, 5 Lunatic. 0은 이 게이지들 이전의 기록 |
| RandomProbability | 재배치 시도 확률, 0..100 |
| RandomSeed | 0..18446744073709551615 정수, 정확한 동등 비교 |
| 모드 옵션 키(Taiko `maxStrokes`) | 그 기록의 `PlayModeOptions` 값 |

`Score`·`MaximumCombo`·`Detail` 열은 조건식 필드가 아니다.

## 책임 경계

| 소유자 | 책임 |
| --- | --- |
| `PlayOptionValues` | 시드를 뺀 모든 옵션의 순수 값·검증. `accelerate` 0.5~2.0(`RhythmTimer` 자체는 0.25배속까지 받음) |
| `ChosenPlayOptions` / `PlayOptions` | 곡 선택에서 고른 옵션(시드가 없을 수 있음) / 플레이 하나의 옵션(시드가 늘 있음) |
| `GameFlow/RandomSeeds` | 고른 옵션을 플레이 하나의 옵션으로 바꿈. 시드를 뽑는 곳은 여기뿐이고 `YOUMUGame`이 난수원을 소유한다 |
| `TaikoNoteTransform`, `TaikoChartReading`, `TaikoSessionBuilder` | Mirror·Random 색 추첨 / NSV·메트로놈 박 컴파일 / 판정·스크롤 |
| `PlayOptionsPanel`, `PlayOptionsLayout`, `UiModal` | 편집·검증·닫기 적용·Reset / 배치 / 공용 모달 틀 |
| `RecordFilter`, `RecordFilterPanel` | 입력 검증·줄 스위치·조건 텍스트 / 편집·적용·취소 UI |
| `PlayRecordStore`, `RecordCondition`, `RecordWriter` | SQLite 저장, 제한된 조건식, 저장 스레드 |
| `SongSelectRecords` | 비동기 페이지 게시와 기록칸 표현 |

BGM PCM 변환은 엔진 `PrepareTimeStretch`([Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch))를 쓴다.
그 MIT 라이선스와 Linear 라이선스를 EXE 옆 ThirdPartyNotices에 배포한다.

## 검증

`Tests/Rhythm/Submodules/PlayOptionsTests.cpp`·`RecordFilterTests.cpp`, `Tests/Presentation/PlayOptionsPanelTests.cpp`·
`MusicSelectViewTests.cpp`·`SongSelectOptionsTests.cpp`(시작마다 뽑는 시드).
