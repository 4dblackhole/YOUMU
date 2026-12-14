# 플레이 일시정지와 되감기

플레이 중 ESC 메뉴(Resume·Rewind·Retry·Retire), 재시작, 실행 상태 전환, 메뉴 사용이 HP·기록에 미치는 영향.
결정: [PAUSE-01](../../Design/Decisions.md#pause-01-일시정지와-복원). F9 디버그 정지는
[DEBUG-01](../../Design/Decisions.md#debug-01-디버그-조작)로 따로다.

## 동작

- ESC는 그 Raw Input QPC 시각까지 판정한 뒤 타이머와 오디오를 멈춘다. 그 프레임에서 ESC보다 늦은 게임 입력은 판정하지 않는다.
- 모든 레인의 다음 타겟 노트가 비어 있으면 즉시 정상 종료 결과로 간다. 타겟이 남아 있으면 메뉴를 연다.
- 화면에 메뉴를 여는 버튼은 두지 않는다.
- ↑↓ 선택, ←→ 값 조절, Enter 또는 행 클릭으로 실행. 값 선택기의 화살표 클릭은 값만 바꾼다.

| 선택 | 동작 |
| --- | --- |
| Resume | 고른 시간만큼 이전부터 재생. 0~3초, 0.5초 단위, 기본 0.5초(0초는 멈춘 시각 그대로). 이미 처리한 노트와 점수 유지 |
| Rewind | 고른 마디 수만큼 이전 마디의 처음으로 이동. 1마디 단위, 기본 4마디. 이동 시각 **이상**의 판정·점수를 취소하고 다시 판정 |
| Retry | 로드한 채보/Clip을 재사용해 처음부터 새 시도. 노트·점수·입력/제어 기록·클리어/HP 자격 초기화 |
| Retire | 남은 논리 노트를 MISS로 확정하고 Result로 이동. 진행 중 롱노트는 부분 타격이 있어도 0점 |

**Rewind 위치**

- 현재 BPM으로 시간을 빼지 않고 컴파일된 원본 마디 시작 시각을 쓴다(10번째 마디의 3/4에서 4마디 → 6번째 마디의 0/1).
- 첫 마디보다 앞서는 마디 수는 첫 마디로 제한한다. 이미 첫 마디 전이면 시작 대기 시각으로 돌아간다.
  Resume으로 그보다 더 앞에 있으면 현재 위치를 유지한다.
- 롱노트 도중으로 되감아도 대상 시각 전의 헤드·타격·틱은 보존한다.
- 대상 시각 전에 확정된 노트의 점수와 Retire 전에 확정된 부분 점수는 바꾸지 않는다.

**값 기억**

- Resume 값과 Rewind 마디 수는 `Option.ini` `[Pause]`(`ResumeLeadInMs`, `RewindMeasures`)에 저장한다. 다른 곡·다음 실행에서도
  마지막 값으로 열린다. 같은 플레이 화면에서는 다시 열거나 Retry해도 그대로다.
- 플레이 화면을 나갈 때 한 번만, 바꾼 값이 `Option.ini`와 다를 때만 쓴다. 저장 실패는 디버그 출력만 남기고 진행한다.
- 저장한 마디 수가 이번 채보의 최대(마디 수, 최소 4)보다 크면 그 최대로 연다.
- 값 표시: 한국어 "0.5초"·"4마디", 영어 "0.5s"·"4 bars". 일본어는 번역 미정이라 영어를 쓴다.
  문구는 언어 INI의 `Pause.resumeValueFormat`/`rewindValueFormat`, 없으면 내장 영어.

**그 밖**

- 모든 노트 처리 뒤 3초가 지나면 Result로 간다(디버그 모드 세션 제외). 일시정지 중에는 이 시간이 흐르지 않는다.
- 로딩 화면(시도의 시계가 처음 흐르기 전)의 ESC는 메뉴를 열지 않고 곡 선택으로 간다
  ([로딩 화면의 Esc](Presentation.md#로딩-화면)).
- 준비 실패로 열린 메뉴에서도 Retry·Retire는 된다. Resume/Rewind는 준비가 끝나야 켜진다.
- F9 정지/재개는 Debug 빌드의 디버그 조작이다([Debugging](Debugging.md)). 정지 중에도 판정을 허용하고 메뉴 사용 플래그를
  세우지 않는다.
- [SKIP](Presentation.md#skip)도 Resume·Rewind와 같은 이동(`ContinueAt`)을 쓴다. 메뉴를 열지 않고 Pause 상태로 음악 준비를
  기다린 뒤 Gameplay로 돌아간다. 그동안 ESC는 이동한 시각에서 메뉴를 연다.
- 재시작 키(기본 백틱 `` ` ``, 옵션 Input 섹션에서 변경)를 0.5초 이상 누르면 초기화한다. 짧게 누르거나 초기화 직후 계속 누른
  키는 다시 초기화하지 않는다(떼었다가 다시 눌러야 함).

## 재시작 페이드아웃

재시작할 때 화면 전체가 검게 페이드아웃한다(osu! 방식). `GameplayScreenFade`가 일시정지 메뉴와 화면 오류 줄 위에 그린다.

- 재시작 키를 누르는 동안: 누른 시간 ÷ 0.5초만큼 화면이 검어지고 음악 볼륨도 그만큼 줄어든다. 플레이는 그대로 진행해
  입력·판정·기록도 평소와 같다. 0.5초 전에 떼면 바로 돌아온다. 0.5초에 이르면 그 프레임에 재시작하므로 확정 뒤의 입력은
  이전 시도에 판정되지 않는다.
- 메뉴의 Retry: 고르는 즉시 메뉴를 닫고 멈춘 화면을 0.3초(`RetryFadeSeconds`) 동안 검게 덮은 뒤 재시작한다. 그동안
  ESC·재시작 키를 포함한 입력을 받지 않는다. 로딩 화면에서 고른 Retry도 같다.
- 재시작 뒤에는 페이드인 없이 새 시도를 바로 보인다(평소처럼 로딩 화면을 거침). 재시작한 시도는 기록하지 않는다.

## 일시정지 화면

[UI-02](../../Design/Decisions.md#ui-02-ui-리디자인)의 배치. 덮개 위 가운데 카드에 `PAUSED` 제목과 네 행을 둔다. 크기·간격·색·글꼴은
`GameplayPauseLayout`과 스킨 `Pause.*` 키가 정한다.

- 각 행 이름은 아이콘과 이름이 함께 든 스킨 그림(`Pause.Resume`·`Rewind`·`Retry`·`Retire`)을 1080p 크기 그대로 그린다.
  선택 행은 `.Selected` 그림, 꺼진 행은 40%다. 설명 글은 없다. `.Selected`는 이름 그림과 같은 스킨에서 온 것만 쓴다:
  자기 이름 그림만 둔 스킨은 Default Skin의 `.Selected`를 빌리지 않고 자기 이름 그림을 선택 행에도 쓴다.
- Resume/Rewind 행 오른쪽에 값 선택기를 둔다.

| 부분 | 폭(논리) |
| --- | --- |
| 카드 | 293(시안 440의 2/3) |
| 행(기운 끝 포함) | 306 |
| 값 선택기 | 136(값 칸 64) |
| 이름 그림 왼쪽 여백 | 22 |
- 좁은 화면에서는 메뉴 전체를 줄인다.

| 상황 | 표시 |
| --- | --- |
| 준비 중 | 제목 아래 진행 띠가 움직이고 Resume·Rewind 행과 선택기가 꺼진다(글자·선택기 40%). 끝나면 띠가 사라지고 다시 켜진다 |
| 음악·히트사운드 로딩 실패 | 같은 꺼짐 모양, 진행 띠 없음, 값은 읽힘, Retry가 선택됨. Retry는 파일을 다시 준비, Retire는 결과로 |
| 시도의 시계가 흐르기 전(Loading, 시작 전에 연 메뉴, 로딩 실패) | 로딩 화면이 남고 메뉴가 열린 동안 가운데 곡 소개 띠를 숨긴다 |

실패 원인은 [화면 오류 줄](Presentation.md#노트-스크롤과-자산)이 메뉴 위에 보인다.

## 모든 모드의 실행 상태

공통 `GameplaySessionController`(`Client/GameFlow`)가 네 상태를 실행한다. 모드는 세션과 화면·사운드 연결만 공급한다.

| 상태 | 반복 작업 / 전환 |
| --- | --- |
| Loading | 이미지·오디오 Clip·음악 seek 준비를 확인. 준비되면 Gameplay. Retry도 이 경로이고 로드한 자산은 재사용 |
| Gameplay | 타이머·입력·노트·YME 갱신. ESC → 남은 타겟에 따라 Pause 또는 Ending. 전체 처리 뒤 3초 → Ending |
| Pause | 게임 시각 고정, 메뉴 명령 접수, 필요한 범위의 판정·점수 복원. 음악 탐색·시작 예약까지 끝낸 뒤 Gameplay |
| Ending | 입력·판정·오디오 중단, 모드 결과를 한 번 확정해 Result에 소유권을 넘김(`TakeResult`는 한 번만) |

- Resume/Rewind는 명령을 한 번 받으면 메뉴를 닫는다. 음악 준비 중에도 상태는 Pause이고 시각·판정은 진행하지 않는다.
  중복 Resume은 이동량을 다시 빼지 않는다.
- 준비 실패는 멈춘 시각을 유지하고 오류와 메뉴를 보인다. Resume/Rewind로 로딩 실패를 우회할 수 없다. 실패 뒤 Retry는
  파일을 다시 로드한다.
- 준비 중 ESC도 메뉴로 돌아간다. 시각은 Resume이 옮긴 시각에 머물므로 다시 Resume하면 고른 값만큼 한 번 더 뒤로 간다
  (되풀이하면 누적). 이 누적은 고치지 않기로 했고, 0초를 고르면 시각이 움직이지 않는다.
- 음악 Voice는 Pause에서 유지하고 히트사운드·틱만 멈춘다. 재정렬은 [Audio](Audio.md#음악-시작과-재정렬).
- 메뉴가 보이면 그 시도의 practice/HP 제한과 Pause 마커가 적용된다.

## 책임과 복원 방식

| 소유자 | 책임 |
| --- | --- |
| `RhythmTestScene` | 메뉴·Controller·Presenter 조립, 결과 전환 요청, 값 저장 |
| `GameplayPauseMenu`, `GameplayPauseLayout` | 포커스·값·입력 의도·행 상태 / 배치 |
| `Texts/GameScene/RhythmTestScene/PauseTexts` | 메뉴 문구 |
| `GameFlow/Submodules/GameplayPause` | 타이머 이동·세션 명령. 오디오는 `GameplayAudioSession`에 요청 |
| `PlaySessionSeeking` | 판정 상태 복원과 강제 종료 |

- Rewind는 대상 시각 전의 처리 이력만 원래 실행 순서대로 다시 전달해 현재 가지의 판정·오차·점수를 복원한다.
  시도 로그는 두고, 로그와 음성 재생을 중복해 만들지 않는다. Retry는 로그를 비운다.
- Retire는 실제로 관측한 타격·틱을 남기고 미완료 논리 노트마다 MISS 하나와 0점을 기록한다. 가상의 타이밍 오차·실패 틱을
  만들지 않는다.
- 복원 비용은 처리 이력에 비례하고 Rewind와 Debug 뒤로 탐색 때만 든다.

## HP·리플레이와 기록의 연동 계약

[로컬 기록](PlayOptions.md#로컬-기록)은 아래 계약을 따른다.

- 일시정지 메뉴 또는 Rewind를 처음 쓴 시점부터 그 시도의 HP를 끈다. 현재 HP 값과 이전 이력은 보존한다.
  Resume·Rewind·Retire에서도 HP를 누적하거나 다시 계산하지 않는다. Retry만 HP 0%·빈 이력·활성 상태로 시작한다.
  표시는 [HP 곡선과 사용 요약](Results.md#hp-곡선과-사용-요약).
- 메뉴가 한 번이라도 나타나면 그 시도의 `pauseMenuUsed`는 계속 true다. Completed로 끝나도
  `PlayResultSummary::IsCleared()`는 false다. 클리어·기록 저장은 종료 사유가 아니라 이 함수로 판단한다.
- 실시간 HP는 `PlaySession::CanUseHp()`, 결과·기록은 `PlayResultSummary::CanUseHp()`를 쓴다.
- `PlayControlEvent`는 Pause/Resume/Rewind/Retire/Skip 종류, 부호 있는 정수 us의 출발·도착 시각, 메뉴 표시 여부, 입력 목록의
  경계 `inputIndex`를 기록한다. 제어 목록은 실행 순서를 보존하고 같은 us의 입력·제어 순서는 이 경계로 가린다.
- Skip은 메뉴를 보이지 않고 판정을 취소하지 않으므로 HP·클리어 자격에 닿지 않는다.
- 결과 통계는 현재 가지, [시도 로그](Replay.md#시도-로그)는 Rewind가 취소한 부분까지 시도 전체다. 제어 마커의 목록은 이 로그에서
  만든다. 로그의 Rewind 단계를 빼고 입력만 다시 판정해 최종 통계를 만들면 안 된다.
- [리플레이 재생](Replay.md#재생)은 Pause 위치와 Resume/Rewind/Skip의 출발·도착 위치를 표시한다([리플레이](../../Design/UI.md#리플레이)).
  정지 시간이나 되감기 애니메이션은 재현하지 않는다. 마커는 정지 지속시간을 저장하지 않고, 메뉴 조작은 노트 입력으로
  기록하지 않는다.

## 검증

`Tests/Presentation/GameplayPauseTests.cpp`, `Tests/Rhythm/Submodules/PlayPauseTests.cpp`.
절차는 [Verification](../../Contributing/Verification.md).
