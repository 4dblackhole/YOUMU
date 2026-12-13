# 리플레이

한 시도에서 판정에 들어간 일을 모두 남기고, 같은 채보로 다시 판정해 기록과 같은지 검사한다.
결정: [DATA-01](../../Design/Decisions.md#data-01-결과와-기록).

| 부분 | 상태 |
| --- | --- |
| 시도 로그, 바이트 형식, 기록 DB 저장, 일치 검사 | 구현 |
| 재생·이동·속도·화면([확정 설계](../../Design/UI.md#리플레이)), Replay 버튼 | 미구현 |

## 시도 로그

`PlaySession`이 시도 하나의 로그(`AttemptLog`)를 소유하고 `TakeResult`에서 결과(`PlayResultSummary::replay`)로 옮긴다.
단계는 세션이 받은 호출이고 실행 순서대로 쌓인다. 새 세션에 같은 순서로 넘기면(`RunAttemptStep`) 같은 결과가 나온다.
누가 호출했는지는 남기지 않는다.

| 단계 | 호출 | 내용 |
| --- | --- | --- |
| `AttemptInput` | `ProcessInput` | 시각, 키, 누름/뗌 |
| `AttemptClock` | `Update` | 시각, 그때 눌린 키. 판정이 생겼거나, 눌린 키가 그 앞 단계들로 알 수 있는 상태와 다를 때만 남긴다 |
| `AttemptPause` | `RecordPause` | 시각, 메뉴 표시 여부. 메뉴가 보이면 HP를 끈다 |
| `AttemptResume`, `AttemptSkip` | `RecordResume`, `RecordSkip` | 출발·도착 시각 |
| `AttemptRewind` | `Rewind` | 출발·도착 시각. HP를 끄고 도착 시각 이상의 판정을 되돌린다 |
| `AttemptRetire` | `RetireRemaining` | 시각. 남은 노트를 MISS로 확정한다 |

- 아래 네 줄이 제어다. 단계 하나가 화면에 보일 표시이면서 판정에 한 일이므로 둘이 어긋날 수 없다. 결과의 제어 목록
  (`PlayResultSummary::controls`)은 이 단계들에서 만든다.
- 판정이 없고 눌린 키도 그대로인 프레임은 단계를 남기지 않는다. 쉬는 시간의 길이는 로그 크기에 영향이 없다.
- 시각은 부호 있는 정수 us이고 정렬되어 있지 않다. Resume·Rewind·개별 오프셋 변경은 시계를 뒤로 옮긴다. 같은 us의 단계는
  저장 순서로 가린다.
- 로딩·일시정지 중에 누르거나 뗀 키, 떼는 이벤트 없이 풀린 키(창 전환)는 입력이 아니라 `AttemptClock`의 눌린 키로 남는다.
- 놓친 노트의 HP 곡선 시각은 그 판정을 낸 `Update`의 시각이다. 그래서 입력만으로는 같은 결과가 나오지 않는다.
- Rewind가 취소한 부분도 남는다. HP는 취소된 연주까지 포함해 첫 일시정지에서 멈추므로, 남은 부분만 실행하면 HP가 다르다.
- Rewind가 판정을 복원할 때 다시 넘기는 이력은 이 로그의 단계 번호 목록이다.
- Retry·재시작은 로그를 비운다. Debug 정지 중 시간 탐색(1~4)을 쓴 시도는 리플레이를 남기지 않는다.

## 바이트 형식

`EncodeReplay`/`DecodeReplay`(`YOUMU.Modes/Mode/Replay/ReplayFormat.h`). 버전 1, 작은 엔디언, 압축 없음. 파일과 DB를 모른다.

| 순서 | 내용 |
| --- | --- |
| 머리 | `YMRP`, 버전 u16, 개별 오프셋 변화 i64(채보를 컴파일한 뒤 움직인 us) |
| 키 배치 | 개수 u16, (키 u16, action u32) 반복 |
| 단계 | 개수 u32, (종류 u8, 앞 시각과의 차, 종류별 값) 반복 |

- 종류: 0 누름, 1 뗌, 2 시계, 3 Pause, 4 Resume, 5 Skip, 6 Rewind, 7 Retire.
- 시각 차는 부호 있는 가변 길이 정수(zigzag varint)다. 도착 시각은 자기 출발 시각과의 차다.
- 종류별 값: 누름·뗌은 키 u8, 시계는 키 배치 순서의 비트(여덟 키마다 1바이트), Pause는 메뉴 표시 u8, Resume·Skip·Rewind는
  도착 시각.
- 옵션·시드·JudgeLevel·컴파일한 오프셋·종료 사유·시작과 종료 시각은 기록의 열과 결과 상세에 있어 넣지 않는다.
- 읽기는 예외 없이 이유를 값으로 돌려준다. 잘린 바이트, 남은 바이트로 불가능한 개수, 모르는 단계, 배치에 없는 키,
  ±1년 밖의 시각, 남는 바이트는 손상이다. 개수를 확인하기 전에는 메모리를 잡지 않는다.
- 형식을 바꾸면 버전을 올리고 옛 버전을 계속 읽는다.

## 일치 검사

`CheckRecordReplay`(`Client/Records/RecordReplayCheck.h`)가 기록 하나의 리플레이를 검사한다. 채보를 열고 로그 전체를 다시
판정하므로 작업 스레드에서 부른다.

1. 바이트를 읽는다.
2. 채보 파일의 해시(`TryChartFileHash`)가 저장된 값과 같은지 본다.
3. 기록의 옵션과 오프셋으로 새 세션을 만들고 리플레이의 키 배치를 넣는다.
4. 로그를 끝까지 실행해(`CheckReplay`) 결과 상세(`SaveDetail`) 전체와 기록 열(정확도·SCORE·노트 수·처리 수·최대 콤보·
   일시정지 사용·클리어)을 비교한다.

| `ReplayProblem` | 뜻 |
| --- | --- |
| `ChartChanged` | 채보 파일이 바뀌거나 없어짐. 그때의 채보는 보관하지 않으므로 재생할 수 없다 |
| `ChartNotOpened` | 채보는 같지만 모드·옵션·YME 때문에 세션을 만들 수 없음 |
| `ResultDiffers` | 판정 규칙이나 YME의 Syncopation 구간 등이 바뀌어 결과가 기록과 다름 |
| `ResultMissing` | 기록에 비교할 결과 상세가 없음(상세 형식을 두지 않는 모드). 다르다고 하지 않고 재생하지 않는다 |
| `Damaged` | 리플레이나 결과 상세를 읽을 수 없음 |
| `UnknownVersion` | 더 새 빌드가 쓴 리플레이 |

- 규칙 버전 번호를 따로 두지 않는다. 결과를 비교하므로 규칙이 바뀌어도 영향이 없는 리플레이는 계속 맞는다.
- 리플레이는 기록의 모든 열·상세와 한 트랜잭션으로 저장되므로, 리플레이가 있는 기록에는 비교할 열이 모두 있다. 리플레이가 없는
  기록(스키마 6 전의 기록 등)은 검사 대상이 아니다. 나중에 비교할 열을 더하면 그 전의 기록에서는 그 열을 비교하지 않는다.
- 문제가 있어도 기록은 그대로 쓴다.

저장 위치와 스키마는 [로컬 기록](PlayOptions.md#로컬-기록)이다.

## 검증

- `TestJudgementRegression`: 채보 × 옵션 × 입력(일시정지·Rewind·Retire 포함)마다 로그 → 바이트 → 로그 → 실행이 원래 결과
  상세와 같고 같은 로그를 다시 남긴다.
- `ReplayTests`(로그에 없던 상태, 풀린 키 뒤의 Rewind, 쉬는 프레임, 시계 이동, 형식, 손상, 긴 채보), `ReplayRecordTests`(DB 전환·저장·삭제, 실패 이유).
- `GameplayPauseTests`(CheckRecordedReplay): 실제 `GameplaySessionController`와 게임 시계로 친 플레이를 저장하고 검사한다.
