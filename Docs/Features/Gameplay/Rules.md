# 타이머·판정·노트 규칙

플레이 시간, 판정 범위, 포커스, 노트 종류별 입력 규칙과 정확도 계약이다.
결정: [TIME-01](../../Design/Decisions.md#time-01-시간과-입력), [GAME-01~04](../../Design/Decisions.md#game-01-rpg-포커스),
[GAME-06](../../Design/Decisions.md#game-06-한-레인의-롱노트-겹침). 포커스·POOR·Buzz를 바꾸기 전에 그 결정을 확인한다.

- 규칙·노트: `YOUMU.Rhythm/Note/Submodules`(`RuleBasedNote`, `INoteRule.h`, `NoteTypes.h`, `NoteSoundPolicy.h`).
- 포커스·판정 범위·시간: `YOUMU.Rhythm`의 `Lane`, `AccuracyRange`, `RhythmTimer`. 세션·집계: `YOUMU.Modes`의 `PlaySession`.
- Taiko 조립: `YOUMU.Modes/Taiko/Submodules`의 `TaikoChartReading`(YMP를 시각으로), `TaikoSessionBuilder`,
  `TaikoNoteKinds`(일반), `TaikoLongNoteFactory`(롱노트).
- 검증(`YOUMU.Rhythm.Tests`): `RhythmCoreTests`, `AccuracyTests`, `JudgementSequenceTests`, `RollFocusTests`, `TaikoModeTests`,
  `TestJudgementRegression`([Debugging](Debugging.md)).

## 롱노트 겹침과 유지 입력

Taiko는 한 레인에서 롱노트가 겹치지 않는다([GAME-06](../../Design/Decisions.md#game-06-한-레인의-롱노트-겹침)).

- tail은 같은 종류의 가장 먼저 열린 head와 짝짓는다.
- 시각상 가장 앞 롱노트를 남기고, 시작이 그 끝 이하(끝=시작 포함)인 롱노트를 끝 줄과 함께 지운다.
- 남은 롱노트의 끝과 같은 시각(us)의 일반 노트는 플레이한다(`LongNotePlace::AtEnd`). 미리듣기에도 나온다.
- 지운 롱노트, 남은 롱노트 안이나 끝 시각의 일반 노트, 짝 없는 tail, 닫히지 않은 head는 `ModeLoadResult::diagnostics`에
  원래 파일·행의 Warning을 남긴다. 유효 노트의 플레이 결과는 그대로다.
- 새 배치가 겹치는 노트를 대체하는 규칙은 [Taiko 에디터](../ChartEditor.md) 소유다.

유지 입력:

- `PlaySession`이 mapped 물리 키를 모두 소유하고, 입력 직후 그 action의 유지 여부를 노트에 넘긴다.
- 같은 action에 키가 여럿이면 마지막 키를 놓아야 유지가 풀린다. Buzz 시작 전에 눌린 보조 키도 유지에 든다.
- rewind는 action이 같아도 물리 키별 snapshot과 전이를 복원한다.
- Lane은 입력 timestamp 전에 완전히 만료된 노트를 이전 유지 상태로 처리한 뒤 다음 노트를 판정한다.
  렌더 시각이나 그 입력 뒤의 key snapshot으로 과거 tick을 판정하지 않는다.

## 한 개의 타이머

`RhythmTimer` 하나가 QPC와 리듬 시간을 잇고, `AnchorDspClock`이 같은 리듬 시간을 오디오 장치 sample clock에 잇는다.

- 배경음악과 미래 시각에 예약할 음(BMS 등)은 이 변환을 쓴다.
- 입력 히트사운드는 QPC timestamp로 판정한 직후 즉시 재생한다(DSP 예약 없음). 이유: QPC와 DSP clock의 드리프트가
  입력음 지연으로 쌓이지 않게 한다.
- 일시정지 중에도 DSP clock은 흐르므로, 재개할 때 현재 리듬 시각과 현재 DSP clock을 다시 anchor한다.

엔진의 DSP clock 읽기는 둘이며 용도가 다르다.

| 읽기 | 뜻 | 용도 |
| --- | --- | --- |
| `AudioSystem::CaptureClockSnapshot().dspClock` | mixer block 계단을 없앤 추정값. 한 mixer 안에서 줄지 않음 | QPC와 짝짓기: 기준점(`AnchorDspClock`)을 잡을 때와 그 기준점으로 재생 위치를 읽을 때 함께 쓴다(같은 시계라야 다시 잡아도 위치가 튀지 않음) |
| `AudioSystem::DspClock()` | mixer가 실제로 섞은 위치(날값) | "예약 시각을 mixer가 지났는가" 비교 |

- 추정값은 날값보다 최대 mixer 주기 절반쯤 앞설 수 있어, 지났는지 비교에 쓰면 아직 울리지 않은 예약을 울린 것으로 본다.
- 미래 예약은 기준점에서 최소 한 mixer 주기(약 10 ms) 뒤다. 음악 시작을 예약하는 플레이·에디터 경로는 20 ms 여유를 둔다.

## 판정과 점수

`AccuracyRange`가 등급별 범위와 점수 보간을 소유한다. 세션이 값으로 갖고(`PlaySession::AddAccuracyRange`) 노트는 `const` 참조로 빌린다.

| 등급 | 판정 레벨 50의 ± 범위 | 범위 안의 점수 |
| --- | ---: | ---: |
| MAX | 4.5 ms | 100 |
| Perfect | 9.5 ms | 100 |
| Great | 23.5 ms | 100 → 90 |
| Good | 54.5 ms | 90 → 0 |
| Bad | 90 ms | 0 |

- 레벨 `L`의 범위는 `50 / L`배다.
- 점수는 판정 경계 사이를 선형보간한다. 예: 레벨 50에서 16.5 ms는 Great 범위의 가운데라 95점이다.
- MAX와 Perfect는 점수가 같고 판정 개수로만 갈린다.

싱코페이션(문법·경계는 [YME](../../Formats/Yme.md)):

- Taiko 세션은 기본과 싱코페이션 전용 `AccuracyRange`를 하나씩 만든다.
- YME Syncopation ON~OFF 안의 노트는 전용 범위를 쓴다. 레벨 배율을 적용한 뒤 모든 반범위에 정확히 10 ms를 더한다.
- 롱노트는 head 위치로 정한다.
- `Exclude=1|2|4`이면 마디 시작 기준 4분/8분/16분음표 격자 위의 노트는 기본 범위를 쓴다. 정확한 유리수 위치로 검사한다.

## Lane과 배드말림 방지

Debug/Release 공통이다([GAME-01](../../Design/Decisions.md#game-01-rpg-포커스)).

- Lane은 노트를 시간순으로 안정 정렬하고 가장 앞의 미처리 노트에 우선권을 준다.
- 포커스는 입력 전에 시간으로 갱신한다. 현재 노트가 late Bad이고 뒤의 노트가 Good 이상 범위에 들면, 입력 없이도
  그 첫 후보로 포커스를 옮기고 건너뛴 미처리 노트를 MISS로 확정한다. 입력 색은 후보 선택에 쓰지 않는다.
- Good 후보가 없으면 현재 노트의 전체 판정 범위가 끝날 때까지(끝 시각 포함) 유지한다.
- 후보마다 실제 범위를 쓰므로 Syncopation 추가 범위도 반영한다.
- 목표 횟수를 다 채운 Roll·BigRoll은 뒤의 노트가 Good 범위에 드는 시각에 Completed가 되고 포커스를 넘긴다. 입력이 없어도 같고,
  후보를 찾는 방법은 위와 같다(뒤 노트가 롱노트여도 head 시각 기준의 Good 범위).
  - 판정 글자·콤보·HP·정확도는 그 시각에 확정된다. 화면에는 테일까지 그린다(TickRoll의 조기 완료와 같음).
  - 뒤 노트가 롱노트면 head 전의 입력은 판정 없이 거부되고, Roll의 틱 소리 대신 일반 입력 소리가 난다.
  - 다 채우지 않았거나 뒤에 Good인 노트가 없으면 테일까지 Roll이 받는다.
- 그 밖의 진행 중인 롱노트 몸통은 건너뛰지 않는다(테일 종료·틱 규칙 유지).
- 같은 시각의 입력 경로도 같은 갱신을 쓰고, 확정한 MISS를 되풀이하지 않는다.
- early Bad 입력은 포커스를 유지한다([BAD 복귀](#bad-복귀-판정)).
- 겹친 노트의 성공 입력은 한 번에 하나다.

`TaikoMode`는 Don, Kat, BigDon, BigKat, Purple, Roll, TickRoll, Balloon, DengDeng, Buzz를 모두 **한 Lane**에 넣는다.
long-note head를 받은 뒤 일치하는 tail을 받을 때까지 같은 Lane의 중복 head와 일반 Down은 무시한다. tail과 같은 시각의 일반 Down은
줄 순서와 상관없이 플레이한다([롱노트 겹침](#롱노트-겹침과-유지-입력)).

## 교체 가능한 노트 규칙

`RuleBasedNote`가 `INoteRule`과 `INoteSoundPolicy`를 조합한다. 새 노트는 대개 새 `INoteRule`만 주입해 더한다.

| 규칙 | 노트 |
| --- | --- |
| `TapInputRule` | 한 번 누르는 노트 |
| `CountedHitInputRule` | 큰 노트처럼 횟수가 필요한 노트 |
| `SequenceInputRule` | 제한 시간 안에 순서가 필요한 노트. `allowAnyOrder`는 보라 노트의 동·캇 각 1회를 순서 없이 받음 |
| `HoldInputRule` | 시작 판정, held 상태, tick을 갖는 롱노트(Buzz) |
| `DrumRollInputRule` | 구간 안의 반복 입력을 받는 드럼롤 |
| `TickRollInputRule` | 각 틱을 Good 범위에서 한 번만 받는 속도 제한 드럼롤(시작 판정 있음) |
| `TimedSequenceInputRule` | Balloon의 반복 Don, DengDeng의 Don/Kat 교대(제한 시간·필요 횟수) |

Roll/BigRoll/Balloon/DengDeng:

- 헤드 타이밍 판정과 시작 입력이 없다. `RuleBasedNote::Preview`는 HitCount 목표에서 Unjudged를 돌려준다.
- 시작~종료 시각 안의 입력과 타격수만 본다. 늦게 시작해도 종료 전에 요구 횟수를 채우면 100%, 모자라면 횟수 비율이다.
- 헤드 판정 문구·오차 마커·타이밍 통계가 없고 키빔은 흰색이다. 끝날 때의 글자는
  [Presentation](Presentation.md#판정-인디케이터와-판정-글자), 결과의 OK/MISS는 [Results](Results.md)다.

DengDeng 교대(Balloon은 동만 받는다):

- 첫 유효 입력은 동·캇 모두 받고 그 색이 교대의 시작이다. 그 뒤로는 마지막 인정 입력과 다른 색만 받는다.
- 같은 색의 반복 입력은 Unjudged로 거부한다. POOR·오차 마커가 없고 카운트·점수·다음 요구 색도 그대로다.
- 구간 밖 입력과 키 해제는 첫 색을 정하지 않는다.
- Reset은 카운트와 교대 상태를 초기로 돌린다.

보라 노트의 기본 히트사운드는 수락한 입력에 맞는 Don/Kat이며 명시적 hitsound도 받는다(게임별 라우터 경유).

## 큰 노트와 Max Stroke

Max Stroke 1이면 큰 동·큰 캇은 **그림만 큰 일반 노트**다([GAME-02.16](../../Design/Decisions.md#game-02-판정과-정확도)).

- 판정(early·늦은 BAD, POOR, 복귀, MISS), 콤보·정확도·점수·HP, 히트사운드, 결과 집계가 Don/Kat과 같다. 결과의
  [노트 그룹](Results.md)도 `Notes`다.
- 두 번째 손의 누름은 따로 다루지 않는다. Don/Kat을 친 뒤의 누름과 같다.
- 세션을 만들 때 한 번 정한다(`ITaikoNoteKind::OneStrokeType`). 판정 중에는 옵션을 읽지 않는다.
- 보라·Buzz·롤·풍선·뎅뎅과 Max Stroke 2~4는 그대로다.
- 이 문서의 '큰 노트' 판정 규칙은 두 번 치는 큰 노트(Max Stroke 2~4와 보라)를 말한다.

## 노트별 정확도와 세션 집계

- `RuleBasedNote`가 `NoteAccuracy`를 갱신하고 Completed/Missed에서 `NoteProcessResult::finalizedAccuracies`로 한 번만 내보낸다
  (히트사운드·키빔용 개별 `JudgementResult`와 별개).
- `PlaySession`은 논리 노트마다 같은 가중치로 평균한다.
- `AccuracyScore`는 0.000001 퍼센트 포인트를 1로 적는 정수다(100% = 100,000,000). 판정 입력과 논리 노트의 최종 점수는
  퍼센트 소수 6자리 아래를 버린다(1/3 = 33.333333%). 세션·결과 평균도 정수 합을 나눠 같은 정밀도로 버린다.
- 완료 전 노트는 누적 평균에서 빠지고, MISS 확정 노트는 부분 점수 또는 0점으로 든다. `Reset()`은 집계를 모두 초기화한다.
- 플레이 HUD 정확도는 처리된 노트의 평균, [Result](Results.md) 정확도는 미처리 0점을 포함한 전체 채보 평균이다.
  화면에는 [둘째 자리까지 버려](Presentation.md#노트-스크롤과-자산) 보인다.
- 정수 SCORE는 확정 정확도 단위 합을 전체 유효 논리 노트 수로 나눈 값이다.

| 노트 | 최종 정확도 |
| --- | --- |
| Don/Kat | 선형 보간 타이밍 정확도 |
| BigDon/BigKat/Purple | `(1타 정확도 + 2타 정확도) / 2`. 한쪽을 놓치면 MISS로 전체 0 |
| Roll/BigRoll/Balloon/DengDeng | `min(타격수 / 목표 타격수, 1)`. 시간 초과에도 부분 점수 보존 |
| TickRoll/BigTickRoll | `성공 틱 / 전체 틱`. 시작점도 틱이며 Good 이내면 1, 아니면 0 |
| Buzz | `시작 정확도 × 0.5 + 시작점 이후 유지 틱 비율 × 0.5` |

일반·큰·보라 노트가 BAD·POOR로 처리되면 최종 정확도는 0이다([BAD 복귀](#bad-복귀-판정)).

### Buzz

- 헤드가 BAD·POOR(복귀 포함)이면 헤드 정확도만 0으로 확정하고 몸통의 1/2 가중치는 남긴다.
  헤드가 처리된 뒤에는 헤드 타이밍을 다시 판정하지 않는다.
- 필요한 색과 반대 색이 함께 눌렸거나 반대 색만 눌린 몸통 틱은 `TickRejected`로 확정한다. **처리하지 못한 틱**일 뿐이다:
  POOR 글자·POOR 개수·즉시 콤보 초기화가 없고, 다른 틱과 확정된 헤드를 바꾸지 않는다.
  반대 색의 모든 물리 키를 놓은 뒤의 틱부터 다시 성공할 수 있다.
  예: 헤드 MAX, 몸통 9틱 중 4~6번만 실패하면 83.333333%(0.5 + 6/9 × 0.5).
- 헤드가 GOOD 이상인데 몸통 틱을 하나도 처리하지 못하면 헤드 점수(1/2)는 남지만 MISS로 세고 콤보를 끊는다.
- 헤드는 별도 시작 판정이며 몸통 틱에 겹쳐 넣지 않는다. 종료 시점은 테일 시각이고 테일에서도 held 상태로 판정한다.
  테일과 같은 시각에 키를 놓으면 그 틱은 실패다.
- 틱 간격보다 짧아 몸통 틱이 없으면 시작 판정만 쓴다.
- 입력 시각 이전의 틱은 이전 held 상태로, 입력과 같은 시각의 틱은 바뀐 상태로 판정한다.

### 틱 격자 (TickRoll/BigTickRoll, Buzz)

- 헤드 기준 한 박자 틱 격자이며 테일까지 포함한다. 테일이 간격에 정확히 맞을 때만 마지막 틱을 더한다
  (us 반올림으로 맞은 경우는 더하지 않음). 테일 틱도 성공률의 분모와 처리 틱 수에 든다.
- 음수 delay로 무효가 된 틱은 테일에서도 뺀다.

### TickRoll/BigTickRoll

- 각 틱은 그 노트 `AccuracyRange`(JudgeLevel·판정 폭 옵션·싱코페이션 반영)의 GOOD 반폭 안에서 한 번만 받는다.
  반폭은 `50 / JudgeLevel`배다(50은 54.5 ms, 25는 109 ms).
- 입력은 아직 처리되지 않은 가장 이른 틱에만 맞춰 본다. 그 틱 범위보다 이른 Press는 버린다.
- 마지막 틱이 처리되기 전에는 노트를 끝내지 않는다. 만료 시각은 테일과 `마지막 틱 + GOOD 반폭` 중 늦은 쪽이고,
  테일에 놓인 마지막 틱도 늦은 쪽 범위 전체를 받는다.
- 마지막 틱이 남은 채 테일이 지나면 그 범위의 늦은 끝에서 남은 틱을 놓침으로 확정한다. 그 사이의 입력은 다음 노트 범위와
  겹쳐도 TickRoll의 마지막 틱이 받는다.
- 모든 틱이 정해지면(받음·놓침) 테일 전이라도 그 시각에 노트가 끝나고 포커스가 다음 노트로 간다. HP·콤보 반영도 그만큼
  빨라지지만 값은 같다.
- 화면은 끝난 TickRoll도 테일까지 그린다.

## BAD 복귀 판정

BAD는 타이밍이 틀린 처리, POOR는 동작이 틀린 처리다([GAME-03](../../Design/Decisions.md#game-03-poor)).
맞는 동작이 BAD 범위에 들면 BAD(early·늦은), 판정 범위 안에서 동작이 틀리면 POOR다.
POOR는 BAD의 한 종류이며 POOR가 된 노트의 결과는 POOR 하나다. early BAD는 배드말림을 막으려고 포커스만 유지할 뿐
BAD 처리다([GAME-05.1](../../Design/Decisions.md#game-05-bad-복귀-판정)).

- BAD·POOR 처리된 논리 노트는 최종 정확도 0이고 콤보를 더하지 않는다. 큰 노트는 한 타격만 BAD·POOR여도 노트 전체가 0이다.
- 콤보·HP는 노트 처리가 완전히 끝났을 때 한 번 반영한다.
- 판정 개수는 타격마다 세되, 큰 노트(Purple 포함)만 노트가 끝날 때 하나를 센다: POOR와 BAD 중 먼저 판정된 쪽, 둘 다 없으면
  두 타격 평균 점수의 등급(`NoteAccuracy::averageGrade`, [GAME-02.11](../../Design/Decisions.md#game-02-판정과-정확도)). 일반 노트도 POOR와 BAD 중 먼저 판정된 쪽이다.
- 큰 노트를 한쪽만 치고 다른 쪽을 놓치면 MISS 하나, 정확도 0, HP는 MISS 감소다. Retire로 끝나도 MISS다.
- 키 해제(`InputEdge::Released`)와 판정 범위 밖 입력은 BAD·POOR를 만들지 않는다.
- Reset·되감기는 입력 이력에 맞춰 이 상태를 초기화하거나 재구성한다.

| 상황 | 판정 글자 | 판정 개수 | 정확도·점수 | HP | 콤보 |
| --- | --- | --- | --- | --- | --- |
| early BAD 입력(노트는 남음) | BAD | 아직 안 셈 | 미확정 | 감소 대기 | 끝날 때 0 |
| 그 노트를 다시 쳐 GOOD~MAX(BAD 복귀) | 등급 글자 + 아래가 보라로 물든 판정 글자 | BAD 1 | 노트 0 | BAD 감소 | 0 |
| early BAD 상태로 놓침 | 추가 글자 없음 | BAD 1(MISS 아님) | 0 | 감소 | 0 |
| POOR 입력 | 누를 때마다 POOR(적색 키빔) | 노트당 POOR 1(연타해도 1) | 미확정 | 변화 없음 | 끝날 때 0 |
| early BAD 뒤 POOR 입력 | 누를 때마다 POOR(적색 키빔) | 안 셈, 노트가 끝나거나 Retire되면 BAD 1 | 0 | 감소 | 0 |
| POOR 뒤 맞는 색을 BAD 범위로 누름 | BAD | 안 셈(노트는 계속 기다림) | 미확정 | 변화 없음 | 끝날 때 0 |
| POOR 뒤 놓침 | 추가 글자 없음 | POOR 1만(MISS 아님) | 0 | 감소 | 0 |
| POOR 뒤 다시 쳐 GOOD~MAX(POOR 복귀) | 등급 + 보라 | POOR 1만(더 세지 않음) | 0 | 감소 | 0 |
| 늦은 BAD | BAD | BAD 1 | 0 | 감소 | 0 |

early BAD:

- 타이밍을 판정하는 노트(`NoteAccuracy::JudgesTiming`: 일반·큰·보라 노트, 머리를 치기 전의 Buzz)에만 있다.
  롤·풍선·뎅뎅·틱롤 머리 앞의 누름은 등급 없이 거부한다(BAD·POOR·글자·적색 키빔 없음).
- 누르는 입력만이다(앞 노트를 친 키를 떼는 시각이 다음 노트의 early BAD 구간에 자주 든다). 떼는 입력의 `InputRejected`
  이벤트는 남지만 결과 수집기·HP·판정 글자·키빔은 누르는 입력(`keyPressed`)만 읽는다. 큰 노트의 두 키, 주 키·보조 키 교대,
  다른 색 키를 떼는 경우도 같다.
- early BAD 뒤의 POOR는 세지 않는다(Buzz 머리 포함).

큰 노트·보라·Buzz 머리:

- 큰 노트·보라도 일반 노트와 같은 [포커스 규칙](#lane과-배드말림-방지)을 따른다(BAD 범위 끝까지 기다림, 늦은 BAD에서 뒤 노트가 GOOD이면 넘어감).
- GOOD 이상만 받는다. 늦은 BAD 범위의 맞는 색 누름은 타격이 아니라 early BAD처럼 기록된다(`IsLateBad`,
  `RuleBasedNote`가 `RecordEarlyBad`로 기억). 노트는 그때부터 BAD이고, 더 받지 못하고 놓쳐도 MISS가 아니라 BAD 하나다.

POOR:

- 다른 색 키를 누르면 BAD 범위 안에서는 앞(early BAD 구간)이든 뒤(늦은 BAD 구간)든 POOR다. BAD 범위 밖의 다른 색 입력은
  판정하지 않는다. 맞는 색의 늦은 BAD는 BAD 타격이다.
- 다른 색인지는 `RuleBasedNote::IsWrongPress`가 정한다(같은 키를 노트 시각에 눌러도 규칙이 받지 않는가: 색, 보라 노트의 타격 순서).
  거부 이벤트에 `wrongPress`가 붙고, Lane은 이 입력을 early BAD로 처리하지 않는다.
- `IsPoor`(Good 이내 거부 또는 `wrongPress`)가 POOR의 유일한 판정이다.
- POOR가 된 노트는 GOOD 이상만 받는다(`RuleBasedNote::WaitsForGoodAfterPoor`). 그 노트 앞 BAD 범위의 누름은 early BAD로
  기록하지 않고, 뒤 BAD 범위의 맞는 색은 받지 않고 거부한다. 둘 다 판정 글자만 보이고 아무것도 세지 않는다.
- POOR를 연타해도 개수는 1이고 적색 키빔과 글자는 매번 보인다. 그 노트의 뒤 타격과 놓침은 세지 않는다.

표시와 기록: 결과 수집기·HP 게이지·판정 글자는 이벤트의 표시만 읽는다(`NoteTypes.h`). 복귀 타격에 `recovery`, early BAD 상태로 놓친
`Missed`에 `leftAtEarlyBad`, POOR 뒤 놓친 `Missed`에 `leftAtPoor`, 완료 정확도에 `rejectedTiming`이 붙는다.
타이밍 오차 표본은 복귀 입력의 실제 시각을 쓴다.
