# YMP 패턴·노트

패턴(난이도 하나)의 메타데이터·난이도 값·타이밍·노트다. 위치·BPM 문법은 [Timing](Timing.md), 효과는 [YME](Yme.md)다.

YMP에는 곡(YMM)을 가리키는 항목이 없다. `Songs/<곡 폴더>/Chart/<차트 세트>/`의 YMP는 그 곡 폴더 `Music`의 YMM에
속한다([곡 폴더 배치](../Features/Assets.md#곡-폴더-배치)).

섹션은 `[Metadata]`·`[Difficulty]`(`이름: 값`), `[Time Signature]`([Timing](Timing.md)), `[Pattern]`(노트 줄)이다.

### Metadata와 Difficulty

```text
[Metadata]
Effect file: angeldream [long notes test].yme
BG: bg1.png
offset: 0, 0
Pattern Name: Long Notes Test
Romanized Pattern Name:
Pattern Maker 1: 콘파쿠 요우무
Romanized Pattern Maker: Konpaku Youmu
Pattern Maker 2: 사이교우지 유유코
Romanized Pattern Maker 2: Saigyouji Yuyuko
Tags: test,long-note
Pattern Offset: 104
Preview Time: 61234
Base BPM: 180

[Difficulty]
Mode: Taiko
JudgeLevel: 50.00
```

| 필드 | 의미 | 기본값 |
| --- | --- | --- |
| `Version` | [형식 버전](README.md#형식-버전). 1만 허용한다 | 1 |
| `Effect file` | YMP 폴더 기준 YME 경로. 같은 이름 YME를 자동으로 찾지 않는다 | 없음 |
| `BG` | 곡 폴더의 `BG` 폴더 기준 그림 경로. 절대 경로와 `..`는 오류 | 화면의 기본 바탕 |
| `offset` | 배경 중심의 `x, y` 이동. 엔진 2D 논리 좌표(기준 높이 720), +X 오른쪽·+Y 위. 유한해야 한다 | `0, 0` |
| `Pattern Name` | 곡 선택에 보이는 패턴 이름 | |
| `Romanized Pattern Name` | 패턴 이름의 로마자 표기. `Pattern Name` 바로 아래 줄. 비울 수 있다 | 빈 값 |
| `Pattern Maker ...` | `Pattern Maker`로 시작하는 줄마다 제작자 하나. 첫 제작자가 대표다. 번호는 읽지 않고 줄 순서가 순서다. `Pattern Maker Count`는 읽지 않는다 | |
| `Romanized Pattern Maker`, `Romanized Pattern Maker ...` | 그 제작자의 로마자 표기. 제작자 줄 바로 아래 줄. 비울 수 있다([제작자의 로마자 줄](#제작자의-로마자-줄)) | 빈 값 |
| `Tags` | 쉼표로 구분한 태그. 빈 `Tags:`는 빈 태그 하나로 읽히므로 태그가 없으면 저장할 때 줄을 쓰지 않는다 | 없음 |
| `Pattern Offset` | 패턴 오프셋(ms, 유한 실수). 양수면 모든 노트가 늦어진다 | 0 |
| `Preview Time` | 곡 선택 미리듣기가 시작·반복하는 위치. 음원 시작부터의 ms, 0 이상 정수. 채보 시간(`Pattern Offset`)과 무관 | 없음(처음부터) |
| `Base BPM` | 최초 BPM. 0보다 커야 한다 | 120 |
| `Mode` | 플레이·에디터 진입에 필요한 모드. 지금은 `Taiko`뿐. 빈 값을 Taiko로 보지 않는다 | 없음 |
| `JudgeLevel` | 판정 폭 레벨 1.00~100.00, 0.01 단위. 클수록 판정이 좁다 | 50.00 |
| `HP` | 예전 파일의 줄. 값과 상관없이 무시하고(진단 없음) 저장할 때 쓰지 않는다 | |

- `Preview Time`이 음수이거나 정수가 아니면 Warning이고, 그 패턴은 위치 없이 읽는다(catalog에서 빠지지 않음).
  빈 값은 없음과 같다. 여러 줄이면 마지막 줄이 정한다(잘못된·빈 줄이면 위치 없음).
  저장은 값이 있을 때만 `Pattern Offset` 아래에 쓴다. 쓰는 곳: [곡 선택](../Features/SongSelect.md#미리듣기와-타이틀-플레이어).
- `JudgeLevel`은 정수 표기도 읽고 저장은 소수 둘째 자리 고정이다. 범위 밖, 소수 셋째 자리, NaN·무한대는 오류다.
- 로마자 줄은 [YMM과 같은 규칙](Ymm.md#로마자-줄과-표시)으로 보인다. 로마자 표시에서 줄이 비어 있으면 난이도명과
  제작자를 적힌 그대로 보인다(다른 제작자가 대신하지 않음). 저장할 때 로마자 줄은 비어 있어도 쓴다.
- 알 수 없는 항목은 Warning이다(예전 파일의 `Music metadata:` 포함, 에디터 저장 때 사라짐).
- 숫자 형식이 잘못된 YMP, 지정한 YME가 없거나 잘못된 YMP는 진단을 남기고 catalog에서 그 패턴만 빠진다.
- 배경 그림은 선곡·로딩·플레이·리절트의 전체 배경이다. 크기와 오프셋 적용, 그림이 없거나 디코드에 실패할 때 화면마다
  보이는 바탕은 [배경 배치](../Features/Gameplay/Presentation.md#키빔과-배경)를 따른다. 시간·판정에는 영향이 없다. BGA·MP4 등은 미정이다.

### 제작자의 로마자 줄

제작자마다 이름 줄 바로 아래에 한 줄을 쓴다. 첫 제작자의 줄에는 번호가 없고, 둘째부터는 이름 줄과 같은 번호를 쓴다.

| 줄 | 누구의 것 |
| --- | --- |
| `Romanized Pattern Maker`(번호 없음) | 첫 제작자. 줄이 어디에 있어도 같다(맨 위에 두던 예전 파일도 이 규칙으로 읽는다) |
| `Romanized Pattern Maker 2` 등 | 바로 앞에 나온 제작자 줄의 제작자. 번호의 숫자는 보지 않는다 |

- 빈 줄은 없는 것과 같다.
- 한 제작자에 두 번 나오면 먼저 나온 것을 쓰고, 번호 붙은 줄 앞에 제작자 줄이 없으면 버린다. 둘 다 Warning이고
  다른 제작자에게 붙이지 않는다.
- 제작자 줄 없이 번호 없는 줄만 있으면 이름이 빈 제작자의 로마자로 남긴다(저장해도 사라지지 않음).
- 제작자가 없으면 저장할 때 빈 `Romanized Pattern Maker` 줄만 쓴다.

### HP 게이지

결정: [HP-01](../Design/Decisions.md#hp-01-hp-게이지), [HP-02](../Design/Decisions.md#hp-02-hp-구조).

YOUMU HP 게이지 세트의 게이지는 네 가지이고 [Play options](../Features/Gameplay/PlayOptions.md)에서 고른다. 기본은 Floating이다.
채보가 정하는 HP 값은 없다.

| | Easy | Normal | Hard | Lunatic |
| --- | --- | --- | --- | --- |
| 시작 | 30% | 30% | 100% | 100% |
| 노트 하나의 회복 | `180%p / N` | `180%p / N` | 0.225%p | 0.18%p |
| 노트 하나의 감소 | `1695%p / N` | `2820%p / N` | 9%p | 18%p |
| 성공 | 끝났을 때 60% 이상 | 끝났을 때 60% 이상 | 0%가 되지 않음 | 0%가 되지 않음 |
| 0%가 되면 | 계속하고 회복할 수 있다 | 계속하고 회복할 수 있다 | 끝난다. 회복하지 않는다 | 끝난다. 회복하지 않는다 |

- `N`은 필터링 뒤 실제 세션에 만들어진 논리 노트 수다. HP는 0~100%로 제한한다.
- Easy·Normal은 노트 수로 나누므로 고르게 놓친 비율이 같으면 채보 길이와 상관없이 결과가 같다. Normal은 5%, Easy는 8%까지 성공한다
  (노트 1200개에서 Normal 60개, Easy 96개).
- Hard·Lunatic은 노트 수와 상관없다. 놓친 노트 하나를 Hard는 40개, Lunatic은 100개로 회복한다.
- 30% 이하에서 감소를 줄이는 규칙은 없다.

Floating은 네 게이지를 함께 계산한다.

| 때 | 동작 |
| --- | --- |
| 노트가 남은 동안 | Lunatic을 보인다. 0%가 되면 Hard, Hard도 0%가 되면 Normal을 보이고 그 뒤에 Easy를 겹쳐 보인다. 바뀐 뒤의 값은 처음부터 계산해 온 그 게이지의 값이다 |
| 마지막 노트가 확정된 뒤 | 결과가 될 게이지 하나만 보인다 |
| 끝났을 때 | 성공한 것 가운데 가장 높은 게이지(Lunatic > Hard > Normal > Easy)가 결과다. 모두 실패하면 Easy의 실패다 |
| 결과 화면·기록 | 결과가 된 게이지의 값과 곡선, 그 게이지의 램프 |

Floating이 아닌 Hard·Lunatic이 0%가 되면 남은 노트를 모두 MISS로 확정하고 그 자리에서 끝낸다. 결과 화면으로 가고 실패로 기록한다
(`Completed`이고 `Cleared`가 아님). 음악은 그 자리에서 멈춘다. 일시정지 메뉴나 Rewind로 HP가 꺼진 플레이는 끝내지 않는다.

판정별 증감은 모든 게이지가 같은 몫을 쓴다(`w`는 그 입력이 노트에서 차지하는 가중치, 회복·감소는 위 표의 값):

| 판정 | 변화 |
| --- | --- |
| MAX·PERFECT·GREAT, 등급 없는 성공 입력·틱 | `+ 회복 × w` |
| GOOD | `+ 회복 × w × H`, `H = clamp((tB - \|오차\|) / (tB - tG), 0, 1)` |
| BAD·POOR·MISS | `- 감소 × w` |
| 처리하지 못한 연타·틱 | 변화 없음 |

- `tG`·`tB`는 GREAT·GOOD의 바깥 경계다(레벨 50에서 23.5·54.5ms). 빠른 타격과 늦은 타격이 같다.
- 가중치는 [노트별 정확도](../Features/Gameplay/Rules.md#노트별-정확도와-세션-집계)와 같고 논리 노트마다 합이 1이다.
  - 큰 노트: 두 입력이 1/2씩. 한쪽을 놓치면 MISS만큼 감소한다.
  - Roll·BigRoll·Balloon·DengDeng: 회복 × (인정 입력 / 목표 입력, 최대 1).
  - 틱형 노트: 틱마다 그 노트 정확도의 몫.
  - Buzz: 헤드 1/2, 몸통 틱 전체 1/2(몸통 틱이 없으면 헤드만). 회복량은 회복 × `(0.5 × H + 0.5 × T)`이고
    `T`는 몸통 틱 성공 비율이다. 예: 헤드 MAX, 9틱 중 6틱 성공이면 `0.5 × 1.0 + 0.5 × (6 / 9)`.
- 반영 시점: 큰 노트와 롤은 노트가 끝난 뒤, 틱은 결과가 확정될 때마다.
- POOR와 early BAD는 발생한 순간에는 HP를 바꾸지 않는다. 타이밍 판정 노트에 POOR·early BAD·늦은 BAD가 있었으면 뒤에
  바르게 쳐도 노트 완료 때 정확도 0과 BAD(MISS와 같은 양) 감소를 반영한다
  ([BAD 복귀](../Features/Gameplay/Rules.md#bad-복귀-판정)). 기다리는 이유는 배드말림 방지다.
- Buzz 헤드 판정은 확정되면 이후 입력에 바뀌지 않는다. 헤드의 BAD·POOR는 헤드에만 적용한다. 몸통 틱을 하나도 처리하지
  못하면 몸통 가중치(1/2)만큼 감소한다.
- Buzz에서 올바른 색을 누른 채 틀린 색도 누르고 있는 동안의 틱은 미처리다(회복·추가 감소 없음, POOR 아님). 틀린 색을
  놓으면 이후 틱은 다시 처리된다.
- 유효 노트가 없는 채보는 일반 플레이 진입을 막고(에디터 미리보기·테스트만 허용) HP를 계산하지 않는다.
- 일시정지 메뉴나 Rewind를 쓰면 그 시도의 HP가 꺼지고 Retry만 새로 시작한다
  ([Pause](../Features/Gameplay/Pause.md#hp리플레이와-기록의-연동-계약)). Floating의 네 게이지도 함께 꺼진다. Debug 전용 정지는
  예외이며, Debug 뒤로 탐색은 대상 시각까지 다시 적용해 값과 이력을 복원한다.
- 표시는 스킨 부품 6개(`Hud.HpGauge.Frame/FillLow/FillClear/Fill/ClearMarker/Lock`)다([HP 게이지 표시](../Design/UI.md#hp-게이지-표시),
  `GameplayHpView`). 곡선은 [리절트](../Features/Gameplay/Results.md#hp-곡선과-사용-요약)에 나온다.

소유(`YOUMU.Rhythm/Gauge`):

| 부품 | 책임 |
| --- | --- |
| `HpNoteShares` | 노트마다 회복·감소의 몫(위 표의 `w`·`H`)을 한 번만 계산한다 |
| `IHpGauge`: `ClearLineHpGauge`(Easy·Normal), `LastingHpGauge`(Hard·Lunatic) | 몫을 받아 자기 퍼센트와 곡선만 바꾼다. 숫자는 `HpGaugeDescriptions` 표 한 곳에 있다 |
| `IHpGaugeSet`: `YoumuHpGaugeSet` | 게이지 세트의 규칙: 고를 게이지, 함께 계산할 게이지, 보일 게이지, 결과가 될 게이지. 상태가 없다. 세트의 목록은 `HpGaugeSets.cpp`다([HP-02.7](../Design/Decisions.md#hp-02-hp-구조)) |
| `PlayHp` | 한 플레이의 HP. 세트에 물어 보일 게이지(`Shown`)와 결과가 될 게이지(`Judged`)를 정하고, 보인 것의 이력(`ShownHistory`)을 갖는다 |

플레이 Scene이 `PlayHp`를 소유하고 세션이 빌려 판정 결과를 넘긴다(`PlaySession::SetHp`).
게이지를 계산하기 전의 기록은 `HpGaugeKind::Legacy`(시작 0%, 60% 이상 성공)로 읽고 다시 계산하지 않는다.
검증: `Tests/Rhythm/Submodules/HpGaugeTests.cpp`, `SongCatalogTests.cpp`, `Tests/Presentation/GameplayJudgementTests.cpp`,
`GameplayPauseTests.cpp`.

### 일반 노트와 롱노트

```text
N/D,KeyType,ActionType,HitSound,ExtraData...
```

- 앞의 세 칸은 필수다. `HitSound`를 비우고 옵션만 쓰려면 쉼표를 하나 더 둔다: `0/4,12,1,,TickDivision=16`.
- `HitSound`는 [YME `[HitSounds]`](Yme.md#히트사운드와-볼륨) 표의 인덱스이며 YME의 시각별 기본값보다 우선한다. 표는
  YME에만 둔다. YMP에 `[HitSounds]` 항목을 쓰면 로드 오류다.
- `ActionType`: `0` 일반 입력, `1` 롱노트 시작, `2` 롱노트 끝.
- 끝 줄은 같은 `KeyType`의 열린 시작 가운데 가장 먼저 열린 것을 닫는다. 시작과 끝 사이의 일반 입력 줄은 Taiko 단일
  Lane 규칙상 무시되고 Warning이 남는다. 끝과 같은 시각의 일반 입력은 줄이 끝 줄의 앞이든 뒤든 플레이되고 Warning이 남는다.
- 한 Lane의 롱노트는 겹치지 않는다([GAME-06](../Design/Decisions.md#game-06-한-레인의-롱노트-겹침)). 겹쳐 적힌 롱노트는
  시각상 앞의 것을 남긴다. 시작이 그 끝 이하(같음 포함)인 뒤 롱노트는 끝 줄과 함께 플레이·에디터 표시·미리듣기에서
  빠지고 시작 줄에 Warning이 남는다. 파일의 줄은 그대로이고 에디터 저장도 지우지 않는다.
- 틱(TickRoll·Buzz의 `TickDivision`)이나 기본 목표 횟수(Roll·Balloon·DengDeng의 `ceil(L × 12)`)를 정확히 계산할 수 없는
  롱노트도 끝 줄과 함께 빠지고 시작 줄에 Warning이 남는다([계산할 수 없는 줄](Timing.md#계산할-수-없는-줄)).
  겹침은 남은 롱노트끼리 본다.

| KeyType | 이름 | 동작 | 시작 줄 옵션(기본값) |
| ---: | --- | --- | --- |
| 1, 2 | Don, Kat | 동 1회, 캇 1회 | |
| 3, 4 | BigDon, BigKat | Good 이내의 동 2회, 캇 2회. [Max Stroke 1](../Features/Gameplay/Rules.md#큰-노트와-max-stroke)은 Don, Kat과 같음 | |
| 5 | Purple | Good 이내 동·캇 각 1회, 순서 무관 | |
| 11, 13 | Roll, BigRoll | 구간 안에서 동·캇 연타. 목표 횟수 이상이면 성공 | `8` 또는 `HitCount=8`(`ceil(L × 12)`) |
| 12, 14 | TickRoll, BigTickRoll | 틱마다 동·캇 입력을 최대 1회 처리 | `TickDivision=16`(16) |
| 15 | Balloon | 구간 안에서 동을 목표 횟수만큼 치면 완료, 파열음 재생 | Roll과 같음 |
| 16 | DengDeng | 구간 안에서 동·캇을 번갈아(첫 입력은 어느 색이든) 목표 횟수만큼 치면 완료 | Roll과 같음 |
| 17 | Buzz | 지정한 동 또는 캇을 누르고 있는 동안 틱마다 처리 | `Action=Don\|Kat`(필수), `TickDivision=16`(16) |

- 옵션 이름과 `Don`/`Kat` 값은 대소문자를 구분하지 않는다. 정수 옵션은 1~1024다.
- `L`은 롱노트의 온음표 길이다(1/4는 3회, 1/7은 2회). `TickDivision`은 온음표를 나누는 수다(16은 16분음표 간격).
- Big은 큰 노트 두께로 그릴 뿐 규칙은 같다.
- TickRoll은 시작점도 틱이다. 각 틱은 현재 `JudgeLevel`의 Good 범위(레벨 50 반폭 54.5ms) 안에서 한 번만 받고 성공·실패만
  본다. 마지막 틱은 테일이 지나도 그 범위 끝까지 받는다.
- Buzz는 시작점을 따로 타이밍 판정하고 이후 틱만 유지 비율의 분모에 넣는다.
- 정확도 계산은 [판정과 정확도](../Features/Gameplay/Rules.md)다.

```text
[Pattern]
0/4,1,0
1/4,11,1,,8
2/4,11,2
--
0/4,17,1,,Action=Kat,TickDivision=16
2/4,17,2
```

코드: `YOUMU.Chart/Parsing/Submodules/PatternParser.cpp`, `Model/Submodules/PatternDocument.h`·`LongNotePairing.*`,
`YOUMU.Modes/Taiko/Submodules/TaikoNoteDefinition.h`·`TaikoNoteOptions.h`·`TaikoLongNoteFactory.cpp`.
