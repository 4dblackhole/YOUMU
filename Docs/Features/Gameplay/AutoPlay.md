# 오토플레이

모드가 채보를 완벽하게 치는 입력을 만들고, 그것을 플레이와 같은 판정 코드로 한 번 실행해 [리플레이](Replay.md)로 만든다.
결정: [AUTO-01](../../Design/Decisions.md#auto-01-오토플레이).

## 만드는 순서

`RunAutoPlay`(`YOUMU.Modes/Mode/Replay/AutoPlay.h`)가 시계 없이 한 번에 한다. 채보를 여는 작업 스레드에서 부른다.

1. `IPlayGameMode::CreateAutoPlay`가 세션의 노트를 보고 입력과 시계 단계를 `AttemptReplay`로 돌려준다. 기본 구현은 "없음"이고,
   그런 모드는 오토플레이를 할 수 없다.
2. 리플레이와 같은 `RunReplay`로 그 세션에 처음부터 끝까지 넣는다. 세션이 판정하며 남긴 로그와 결과를 얻는다.
3. `IsPerfectPlay`가 정확도 100%와 full combo인지 본다.

끝나는 시각은 마지막 단계에서 실제 시간 3초 뒤다(`PlaySession::CompletionDelay`, 사람이 친 플레이와 같은 값). 채보 시간으로는
Accelerate를 곱한다.

- 프레임마다 새로 판단하는 것이 없으므로 재생이 끊기거나 이동해도 결과가 같다.
- Mirror·Random·JudgeLevel·오프셋은 세션을 만들 때 적용되어 있고, 그 결과의 노트를 친다.
- 키는 모드의 기본 배치(`InputLayout`)를 쓴다. 사용자의 키 설정이 비었거나 Max strokes로 줄어도 같고, 설정은 바뀌지 않는다.

## 시작과 끝

Play options의 [`Auto`](PlayOptions.md#플레이-옵션-패널)가 켜져 있으면 곡 선택의 시작과 결과의 Retry가 오토플레이가 된다.

1. `PlaySessionLoader`가 채보를 두 번 연다. 하나로 위의 실행을 하고, 다른 하나는 재생에 쓴다(`OpenAutoPlay`). 여는 동안의 취소와
   오류는 평소 플레이와 같다.
2. `GameplayLaunchStore::SetValidated`가 평소 플레이의 세션 대신 `ReplayLaunch`를 받는다. 재생과 조작은 [리플레이](Replay.md#재생)의
   것이다.
3. 100%가 아니어도 재생한다. 게임 로그에 한 줄을 남긴다.

| | 리플레이 | 오토플레이 |
| --- | --- | --- |
| 왼쪽 위 글자 | `REPLAY` | `AUTO PLAY` |
| 시작하는 곳 | 결과 화면 | 곡 선택, 결과의 Retry |
| 끝난 뒤 | 원래 결과 | 새 결과([결과 화면](Results.md#오토플레이의-결과)) |
| 중간에 Back | 원래 결과 | 곡 선택 |

- 기록·리플레이·클리어·최고 점수를 저장하지 않는다. 결과는 이미 저장된 것처럼 넘어간다(`PlayResultSlot::PutRecorded`).
- 스스로 칠 수 없는 모드(`IPlayGameMode::CanAutoPlay`)에서는 `Auto`가 켜져 있어도 평소 플레이이고, 그 플레이는 저장된다
  (`PlayOptionsIn`).
- 플레이하지 않고 영상으로만 만들 수도 있다(`Export Auto MP4`, [MP4 내보내기](VideoExport.md)). 같은 로더로 연다.
- 기록을 열고 누른 Retry는 언제나 평소 플레이다. 기록의 옵션에는 `Auto`가 없다.

## 누가 무엇을 정하나

| 누가 | 정하는 것 |
| --- | --- |
| 노트 규칙(`INoteRule::PlanPerfectPlay`) | 100%가 되려면 어떤 action을 언제 누르는지(`PerfectPlay`). 받아 주는 조건과 같은 클래스에 있어 함께 고친다 |
| 모드(Taiko는 `BuildTaikoAutoPlay`) | 어느 손의 어느 키로 누르고 언제 떼는지 |

| 노트 | 치는 방법 |
| --- | --- |
| Don, Kat | 정확한 시각에 한 번. 색과 상관없이 누를 때마다 왼손과 오른손을 번갈아(왼손부터). 손마다 그 색의 키를 누른다 |
| 큰 노트 / 보라 | 같은 시각에 두 손의 같은 색 키 / Don과 Kat을 서로 다른 손으로. 두 손을 한 번씩 썼으므로 다음 차례는 그대로다. [Max Stroke 1](Rules.md#큰-노트와-max-stroke)의 큰 동·큰 캇은 Don/Kat처럼 친다 |
| TickRoll | 틱마다 한 번 |
| Roll·BigRoll·Balloon | 아래 시각에 Don |
| DengDeng | 아래 시각에 Don과 Kat을 번갈아 |
| Buzz | head에서 눌러 tail 1 us 뒤에 뗀다. 시작하기 전에 다른 키를 모두 뗀다(다른 색이 눌려 있으면 틱이 거절된다) |

- 횟수가 정해진 노트의 i번째 타격(0부터)은 `head + i × (tail − head) ÷ (N − 1)`이다(N은 필요한 횟수, 나머지 버림). 첫 타격은 head,
  마지막 타격은 정확히 tail이고 간격의 차이는 1 us 이하다. N이 1이면 head를 친다.
- 누른 키는 60 ms 동안 눌려 보이고, 그 전에 다시 필요하면 먼저 뗀다.

## 시계 단계

입력만으로 끝나지 않는 노트에는 `AttemptClock`을 넣는다.

| 노트 | 시각 | 순서 |
| --- | --- | --- |
| Buzz | 틱마다, 그리고 tail | 같은 시각의 다른 입력보다 먼저. 그래야 tail과 같은 시각의 다음 노트를 칠 수 있다 |
| Roll·BigRoll, 틱이 없는 TickRoll | tail | 같은 시각의 입력보다 나중. 다 친 Roll은 다음 노트에 포커스를 넘긴다([Rules](Rules.md#lane과-배드말림-방지)) |
| 그 밖의 노트 | 없음 | 마지막 타격에서 끝난다 |

Balloon·DengDeng의 마지막 타격은 정확히 tail이다. 로그를 재생할 때 그 타격보다 먼저 tail 시각의 `Update`를 부르면 놓친 것이 되므로,
로그의 단계만 실행하고 같은 시각의 단계는 한 번에 모두 실행한다.

## 100%가 될 수 없는 채보

누가 쳐도 안 되는 경우다. 끝까지 실행하고 칠 수 있는 노트는 모두 친다.

- 음수 `#delay`로 노트가 앞 롱노트 안에 들어가거나 Buzz 틱이 자기 head보다 앞에 온다.
- TickRoll에 틱이 하나도 없다.

## 검증

- `AutoPlayTests`: 옵션 9가지의 혼합 채보, 타격 시각, 롱노트 뒤의 노트, 어려운 채보와 될 수 없는 채보, 키와 손, 방법이 없는 모드, 긴 채보.
  만든 로그를 새 세션에서 다시 실행한 결과가 같다. `TestAutoPlayCatalog`는 카탈로그의 모든 채보를 친다.
- `TestAutoPlayEnd`·`TestAutoPlayLaunch`: 끝나는 시각, 플레이 화면에 넘기는 것이 일치 검사가 주는 것과 같음.
- `RunReplaySceneTests`: 곡 선택 → 재생 → 결과 → Retry를 되풀이한 뒤 기록 DB에 한 줄도 늘지 않음, 중간의 Back, 60번 반복(그림·Canvas·음성),
  그 뒤 사람이 친 플레이의 기록과 리플레이가 그대로 저장됨.
- `AllNotesReplay`(플레이 화면 시험)와 `TestJudgementRegression`의 `exact`·`retire` 입력도 이것으로 만든다.
