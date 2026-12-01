# Taiko 플레이 옵션과 로컬 기록

설계 기준: [PLAY-01](../../Design/Decisions.md#play-01-플레이-옵션),
[DATA-01](../../Design/Decisions.md#data-01-결과와-기록).

게임용 곡 선택 하단에는 실제 등록 모드를 선택하는 Game mode와 Play options가 있습니다.
현재 등록 모드는 Taiko입니다. 전역 창/장치/키 설정은 기존 Ctrl+O로 엽니다.
에디터용 곡 선택 하단의 기존 전역 설정 버튼은 유지합니다.
플레이 옵션은 현재 앱 실행 동안 곡 선택 Scene에 유지하고, 시작 시
GameplayLaunchRequest → PlaySessionOptions → PlaySession/PlayResultSummary로 복사합니다.
Result의 Retry는 현재 선택 화면 값 대신 방금 플레이한 옵션/시드를 다시 사용합니다.
YMM/YMP/YME 파일은 수정하지 않습니다.

## 플레이 옵션 패널

선곡 하단 Play options는 게임 내 평평한 모달(폭 960, [UI-02](../../Design/Decisions.md#ui-02-ui-리디자인))을 엽니다.
남색 막이 화면 전체를 덮고 가운데 창의 왼쪽 위에 제목, 바닥 왼쪽에 Reset, 오른쪽에 `Done` 하나가 있습니다(✕·Cancel 없음).
본문은 Difficulty(Scroll speed·Accelerate·JudgeLevel 덮어쓰기·HP gauge), Layout(Mirror·Random), Assist(Ignore scroll effects·
Metronome, 그 아래 선곡 화면의 Game mode가 선언한 [모드 옵션](#모드-옵션), Taiko는 Max strokes)의 세 열이고 열 사이에 가는 세로줄이 있습니다. Game mode는 선곡 화면에 남습니다. 펼친 내용이 늘면 창이 아래로
늘어나며 모두 펼쳐도 1280×720 안에 들어가므로 본문 스크롤은 없습니다. 16:9보다 좁은 화면에서는 곡 선택 화면처럼 창 전체를 줄입니다.
여닫을 때의 움직임은 없습니다.

Scroll speed와 Accelerate는 각각 밑줄 탭 `x`·`BPM`과 숫자 칸입니다. Random을 켜면 시드와 시도 확률, JudgeLevel 덮어쓰기를 켜면 값 칸(`1–100`)이
나타납니다. Accelerate 제목 줄 오른쪽 끝의 +/−로 BGM/HIT 음정 유지 스위치를 펼치거나 접습니다. 접기는 해당 값이나 옵션
활성 상태를 바꾸지 않습니다. 켜고 끄는 항목은 이름과 오른쪽 끝 스위치(40×24)가 있는 줄이며 줄 어디를 눌러도 바뀝니다.
입력에는 기존 단위·범위·파서를 유지하며 x/BPM 전환 시 입력 숫자를 자동 환산하지 않습니다.

HP gauge는 고를 수 있는 HP 게이지 목록(`Gauge/HpGaugeKind.h`의 `HpGauges`)의 드롭다운이고 이름 옆에 그 게이지의 클리어 기준
(`Clear 60%`)을 둡니다. 지금은 Default 하나이며 추가 게이지는 [HP-02](../../Design/Decisions.md#hp-02-hp-구조와-미정점)대로 미정입니다.
고른 게이지는 `PlayOptions::hpGauge`로 플레이에 복사되고 플레이 Scene이 그 게이지를 만듭니다. 게이지가 보고하는 클리어 기준
(`HpGaugeState::clearPercent`)을 플레이 HP 게이지의 클리어 표시와 결과 HP 그래프의 클리어선이 같이 씁니다. 기록 DB는
스키마 2부터 게이지 종류(`HpGauge`)를 저장합니다.

**열기:** 선곡 하단 `Play options` 또는 `F1`(게임 곡 선택, 다른 패널·옵션 서랍이 닫혀 있을 때)로 엽니다. 연 프레임의 F1은
패널이 닫기 키로 다시 읽지 않습니다.

**닫기와 Reset:** Apply·Cancel은 없습니다. `Done`·`F1`·Esc·Enter(Esc·Enter는 입력칸 밖, 또는 네이티브 입력의 확정·취소)로 닫는 즉시
편집한 전체 값을 검증하고 선곡 Scene에 한 번 반영합니다. 오류는 창을 열어 둔 채 해당 입력에 포커스를 두고 바닥 위
빨간 줄에 표시하며 마지막 적용값을 보존합니다. Random을 끈 뒤 숨겨진 입력에 오류가 있으면 Random 자체를 켜지 않고 해당 입력만
다시 표시해 고칠 수 있습니다. Reset(또는 패널이 열린 동안 `F2`)은 편집값 전체를 `PlayOptions{}` 기본값으로 복원하고 오류·펼침을
정리합니다. 패널의 항목만 바꾸며 다른 설정(`Option.ini`)은 건드리지 않습니다. 복원값도 닫을 때 적용합니다.

**배지:** 선곡 하단 Play options 글자 오른쪽에 기본과 다른 옵션 수를 금빛 칸(18×18)으로 표시하고 0이면 숨깁니다.
스크롤(단위나 값)·Accelerate·음정 유지(둘 중 하나)·JudgeLevel 덮어쓰기·Mirror·Random·Ignore scroll effects·Metronome·
기본이 아닌 HP gauge, 선곡 화면에서 고른 모드의 모드 옵션 중 기본값과 다른 것(Taiko: 기본 2가 아닌 Max strokes)을 하나씩 셉니다
(`ChangedPlayOptionCount`).

기본값은 스크롤 x/1, Accelerate 1.0, Mirror/Random/Ignore scroll effects/Metronome 꺼짐,
Random 시드 0·시도 확률 100%, BGM 음정 유지 꺼짐(배속에 따라 음높이도 변함)·HIT 음정 유지 켜짐, JudgeLevel 덮어쓰기 없음이고,
모드 옵션은 고른 값이 없어 각 정의의 기본값(Taiko Max strokes 2)입니다.
패널을 다시 열면 마지막 적용값을 표시합니다. 실제 숫자 입력은 기존 엔진의 ITextInput을
사용하며 접힘·드롭다운·창 축소에 맞춰 네이티브 입력의 표시와 위치·글자 크기도 갱신합니다.

패널을 연 동안 선곡·검색·곡 목록 스크롤·플레이 진입·Ctrl+O는 차단하고 닫힌 프레임의
Esc/Enter를 선곡 화면에 다시 전달하지 않습니다. 검색어·선택 곡/채보·선곡 스크롤은 보존합니다.
Scene 숨김/종료는 입력 수명을 정리하며 미완료 편집을 적용하지 않습니다. 옵션을 파일에
저장하거나 채보·기록 형식을 바꾸지 않습니다. 항목명·버튼은 영어, 안내·오류 접두사는
EN/KO/JA 설명 언어를 따르고 기존 숫자/도메인 진단 원문은 유지합니다.

- Scroll Speed는 x 또는 BPM을 선택하고 양수를 입력합니다. BPM은 기본 BPM에
  대한 비율로 전체 스크롤 거리를 조절합니다. Ignore scroll effects는 YME의
  Whole/Separate 스크롤 자동화만 무시합니다. 실제 BPM·음악·노트 판정 시각은 유지합니다.
- Metronome은 살아 있는 마디의 4분음표 박을 재생하며 마디 첫 박을 강조합니다.
  박 위치는 세션 worker에서 미리 컴파일하고 공통 시계로 DSP 예약합니다.
  일시정지 시 예약 클릭을 버리고, 복귀/되감기/재시작 시 커서를 다시 정렬합니다.
- Mirror는 작은 동/캇, 큰 동/큰 캇, 동 버즈/캇 버즈의 색과 입력을 반전합니다.
  보라·롤·풍선·덴덴은 유지합니다. 명시한 커스텀 히트사운드는 유지합니다.
- Random은 0..100%의 **재배치 시도 확률**입니다. 시도한 작은/큰/버즈 노트는
  각각 같은 그룹의 두 종류에서 균등 추첨하므로 같은 색이 나올 수도 있습니다.
  보라는 제외합니다. 롱노트를 짝지은 후 한 번만 추첨합니다. uint64 시드와
  정의된 mt19937_64 draw를 사용하고 Mirror를 먼저, Random을 다음에 적용합니다.
- Accelerate는 0.5..2.0x 배수, 또는 `BPM` 탭의 목표 BPM입니다(사용자 요청). 목표 BPM은 플레이 세션을 만들 때
  채보의 Base BPM(YMP `baseBpm`, Scroll speed의 BPM 단위와 같은 기준)으로 나눠 배수로 바꾸고 0.5..2.0x 안으로 맞춥니다
  (`PlayOptions::AccelerateMultiplier`). 세션·시계·오디오·결과·기록은 바꾼 배수만 씁니다. 하나의 RhythmTimer가 QPC/차트/DSP 좌표를
  변환하므로 실제 판정 시간은 기본 판정 시간 / 배속입니다. 판정 프로필을 다시
  나누지 않습니다. 입력/결과 그래프는 원본 차트 시간 좌표를 유지합니다.
  배경음악·히트사운드의 음정 유지 여부는 독립적입니다.
  BGM 음정 유지는 로딩 worker의 고정 속도 PCM 변환을 사용합니다. 곡 전체를 한 번에
  변환하므로 곡이 길수록, 배속이 느릴수록 로딩이 길어지고(Debug 빌드는 Release의 십수 배),
  그동안 로딩 화면이 유지됩니다. 음정 유지를 끄면 변환 없이 시작합니다. 히트사운드는
  유지 시 원래 샘플 음정/길이로 즉시 재생하고 해제 시 배속만큼 pitch를 조절합니다.
- JudgeLevel은 채보 값을 사용하거나 1.00..100.00, 0.01 간격으로 덮어씁니다.
  일반·Syncopation 판정과 결과/기록의 실제 JudgeLevel 모두 같은 값을 사용합니다.
- Max strokes(Taiko, 사용자 요청)는 각 열(Left Kat·Left Don·Right Don·Right Kat)에서 실제로 쓰는 할당 키 수입니다.
  Assist 열의 밑줄 탭 `1`·`2`·`3`·`4`로 고르고 기본은 2(주 키와 첫 보조 키)입니다. 키 설정의 슬롯 순서대로
  할당된 키만 세며 빈 슬롯은 건너뜁니다. 넘는 키는 그 시도 동안 판정·자유 타격음·키 점등 모두 없습니다
  (`LimitKeysPerBinding`, 세션의 입력 레이아웃). 키 설정(`Option.ini`)은 바꾸지 않습니다. 판정·점수 규칙은 그대로입니다.
  Taiko의 [모드 옵션](#모드-옵션) `maxStrokes`이고(`Taiko/TaikoModeOptions.h`, 세션은 `TaikoMaxStrokes`로 읽음),
  기록에는 `PlayModeOptions`의 `maxStrokes` 줄로 저장합니다.
  기록 필터의 Max strokes 탭(기본 Any)으로 한 개수의 기록만 볼 수 있습니다(사용자 결정 2026-11-22: 개수별로 나눠 보기).

### 모드 옵션

한 게임 모드에만 있는 정수 옵션(Taiko의 Max strokes)은 모드가 스스로 선언합니다. 공통 `PlayOptions`에는 모드별 필드를
두지 않고 `modeOptions`(`ModeOptionValues`, 키 → 정수, 키 순서로 정렬)에 키로 담습니다. 선곡 화면은 모든 모드에 하나의
`PlayOptions`를 쓰므로 여러 모드의 키가 함께 있을 수 있고, 고르지 않은 키는 없습니다(기본값으로 봄).

- 선언: `IPlayGameMode::OptionDefinitions()`가 `ModeOptionDefinition` 목록을 돌려줍니다(기본 구현은 빈 목록).
  정의는 키(`key`, 기록·조건식에서도 같은 이름), 문구 키(`textKey`: 이름 `PlayOptions.<textKey>`, 범위 설명
  `PlayOptions.<textKey>Range`), 기록 툴팁 문구 키(`recordTextKey`), Result 스킨 아이콘 키(`iconKey`), 오류 문장의 이름(`problemName`),
  최솟값·최댓값·기본값입니다. 모드 ID로는 `ModeOptionDefinitions(id)`(`PlayGameModeFactory`)가 찾고, 설치되지 않은 모드는 빈 목록입니다.
  Taiko는 `maxStrokes`(`maxStrokes`/`maxStrokesRange`, `Records.stroke`, `Options.MaxStrokes`, 1..4, 기본 2) 하나를 선언합니다.
- 검사: 모드가 자기 정의로 합니다. `IPlayGameMode::PrepareOptions`(`PrepareModeOptions`)는 그 모드의 키만 남기고 빠진 키를
  기본값으로 채우며, 범위 밖 값은 오류 값(`Invalid play options: max strokes 1..4 required.`)으로 돌려주고 옵션을 바꾸지 않습니다.
  `PlayOptions::Problem`은 공통 옵션만 검사합니다. Taiko 세션 생성은 준비한 옵션으로 세션을 만들고(결과·기록에 기본값까지
  남음), 범위 밖이면 채보 첫 줄의 오류 진단으로 실패합니다.
- 화면: Play options의 Assist 열, 기록 필터의 Options 열, 기록 줄과 툴팁은 현재 모드의 정의에서 줄과 탭을 만듭니다
  (Play options·배지는 선곡 화면의 Game mode, 기록 쪽은 선택 패턴의 모드). Taiko에서는 예전과 같은 자리·문구·아이콘입니다.
  노드 이름은 키의 첫 글자를 대문자로 쓴 이름입니다(`PlayOptions.MaxStrokes.3`, `RecordFilter.MaxStrokes.0`, 기록 줄의 `MaxStrokes`).
  결과 화면은 모드별 화면이므로 Taiko 결과는 `TaikoMaxStrokes`로 타일을 만듭니다.

결과 화면의 랭크 원 아래에는 적용한 옵션을 아이콘 타일로 표시합니다(모드는 왼쪽 위 배지)([결과 화면 배치](Results.md#화면-배치와-책임-경계)).
타일에는 짧은 값을, 툴팁에는 옵션 이름과 설정(Random의 시도 확률과 시드, Accelerate의 음정 유지)을 둡니다.
HP gauge는 기본이 아닐 때만 게이지 이름 타일로 나타납니다.

## 로컬 기록

실제 패턴의 결과 화면에 진입할 때마다 한 번 저장합니다. 디버그/스모크 결과는
저장하지 않습니다. Pause Retry로 결과 없이 초기화한 중간 시도는 별도 저장하지 않습니다.
완료·연습·중단을 구분하고, 기존 pauseMenuUsed 클리어 자격 규칙을 유지합니다.
정확도는 기존 0.000001% 정수 단위로 보존합니다. 스키마 2부터 SCORE·최대 콤보와 모드의 결과 상세
(`IPlayResult::SaveDetail`, Taiko는 `TaikoResultArchive`: 판정·틱 개수, 노트 그룹 정확도, 타이밍 표본과 통계,
HP 게이지와 곡선, 종료 사유·시각, 제어 표지)를 함께 저장해 결과 화면을 다시 만들 수 있습니다(`PlayRecord::LoadResult`).
노트별 결과·입력 기록·키 배치는 저장하지 않습니다(리플레이 미구현). 목록 조회는 상세를 읽지 않고
`PlayRecordStore::LoadDetail`이 기록 하나의 상세만 읽습니다.

위치: 게임 폴더(EXE 옆)의 `Data/Result/plays.sqlite3`(사용자 지시: C 드라이브 안쪽이 아니라 게임 폴더에서 찾을 수 있게).
개발 빌드는 `bin/x64/<구성>/Data/Result/`입니다. 테스트는 각자의 임시 DB 경로를 넘겨 이 경로를 쓰지 않습니다.
Windows 내장 SQLite를 사용하며 `user_version=5`로 스키마를 확인합니다(`PlayRecordStore::SchemaVersion`).
스키마 5는 [BAD 복귀 판정](Rules.md#bad-복귀-판정) 규칙으로 판정한 기록을 `Plays`에, 기록마다 그 모드의
[모드 옵션](#모드-옵션)을 `PlayModeOptions(PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, Key TEXT NOT NULL,
Value INTEGER NOT NULL, PRIMARY KEY(PlayId, Key))`의 줄로 담습니다. `Plays`에는 모드별 열이 없습니다.
저장(`Save`)은 기록과 옵션 줄을 한 트랜잭션으로 쓰고, 기록의 모드가 선언했지만 기록에 없는 옵션은 기본값으로 저장하며,
범위 밖 값이면 저장하지 않고 오류를 냅니다. 조회는 옵션 줄을 `PlayOptions::modeOptions`로 읽고 범위 밖 저장값은 오류로 알리며
기록을 보존합니다. 삭제는 같은 트랜잭션에서 그 기록의 옵션 줄을 먼저 지웁니다(저장소는 foreign key를 켜지 않으므로
cascade에 기대지 않음, 지운 Id를 다음 기록이 다시 쓸 수 있음).

스키마 4 DB(Max strokes가 `Plays.MaxStrokes` 열)는 열 때 한 트랜잭션으로 스키마 5로 옮기고 모든 기록을 그대로 둡니다
(사용자 결정 2026-12-01: 기록을 Taiko에서 떼어 내고 기존 기록은 마이그레이션으로 보존). foreign key를 끈 채로 열 없는 새 표
`PlaysNew`를 만들어 기록을 Id째 복사하고, `PlayModeOptions`를 만들어 `Mode = 'Taiko'`인 기록마다 `(Id, 'maxStrokes', MaxStrokes)`를
넣은 뒤, 옛 `Plays`를 지우고 새 표 이름을 `Plays`로 바꾸어 색인 `PatternHistory`를 다시 만들고 `user_version=5`로 둡니다.
오래된 SQLite에도 있도록 `ALTER TABLE DROP COLUMN`은 쓰지 않습니다. 실패하면 트랜잭션이 되돌려 스키마 4 그대로 남고,
다른 연결이 먼저 옮겼으면 트랜잭션 안에서 버전을 다시 읽어 아무것도 하지 않습니다. 새 DB는 처음부터 스키마 5로 만듭니다.

예전 규칙의 기록은 이어받지 않습니다(사용자 결정: "예전규칙기록 전부 삭제", 스키마 1은 2026-11-21 결정으로 점수가 없어 이미 버림).
스키마 1~3 DB를 열면 그 파일과 딸린 `-journal`·`-wal`·`-shm` 파일을 지우고 빈 스키마 5 DB로 새로 시작합니다.
DB를 열 때 같은 폴더에서 이전 빌드가 옆에 둔 파일도 지웁니다. 이름이 정확히 `plays.v<숫자>.sqlite3` 또는
`plays.v<숫자> (<숫자>).sqlite3`이거나 그 뒤에 `-journal`·`-wal`·`-shm`이 붙은 파일만 지우고, 다른 이름(예 `plays.backup.sqlite3`)은 그대로 둡니다.
지우기가 실패하면 남은 파일은 그대로 두고 오류를 표시하며 게임은 기록 없이 계속합니다.
스키마 5 DB를 그 전 빌드가 열면 지원하지 않는 버전 오류이며 파일은 그대로입니다. 더 새 스키마(6 이상) DB를 열 때도 오류를 표시하고 그 폴더의 파일을 지우지 않습니다.
예전 위치 `%LOCALAPPDATA%/YOUMU/Records/plays.sqlite3`(스키마 1)는 더 읽지 않으며 지우거나 바꾸지도 않습니다.
그 밖의 지원하지 않는 버전이나 손상 데이터는 오류를 표시하고 보존합니다.
캐시와 달리 원본에서 복구 가능한 데이터가 아니므로 자동 삭제/재생성하지 않습니다. 사용자가 곡 선택의 기록 줄을 우클릭해
확인한 기록 하나만 `PlayRecordStore::Delete`로 지웁니다([기록 삭제](../SongSelect.md#기록-삭제), 되돌릴 수 없음).
패턴의 정규화된 절대 경로와 모드로 묶습니다. 같은 경로의 편집본은 같은 기록칸을
사용하며 파일을 이동하면 새 경로의 기록칸을 사용합니다.

기록 저장·조회는 worker에서 실행하고, 화면에는 최신순 여섯 개씩 페이지로
표시합니다. 결과 화면에 저장 진행/실패를 표시하며 곡 선택에서 다른 패턴으로
이동한 동안 완료된 이전 쿼리는 게시하지 않습니다.

저장은 `RecordWriter`(`Client/Records/RecordWriter.h`, 스레드 하나와 큐)가 합니다. 게임 클라이언트(`YOUMUGame`)가
하나를 값 멤버로 소유하고 결과 Scene에 참조로 빌려줍니다(싱글턴이 아님). 결과 Scene은 저장을 큐에 넣고
매 Update에 상태(`RecordSave`)만 확인하므로, 저장이 끝나기 전에 결과 화면을 나가도 기다리지 않습니다.
나간 뒤 실패한 저장은 실패한 `save record` 작업으로 게임 로그에 남습니다. 게임을 닫을 때 `RecordWriter`는
새 저장을 받지 않고 큐에 남은 저장을 모두 끝낸 뒤 join합니다(기록은 버리지 않음, 저장마다 SQLite busy timeout 2초가 상한).

## 기록 필터

기록칸의 Filter records는 별도 기록 필터 창(평평한 모달, 폭 760)을 엽니다. 기록은 기존 왼쪽 기록 영역에 표시합니다.
왼쪽 Options 열은 Mirror, Random, Metronome, Ignore scroll effects, BGM/HIT 음정 유지, JudgeLevel 덮어쓰기 여부의
Any/On/Off와 Scroll unit(Any/x/BPM), 그 아래 선택 패턴의 모드가 선언한 [모드 옵션](#모드-옵션)마다 Any와 값 탭(Taiko: Max strokes
Any/1/2/3/4) 밑줄 탭입니다. 필터(`RecordFilter::modeOptions`)는 키별로 한 값을 고르고, 검사와 조건 텍스트는 그 모드의 정의로 합니다
(범위 밖은 `Max strokes must be within 1-4.`). 선택 패턴의 모드가 바뀌면 그 모드가 선언하지 않은 키의 필터는 뺍니다. 오른쪽 Ranges 열은 JudgeLevel(1..100), 재생속도(0.5..2.0x),
스크롤속도(양수), Random 시도 확률(0..100%)의 Min/Max와 Random 시드(uint64 정수 동등)이고, 그 아래 Results는
Completed·Cleared·Pause menu used의 Any/On/Off입니다. 스크롤속도는 기록에 저장한 x/BPM 원래 값이며,
단위를 한정하려면 Scroll unit을 함께 지정합니다.

값 줄(범위 넷과 시드)은 줄 앞에 스위치가 있습니다. 빈 줄에 값을 넣으면 스위치가 저절로 켜지고, 스위치를 끈 줄은 값을 남긴 채
조건에서 빠집니다. 꺼진 줄의 값을 고쳐도 다시 켜지지 않으며, 값을 모두 지우면 스위치가 처음 상태로 돌아가 다음 값에 다시
저절로 켜집니다. 값이 없는 줄의 스위치는 누를 수 없습니다. 꺼진 줄의 값도 적용할 때 검사합니다.

빈 경계·Any는 제한 없음이며 지정한 조건은 경계를 포함해 AND로 결합합니다. 조건식을 직접 쓰는 입력(AND/OR/NOT)은
사용자 결정으로 두지 않습니다. Apply는 기록 페이지를 처음으로 돌려 다시 조회하고, Cancel·✕·Escape·Scene 숨김은 편집을 취소합니다.
잘못된 값·역전 범위는 적용하지 않고 바닥 위 빨간 줄에 표시합니다. 검색어·선택 곡/패턴·곡 목록 스크롤은 보존합니다.
필터는 해당 선곡 View 수명 동안 유지하며 별도 설정 파일이나 DB 필드를 추가하지 않습니다.
모든 조건을 비우면 선택 패턴의 모든 기록입니다. 온라인 기록 연결은 현재 미구현입니다.

`RecordFilter::Query`는 고른 항목을 아래 내부 조건 텍스트로 만들고 `RecordCondition`이 그것을 SQL로 바꿉니다.
사용자가 쓰는 문법은 아니지만 기록 조회의 안전 경계이므로 유지합니다. 필드 이름과 AND/OR/NOT/true/false는 대소문자를
구분하지 않고, 괄호와 `=`, `==`, `!=`, `<>`, `<`, `<=`, `>`, `>=`를 지원합니다. 불리언과 시드에는 동등/부등 비교만 허용합니다.
값은 SQL parameter로 바인딩하며 임의 SQL, 함수 호출, SELECT, 세미콜론, 알려지지 않은 필드는 거절합니다.
기록은 패턴과 모드로 조회하므로 그 모드가 선언한 [모드 옵션](#모드-옵션) 키(대소문자 무시, Taiko는 `maxstrokes`)도 숫자 필드입니다.
모드 옵션 비교는 `EXISTS (SELECT 1 FROM PlayModeOptions o WHERE o.PlayId = Plays.Id AND o.Key = ? AND o.Value <연산자> CAST(? AS REAL))`
이며 키와 값 모두 parameter로 바인딩합니다. 모드 없이 검사하면(`PlayRecordStore::ValidateQuery`의 모드 생략) 모드 옵션 키는 알려지지 않은 필드입니다.

| 필드 | 값 |
| --- | --- |
| JudgeLevel | 채보 기본값 또는 실제 덮어쓴 값 |
| Random, Mirror, Metronome, IgnoreScrollEffects | true/false |
| Accelerate | 0.5..2.0 배속(목표 BPM이면 그 채보에 맞춰 바꾼 배수) |
| ScrollSpeed | 입력한 x 또는 BPM 값 |
| ScrollUnit | 0=x, 1=BPM |
| ScrollBPM | BPM 입력 때만 값 존재; x 입력은 NULL |
| RandomProbability | 재배치 시도 확률, 0..100 |
| RandomSeed | 0..18446744073709551615 정수; 정확한 동등 비교 |
| PreserveMusicPitch, PreserveHitSoundPitch | true/false |
| 모드 옵션 키(Taiko `maxStrokes`) | 그 기록의 `PlayModeOptions` 값; Taiko는 1..4 열마다 쓴 키 수 |
| JudgeOverride | 채보 JudgeLevel을 덮어썼는지 |
| Completed, Cleared, PauseMenuUsed | 실제 결과 상태, true/false |

스키마 2가 더한 `Score`·`MaximumCombo`·`HpGauge`·`Detail` 열은 조건식 필드가 아닙니다.

원본 차트 문법이 바뀌어도 기록 옵션 스냅샷과 SQLite 스키마는 독립적입니다.
기록 필드 의미나 레이아웃을 바꾸면 스키마 마이그레이션 정책을 명시해야 합니다.

## 책임 경계

`PlayOptions`는 순수 값/검증, `TaikoNoteTransform`은 모드별 색 추첨,
`TaikoSessionBuilder`는 판정/스크롤/박 컴파일을 맡습니다.
`RhythmTimer`는 배속을 포함한 공통 시간 변환,
`GameplayAudioRouter`는 음정 정책과 clip/bus/예약 재생을 맡습니다.
`RhythmTimer` 자체는 0.25배속까지 받지만 플레이의 `PlayOptions.accelerate` 검증은 0.5~2.0입니다.
`PlayOptionsPanel`은 플레이 옵션 편집·검증·닫기 적용·Reset과 네이티브 입력 수명,
그 Submodules/PlayOptionsLayout은 세 열과 펼침 좌표를 소유합니다. 공용 `UiModal`은 막·창·제목·바닥 버튼·오류 줄과
모달 부품(밑줄 입력칸·스위치·밑줄 탭)을 그립니다. `HpGaugeKind`는 고를 수 있는 게이지와 클리어 기준 목록입니다.
`ValueDialog`는 다른 기존 텍스트 대화상자를 담당합니다.
`RecordFilter`는 입력 검증·줄 스위치·내부 조건 텍스트 조합, `RecordFilterPanel`은 임시 편집/적용/취소 UI,
`PlayRecordStore`/`RecordCondition`은 SQLite 저장/제한된 조건식,
`SongSelectRecords`는 비동기 페이지 게시와 기록칸 표현을 맡습니다.

BGM PCM 변환은 엔진의 backend-neutral PrepareTimeStretch를 사용하며,
고정한 [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch)의
MIT 라이선스와 Linear 라이선스를 EXE 옆 ThirdPartyNotices에 배포합니다.
