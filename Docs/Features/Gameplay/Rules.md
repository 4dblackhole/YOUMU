# 타이머·판정·노트 규칙

설계 기준: [TIME-01](../../Design/Decisions.md#time-01-시간과-입력),
[GAME-01~04](../../Design/Decisions.md#game-01-rpg-포커스) 및 [GAME-06](../../Design/Decisions.md#game-06-한-레인의-롱노트-겹침).
포커스·POOR·Buzz 변경 전에 각 결정의 조건·예외·재현 사례를 확인합니다.

코드: `YOUMU.Rhythm/Note/Submodules/<규칙명>.*`, `Lane`, `Judgement`, `Time`.
모드 조립: `YOUMU.Modes/Taiko/Submodules/TaikoSessionBuilder`, 종류별 규칙 `TaikoNoteKinds`(일반)·`TaikoLongNoteFactory`(롱노트).
검증: `RhythmCoreTests`, `AccuracyTests`, `JudgementSequenceTests`, `TaikoModeTests`.

Taiko는 한 레인에서 롱노트가 겹치지 않습니다([GAME-06](../../Design/Decisions.md#game-06-한-레인의-롱노트-겹침)).
tail은 같은 종류의 가장 먼저 열린 head와 짝지어지고, 시각상 가장 앞 롱노트를 남기며 시작이 그 끝 이하인(끝=시작 포함) 롱노트를
끝 줄과 함께 지웁니다. 지운 롱노트, 남은 롱노트 안의 일반 노트, 짝 없는 tail, 끝까지 닫히지 않은 head는
`ModeLoadResult.diagnostics`에 원래 파일/행의 Warning을 남깁니다. 유효 노트의 기존 플레이 결과는 유지합니다.
새 배치가 겹치는 노트를 대체하는 규칙은 [Taiko 에디터](../ChartEditor.md)가 담당합니다.
유지 중인 물리 키의 action 목록은 바인딩 설정 시 예약한 버퍼를 재사용합니다.
PlaySession이 모든 mapped 물리 키를 소유하고, 각 입력 직후 해당 action의 유지 여부를
노트에 전달합니다. Buzz 시작 전에 눌린 보조 키도 같은 action의 유지 입력에 포함되며,
rewind는 action이 같아도 다른 물리 키의 snapshot과 전이를 보존해 복원합니다.
한 입력 묶음의 첫 전이 전 상태는 Controller가 최종 Raw Input snapshot에서 역산합니다.
Lane은 입력 timestamp 전에 완전히 만료된 노트를 이전 유지 상태로 처리한 후 다음 노트를
판정합니다. 렌더 시각이나 그 입력 이후의 key snapshot으로 과거 tick을 판정하지 않습니다.

## 한 개의 타이머

`RhythmTimer` 하나가 QPC와 리듬 시간을 연결합니다. `AnchorDspClock`은 같은
리듬 시간을 오디오 장치의 sample clock에도 연결합니다. 배경음악과 BMS처럼
미래 시각에 예약할 음은 이 변환을 사용합니다. 실시간 입력 히트사운드는 QPC
timestamp로 판정한 직후 즉시 재생하며 DSP 미래 예약을 사용하지 않습니다.
별도의 `AudioTimeline`은 필요하지 않으며, 일시정지 후에는 DSP clock이 계속
흘렀으므로 현재 리듬 시각과 현재 DSP clock을 다시 anchor해야 합니다.

엔진에는 DSP clock을 읽는 방법이 둘 있으며 용도가 다릅니다.

- `AudioSystem::CaptureClockSnapshot().dspClock`은 mixer의 block 계단을 없앤 추정값입니다.
  QPC와 같은 순간을 짝짓기에 맞습니다. 기준점(`AnchorDspClock`)을 잡을 때와 그 기준점으로
  현재 재생 위치를 읽을 때는 이 값을 함께 씁니다. 두 값이 같은 시계여야 기준점을 다시 잡아도
  위치가 앞뒤로 튀지 않습니다. 이 값은 한 mixer 안에서 줄어들지 않습니다.
- `AudioSystem::DspClock()`은 mixer가 실제로 섞은 위치(날값)입니다. "예약한 시각을 mixer가
  이미 지났는가"는 이 값과 비교합니다. 추정값은 날값보다 최대 mixer 주기 절반쯤 앞설 수
  있으므로, 그 비교에 쓰면 아직 울리지 않은 예약을 이미 울린 것으로 잘못 볼 수 있습니다.
- 미래 예약은 기준점에서 최소 한 mixer 주기(약 10 ms) 뒤로 잡습니다. 음악 시작을 예약하는
  플레이·에디터 경로는 20 ms 준비 여유를 둡니다.

## 판정과 점수

`AccuracyRange`는 판정 등급별 범위와 점수 보간을 소유합니다. 세션이 범위를 값으로 가지고
(`PlaySession::AddAccuracyRange`), 노트는 `const AccuracyRange&`로 빌립니다. 판정 레벨 50의 반범위는 다음과 같습니다.

| 등급 | ± 범위 |
| --- | ---: |
| MAX | 4.5 ms |
| Perfect | 9.5 ms |
| Great | 23.5 ms |
| Good | 54.5 ms |
| Bad | 90 ms |

레벨 `L`의 범위는 `50 / L`배가 됩니다. 따라서 레벨 100은 정확히 절반입니다.
점수는 판정 경계 사이를 선형보간합니다. 예를 들어 MAX 5 ms=100점,
Perfect 9 ms=90점이면 7 ms는 95점입니다.

Taiko 세션은 기본과 싱코페이션 전용 AccuracyRange를 각각 한 개 만듭니다.
YME의 Syncopation ON~OFF에 속한 노트는 전용 객체를 참조하며, 레벨 배율 적용 후
모든 반범위에 정확히 10ms를 더합니다. 롱노트는 head 위치로 적용 여부를 결정합니다.
`Exclude=1|2|4`이면 마디 시작 기준 4분/8분/16분음표 격자 위의 노트는 기본 객체를
사용합니다. 정확한 유리수 위치로 검사합니다. 문법·경계는 [YME](../../Formats/Yme.md)를 참고합니다.

## Lane과 배드말림 방지

Lane은 노트를 시간순으로 안정 정렬하고 가장 앞의 미처리 노트에 우선권을 줍니다.
RPG의 MoveTargetNote처럼 입력 전에 시간으로 포커스를 갱신합니다. 현재 타이밍 노트가
late Bad이고 뒤의 노트가 Good 이상 범위에 도달하면, 입력 없이도 그 첫 후보로 포커스를
옮기고 건너뛴 미처리 노트를 MISS로 확정합니다. 입력 색은 후보 선택에 사용하지 않습니다.
Good 후보가 없으면 현재 노트의 전체 판정 범위가 끝날 때까지 유지하며 범위 끝 시각도 포함합니다.
후보별 실제 프로필을 사용하므로 Syncopation의 추가 범위도 반영합니다.
롱노트 몸통은 기존 테일 종료·틱 규칙을 유지하며 진행 중 몸통을 건너뛰지 않습니다.
같은 시각의 입력 경로도 같은 포커스 갱신을 사용하고 이미 확정한 MISS를 반복하지 않습니다.
early Bad 입력은 시도만 보고하고 포커스를 유지합니다. 포커스만 유지할 뿐 그 노트는 BAD로 처리됩니다
([BAD 복귀](#bad-복귀-판정)).
겹친 노트의 성공 입력은 한 번에 하나이며, 완료 후 다음 노트는 별도 입력을 기다립니다.
이 규칙은 Debug/Release 공통입니다.

현재 `TaikoMode`는 RPG `PlayScene`과 같은 방식으로 Don, Kat, BigDon,
BigKat, Purple, Roll, TickRoll, Balloon, DengDeng, Buzz를 모두 **한 Lane**에 넣습니다. long-note head를
받은 뒤 일치하는 tail을 받을 때까지 같은 Lane의 중복 head와 일반 Down은
무시합니다. 따라서 종류별 Lane을 따로 두지 않고 전체 노트의 시간순 focus와
배드말림 방지 규칙을 한 곳에서 적용합니다.

## 교체 가능한 노트 규칙

`RuleBasedNote`는 `INoteRule`과 `INoteSoundPolicy`를 조합합니다.

- `TapInputRule`: 한 번 누르는 노트
- `CountedHitInputRule`: 큰 노트처럼 횟수가 필요한 노트
- `SequenceInputRule`: 제한 시간 안에 순서가 필요한 노트. `allowAnyOrder`는
  보라 노트의 동·캇 각 1회를 순서와 무관하게 받습니다.
- `HoldInputRule`: 시작 판정, held 상태와 tick을 갖는 롱노트
- `DrumRollInputRule`: 구간 안의 반복 입력을 받는 드럼롤
- `TickRollInputRule`: 각 틱을 Good 범위에서 한 번만 받는 속도 제한 드럼롤
- `TimedSequenceInputRule`: Balloon의 반복 Don과 DengDeng의 Don/Kat 교대를
  제한 시간 및 필요 횟수로 처리하는 규칙

Roll/BigRoll/Balloon/DengDeng은 헤드 타이밍 판정과 시작 입력을 요구하지 않습니다.
`RuleBasedNote::Preview`는 HitCount 목표에서 Unjudged를 반환하며 각 구간 규칙이
시작~종료 시각 안의 입력과 타격수를 처리합니다. 늦게 첫 입력을 해도 종료 전 요구 횟수를
채우면 100%이며 부족하면 기존 횟수 비율 점수를 줍니다. Balloon의 Don 전용과 DengDeng의
Don/Kat 교대는 유지합니다. 이 입력은 헤드 판정 문구/오차 마커/타이밍 통계를 만들지 않고
키빔은 흰색입니다. 끝날 때의 판정 글자는 처리 비율로 정하고([Presentation](Presentation.md#판정-인디케이터와-판정-글자)), 결과의 OK/MISS는 [Results](Results.md)를 따릅니다. TickRoll/Buzz는 기존 시작 판정을 유지합니다.

뎅뎅은 첫 유효 입력으로 동·캇 모두 허용하며, 그 입력으로 교대 순서를 정합니다.

| 현재 상태 | 인정하는 입력 | 인정 후 상태 |
| --- | --- | --- |
| 초기 | 동 또는 캇 | 입력한 색 |
| 마지막 인정 입력이 동 | 캇 | 캇 |
| 마지막 인정 입력이 캇 | 동 | 동 |

같은 색의 반복 입력은 Unjudged로 거부합니다. POOR·오차 마커를 만들지 않고 카운트·점수·
다음에 요구하는 색도 변경하지 않습니다. 구간 밖 입력이나 키 해제는 첫 색을 확정하지 않습니다.
Reset은 카운트와 교대 상태를 모두 초기로 돌립니다. 풍선은 기존처럼 동만 받습니다.

새 노트는 `INote` 전체를 다시 만들거나, 대부분의 경우 기존
`RuleBasedNote`에 새 `INoteRule`만 주입해 추가합니다.

## 노트별 정확도와 세션 집계

노트의 정확도 집계는 히트사운드/키빔의 개별 `JudgementResult`와 분리합니다.
`RuleBasedNote`가 rule의 목표와 수락된 이벤트로 `NoteAccuracy`를 갱신하고,
Completed/Missed에서 `NoteProcessResult::finalizedAccuracies`로 한 번만 내보냅니다.
`PlaySession`은 각 논리 노트에 동일한 가중치를 주어 평균을 계산합니다.
`AccuracyScore`는 0.000001 퍼센트 포인트를 1로 기록하는 정수 점수입니다
(100% = 100,000,000). 판정 입력과 논리 노트의 최종 점수는 퍼센트 기준
소수점 6자리 아래를 버립니다. 예를 들어 1/3은 33.333333%입니다.
세션/결과 평균은 정수 합을 나누어 같은 정밀도로 버림 처리하며 등급/판정 창은 유지합니다.
완료 전 노트는 누적 평균에서 제외하고, 미스 확정 노트는 부분 점수 또는 0점으로
포함합니다. `Reset()`은 현재/마지막 노트 상세와 누적 집계를 모두 초기화합니다.
플레이 HUD의 정확도는 처리된 노트의 평균이고, [Result](Results.md)의 정확도는 미처리
0점을 포함한 전체 채보 평균입니다. 두 값 모두 소수점 6자리로 계산·보관하고, 화면에는
[둘째 자리까지 버림](Presentation.md#노트-스크롤과-자산)해 표시합니다. 정수 SCORE는
확정 정확도 단위 합을 전체 유효 논리 노트 수로 나눕니다.

| 노트 | 최종 정확도 |
| --- | --- |
| Don/Kat | 기존 선형 보간 타이밍 정확도 |
| BigDon/BigKat/Purple | `(1타 정확도 + 2타 정확도) / 2`; 한쪽을 놓치면 MISS로 전체 0 |
| Roll/BigRoll/Balloon/DengDeng | `min(타격수 / 목표 타격수, 1)`; 시간 초과에도 부분 점수 보존 |
| TickRoll/BigTickRoll | `성공 틱 / 전체 틱`; 시작점도 틱, Good 이내면 1, 나머지는 0 |
| Buzz | `시작 정확도 × 0.5 + 시작점 이후 유지 틱 비율 × 0.5` |

Don/Kat 및 BigDon/BigKat/Purple에서 Good 이내의 잘못된 Press 또는 BAD 범위(노트 앞·뒤) 안의 다른 색 Press가 POOR로 거부되거나, 타격이 BAD(늦은 BAD,
early BAD, [BAD 복귀](#bad-복귀-판정))이면 노트는 BAD로 처리됩니다: 논리 노트 전체의 최종 정확도는 0이고
콤보를 더하지 않습니다. 큰 노트에서 한 타격만 BAD·POOR여도 노트 전체가 0입니다(사용자 결정). 판정 개수는 타격마다 세고,
큰 노트(BigDon/BigKat과 그 한 종류인 Purple)만 노트가 끝날 때 하나를 셉니다(사용자 결정,
[GAME-02](../../Design/Decisions.md#game-02-판정과-정확도)): POOR와 BAD 중 먼저 판정된 쪽(early BAD 뒤 POOR는 BAD), 둘 다 없으면
두 타격 평균 점수의 등급(`NoteAccuracy::averageGrade`)입니다. 일반 노트도 POOR와 BAD 중 먼저 판정된 쪽입니다. 한쪽만 치고 다른 쪽을 놓치면 MISS 하나, 정확도 0, HP는 MISS 감소이며
(사용자 결정), Retire로 끝나도 MISS입니다. 키 해제(`InputEdge::Released`)와 판정 범위 밖의 입력은 이 처리를 만들지 않습니다. Reset/되감기는
해당 입력 이력에 맞춰 이 상태를 초기화하거나 재구성합니다.

Buzz 헤드가 BAD·POOR(복귀 포함)이면 헤드의 정확도만 0으로 확정하며 몸통의 1/2 가중치는 보존합니다(사용자 결정).
헤드가 처리된 뒤에는 헤드 타이밍 판정을 다시 하지 않습니다. 필요한 색과 반대 색이 동시에 눌려 있거나 반대 색만
눌려 있는 몸통 틱은 `TickRejected`로 확정하며 **처리하지 못한 틱**일 뿐입니다(사용자 결정: POOR 글자·POOR 개수·즉시 콤보
초기화 없음). 해당 틱은 미처리이며 다른 틱과 확정된 헤드는 바꾸지 않습니다. 반대 색의 모든 물리 키를 놓은 이후 틱부터
다시 성공할 수 있습니다. 예: 헤드 MAX, 몸통 9틱 중 4~6번만 실패하면 최종 정확도는 83.333333%입니다.
헤드는 GOOD 이상인데 몸통 틱을 하나도 처리하지 못하면 헤드 점수(1/2)는 남지만 MISS로 세고 콤보를 끊습니다(사용자 결정).

## BAD 복귀 판정

BAD는 타이밍이 맞지 않은 처리, POOR는 동작이 맞지 않은 처리입니다(사용자 결정, [GAME-03](../../Design/Decisions.md#game-03-poor)).
맞는 동작이 BAD 범위에 들어오면 BAD(early BAD·늦은 BAD), 판정 범위 안에서 동작이 틀리면 POOR입니다. 타이밍을 판정하는 노트
(`NoteAccuracy::JudgesTiming`: 일반·큰·보라 노트, 머리를 치기 전의 Buzz)만 early BAD가 있습니다. 롤·풍선·뎅뎅·틱롤 머리 앞의
누름은 등급 없이 거부해 BAD·POOR·글자·적색 키빔이 없습니다. 큰 노트·보라 노트도 일반 노트처럼 BAD 범위 끝까지 기다린 뒤 놓치며,
늦은 BAD 구간에서 바로 뒤 노트가 GOOD 범위 안이면 입력 없이도 그 노트로 넘어갑니다(사용자 결정: "큰노트도 동일하게 일반노트처럼 처리하도록해주세요
처리못해도 late BAD에 있고 바로뒤 노트가 GOOD범위내에있으면 바로 다음노트로 넘어가주세요"). 큰 노트·보라·Buzz 머리는 GOOD 이상만 받으므로 늦은 BAD 범위의
맞는 색 누름을 타격으로 받지 않습니다. 그 누름은 early BAD처럼 기록되어(`IsLateBad`, `RuleBasedNote`가 `RecordEarlyBad`로 기억)
노트는 그때부터 BAD이고, 더 받지 못하고 놓쳐도 MISS가 아니라 BAD 하나로 끝납니다(사용자 결정, [GAME-03](../../Design/Decisions.md#game-03-poor)).

사용자 결정입니다. early BAD는 배드말림을 막으려고 포커스를 유지할 뿐 기본적으로 BAD 처리입니다. POOR는 BAD의 한 종류이며
(사용자 결정: "POOR는 BAD의 아종인것으로 해주세요") POOR가 된 노트의 결과는 POOR 하나입니다. 다만 early BAD가 먼저 판정된 노트는
뒤에 POOR가 나도 BAD 하나입니다(사용자 결정: POOR와 BAD 중 먼저 판정된 쪽, [GAME-03](../../Design/Decisions.md#game-03-poor)). 콤보는 노트 처리가 완전히 끝났을 때
계산합니다.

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

`RuleBasedNote`가 early BAD(`RecordEarlyBad`, Lane이 알림)·POOR·늦은 BAD를 기억하고, 그 뒤 같은 타이밍 대상에 받은 타격 이벤트에
`recovery`를, early BAD 상태로 놓친 `Missed`에 `leftAtEarlyBad`를, POOR 뒤 놓친 `Missed`에 `leftAtPoor`를 표시합니다.
완료 정확도의 `rejectedTiming`이 이 처리를 나타냅니다.
POOR가 된 노트는 GOOD 이상만 받습니다(사용자 결정: "POOR처리된 노트는 BAD범위로 누르더라도 BAD카운트가 올라가지않습니다. POOR복귀는
GOOD 이상의 정확도로 쳐야하는것으로 하겠습니다"). 그 노트 앞 BAD 범위의 누름은 early BAD로 기록하지 않고, 뒤 BAD 범위의 맞는 색은
받지 않고 거부합니다(`RuleBasedNote::WaitsForGoodAfterPoor`). 둘 다 판정 글자만 보이고 아무것도 세지 않습니다. 결과 수집기는
노트마다 POOR를 한 번만 세고(사용자 결정: "다른 색상을 마구 연타하더라도 POOR카운트는 1개만 오르도록 해주세요 대신 적색 키빔이랑
판정글자는 그대로 표시해주세요"), 그 노트의 뒤 타격과 놓침은 세지 않습니다(사용자 결정: "POOR를 치고 그대로 놓칠경우 MISS가 아니라
POOR로 하겠습니다"). early BAD 뒤 POOR가 나면 그 노트는 먼저 판정된 BAD 하나로 끝납니다(사용자 결정, Buzz 머리 포함). 그 POOR는 세지 않습니다. HP는 노트가 끝날 때 한 번만 감소합니다.
early BAD는 누르는 입력만입니다. 앞 노트를 친 키를 떼는 시각은 다음 노트의 early BAD 구간에 자주 들어가므로, Lane은 떼는 입력에
`RecordEarlyBad`를 부르지 않습니다. 떼는 입력의 early BAD 이벤트(`InputRejected`)는 예전처럼 남지만, 결과 수집기·HP·판정 글자·키빔은
누르는 입력(`keyPressed`)이 아닌 이벤트를 읽지 않으므로 아무것도 바뀌지 않습니다. 큰 노트의 두 키, 주 키와 보조 키를 번갈아 쓰는 경우,
다른 색 키를 떼는 경우도 같습니다.
다른 색 키를 누른 입력은 BAD 범위 안이면 앞(early BAD 구간)이든 뒤(늦은 BAD 구간)든 POOR입니다(사용자 결정: "다른색 키를 쳤으면
POOR입니다 early BAD가 아닙니다", 두 구간 모두 POOR). `RuleBasedNote::IsWrongPress`가 같은 키를 노트 시각에 눌렀어도 규칙이
받지 않을지(색, 보라 노트의 타격 순서)를 보고, 그 거부 이벤트에 `wrongPress`를 붙입니다. Lane은 이 입력을 early BAD로 처리하지 않고
노트에 넘깁니다. `IsPoor`(Good 이내 거부 또는 `wrongPress`)가 POOR의 유일한 판정이며 `IsEarlyBad`는 `wrongPress`를 제외합니다.
BAD 범위 밖의 다른 색 입력은 지금처럼 판정하지 않습니다. 맞는 색의 늦은 BAD는 그대로 BAD 타격입니다.
결과 수집기·HP 게이지·판정 글자는 이 표시만 읽습니다. 타이밍 오차 표본은 복귀 입력의 실제 시각을 그대로 씁니다.

TickRoll/BigTickRoll과 Buzz는 헤드를 기준으로 한 박자 틱 격자에서 테일까지 포함합니다.
테일 위치가 간격에 정확히 맞을 때만 마지막 틱을 추가하며, us 반올림으로 일치한 경우는
추가하지 않습니다. 음수 delay로 무효화된 틱은 테일에서도 제외합니다. Buzz 헤드는
별도 시작 판정이며 몸통 틱에 중복 포함하지 않습니다. 테일 틱도 성공률의 분모와
처리된 틱 수에 포함됩니다. Buzz의 종료 시점은 테일 시각입니다. Buzz는 테일에서도 held 상태로 판정합니다.

TickRoll/BigTickRoll의 각 틱은 그 노트의 판정 범위(`AccuracyRange`, JudgeLevel·판정 폭 옵션·싱코페이션 범위를 따름)의
GOOD 반폭 안에서 한 번만 받습니다. 기본 JudgeLevel 50의 GOOD 반폭은 54.5ms이고 반폭은 50/JudgeLevel 배로 바뀝니다
(예: 25는 109ms, 80은 34ms). 입력은 아직 처리되지 않은 가장 이른 틱에만 맞춰 보며, 그 틱의 범위보다 이른 Press는 버립니다.
마지막 틱이 처리되기 전에는 노트를 끝내지 않습니다(사용자 결정: "맨마지막 틱의 포커스가 끝나기 전 혹은 처리되기 전에
틱롤노트의 처리가 종료되면 안됩니다"). 그래서 노트의 만료 시각은 테일과 `마지막 틱 + GOOD 반폭` 중 늦은 쪽이며, 테일에 놓인
마지막 틱도 늦은 쪽 범위 전체를 받습니다. 마지막 틱이 남은 채 테일이 지나면 그 범위의 늦은 끝에서 남은 틱을 놓침으로
확정하고 끝납니다. 이 사이에 누른 입력은 다음 노트의 범위와 겹쳐도 TickRoll의 마지막 틱이 받습니다(포커스는 TickRoll에 남음).
반대로 모든 틱이 정해지면(받음 또는 놓침) 테일 전이라도 그 시각에 노트가 끝나고 포커스가 다음 노트로 갑니다(사용자 결정:
"포커스를 유지하는동안은 그 노트만 처리하시면 되고 포커스를 벗어날 조건이 만족된다면 그 때 다음노트로 포커스를 옮기시면 됩니다").
그래서 마지막 틱을 받은 바로 뒤의 입력은 다음 노트가 받습니다. 확정이 앞당겨지는 만큼 HP·콤보 반영도 빨라지지만 값은 같습니다.
화면은 끝난 TickRoll도 테일까지 지금처럼 그립니다.
테일과 같은 시각에 키를 놓으면 해당 Buzz 틱은 실패합니다.
틱 목록이 없는 Roll/BigRoll/Balloon/DengDeng의 자동 요구 연타 수는 변경하지 않습니다.

Buzz가 틱 간격보다 짧아 몸통 틱이 하나도 없으면 존재하는 시작 판정만 사용합니다.
입력 시각 이전 틱은 이전 held 상태로 확정하고 입력과 같은 시각의 틱은 변경된
상태로 판정합니다. 같은 동작에 여러 키를 할당한 경우 마지막 키를 놓아야
유지가 해제됩니다. 예를 들어 시작 96%, 유지 98/100이면 최종 97%입니다.
보라 노트의 기본 히트사운드는 수락한 입력에 맞는 Don/Kat이며 명시적 hitsound도
지원합니다. 이는 게임별 라우터를 거치며 새 오디오 채널 정책을 추가하지 않습니다.

노트 규칙은 `INoteRule.h`, 이벤트·정확도는 `NoteTypes.h`, 사운드 정책은 `NoteSoundPolicy.h`만
읽습니다. 필요한 계약/규칙 헤더를 직접 포함합니다. 새 규칙 때문에 UI나 엔진 문서를 읽을 필요는 없습니다.
