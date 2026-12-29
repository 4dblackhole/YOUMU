# 플레이 오디오

플레이 음악·히트사운드의 로딩, 시계 정렬, 재생, YME 소리 자동화. 엔진 API를 바꿀 때만 엔진 Audio 문서를 읽는다.

| 소유 코드 | 책임 |
| --- | --- |
| `GameFlow/Submodules/GameplayAudioSession.*` | 파일 등록, 자원 준비, 음악 정렬, 메트로놈 |
| `Client/Audio/GameplayAudioRouter.*` | 실제 재생(clip·bus·효과) |
| `Client/Presentation/ModePresentation.cpp` | 모드별 기본 타격음 파일 목록 |
| `YOUMU.Modes/Taiko/Submodules/TaikoSoundPolicy.cpp`, `TaikoSoundIds.h` | 규칙별 소리 정책, 공통 SoundId |
| `Client/App/MusicLoadMode.h` | 음악 로딩 방식 |
| `Client/App/AudioMiddleware.h` | 소리 라이브러리의 이름과 엔진 factory |
| `GameFlow/Submodules/AudioDriftLog.*` | 어긋남 로그 |
| `Client/Records/LocalOffsetStore.h` | 개별 오프셋 저장 |

## 등록과 재생

- 라우터의 `RegisterSound`가 SoundId와 경로를 잇고 Clip을 로드한다. 히트사운드는 `SampleAsync`, 음악은
  [음악 불러오기](#음악-불러오기) 방식. 전역 파일 자동 검색·캐시는 없다.
- MP3의 Info/LAME 패딩은 디코딩 때 한 번 제거한다. 음악·히트사운드의 0ms는 그 유효 PCM의 샘플 0이고 의도된 무음은 보존한다.
- YME 표가 실제로 참조한 항목만 로드한다. 히트사운드 표는 YME가 소유하고 파일은 YME 폴더 기준이다. YMP는 Effect file과
  노트별 표 인덱스만 참조한다.
- 풍선 완료 cue는 고른 스킨의 `HitSounds/TaikoMode/pop.wav`, 없으면 내장 기본 스킨의 같은 파일.
- 실패 소리(FAIL-01.7)는 고른 스킨의 `InGame/Sounds/Fail.wav`, 없으면 내장 기본 스킨의 같은 파일이다. 다른 소리와 함께
  플레이 전에 읽고, 플레이가 실패하는 순간 한 번 낸다(`GameplayAudioSession::Fail`). 효과음 음량을 따르고 Accelerate로 높이가
  바뀌지 않는다. 그 순간 플레이의 다른 소리는 멈추고, 음악은 Music bus의 fade point로 믹서 시계에서 0.05초에 0이 된다.
  음악을 멈추거나 다시 시작하면 그 fade point를 지운다.
- 재생이 끝나기 전에 같은 Sample을 다시 요청하면 새 Voice 없이 그 Voice를 다시 시작한다([AUDIO-01.1](../../Design/Decisions.md#audio-01-히트사운드-채널),
  channel 동작은 [엔진 오디오](../../../Dependencies/PhantomCore/Docs/AudioPlayback.md#하나의-dsp-기준-타임라인)).
- 즉시 재생의 다시 시작은 `SampleRestartGate`를 거친다([PERF-01.3](../../Design/Decisions.md#perf-01-밀집-틱의-표시와-소리)). 믹서 시계가 마지막
  다시 시작 이후 그대로이고 버스·음량·음높이가 같으면 다시 보내지 않는다. 시계가 0(알 수 없음)이면 항상 보낸다.
  예약 재생은 거치지 않는다. 요청의 출처(노트·모드)는 보지 않는다.
- 직접 친 히트사운드는 timestamp를 판정에만 쓰고 즉시 재생한다(시계 드리프트가 입력음을 늦추지 않게).
- [미리 아는 소리](#미리-아는-소리)는 시각에 예약한다.
- native 유지관리 주기는 2ms다. 입력 판정과 DSP 예약 시각은 이 주기로 양자화하지 않는다.

### 미리 아는 소리

메트로놈의 박과 리플레이·오토플레이의 히트사운드([AUTO-01.12](../../Design/Decisions.md#auto-01-오토플레이))는 언제 울릴지 미리 안다.
`GameplayAudioRouter::Schedule`이 소리마다 voice를 하나 만들어 그 시각의 DSP clock에 예약한다. 시작은 샘플 단위로 정확하고 프레임과 버퍼 크기에
따라 달라지지 않는다.

| 무엇 | 어떻게 |
| --- | --- |
| 목록 | 리플레이의 소리는 `CollectCues`가 채보를 열 때 만들고(`ReplayScript::cues`), `IPlayInputSource::KnownCues`가 빌려준다. 직접 치는 플레이는 비어 있다 |
| 예약하는 때 | 실제 시간 0.5초 앞(`TimelineCursor::Horizon`). 메트로놈과 히트사운드가 같은 커서를 쓴다 |
| 이미 지난 소리 | 건너뛴다. 게임이 0.5초보다 오래 멈춰도 밀린 소리가 한꺼번에 나지 않는다 |
| 정지·이동·속도·Rewind·Retry | 다른 히트사운드와 함께 모두 멈추고, 다시 시작할 때 그 시각부터 예약한다 |
| 개별 오프셋 키 | 믹서가 아직 닿지 않은 소리만 취소하고 옮겨진 시각에 다시 예약한다(`ReschedulePending`) |
| 같은 소리 파일이 이어질 때 | 최근에 시작한 둘만 남긴다. 기다리는 소리는 앞 소리의 꼬리를 자르지 않는다 |
| 5 ms 안에 다시 오는 같은 소리 | 하나로 합친다([PERF-01.5](../../Design/Decisions.md#perf-01-밀집-틱의-표시와-소리)) |
| `#Volume` | 버스가 아니라 voice에 곱한다. 소리는 자기 시각의 값으로 시작하고, 울리는 동안의 변화는 프레임마다 따른다 |
| `#ReverbSend`, 필터 | 버스의 효과라 프레임마다 바뀐다. 값이 바뀌는 바로 그 시각의 소리는 첫머리에 앞의 값이 걸릴 수 있다 |

에디터는 재생 중에 배속과 cue가 바뀌므로 자기 예약(`EditorPlayback`)을 쓴다.

## 음악 불러오기

옵션 `MusicLoading`. 플레이·미리듣기·에디터가 `MusicLoadMode` 하나를 써 동작이 같다. 이미 불러온 음악은 바꾸지 않는다.

- `한꺼번에`(`whole`, 기본): 곡 전체를 풀고 나서 재생한다. 전체 PCM을 메모리에 두므로 파일 크기보다 메모리를 많이 쓴다.
- `더블 버퍼링`(`double`): 6분짜리 칸 두 개만 쓴다.
  - 로딩 때 첫 6분을 모두 풀고, 이어서 다음 6분을 1분에 걸쳐 고르게 푼다. 다음 칸으로 넘어갈 때마다 그다음 6분을 같은 속도로 푼다.
  - 칸 밖으로 이동하면 그 자리의 2초만 먼저 풀고 이어 재생하며 나머지는 같은 속도로 채운다.
  - 음높이를 유지하는 배속, MP3·OGG가 아닌 음원, 길이가 적혀 있지 않은 음원은 한꺼번에 푼다.
- 두 방식의 소리는 샘플까지 같다.
- 재생 중 소리가 모자라 무음이 나갔으면 그 횟수를 음악을 놓을 때 로그에 남긴다.

### 준비와 실패

- 샘플과 음악 Voice 준비가 끝나 Gameplay가 시작한 뒤에 플레이 화면을 보인다([자원 로딩](../ResourceLoading.md)).
- 히트사운드 로딩 실패는 시작·재개를 막고 오류와 ESC 메뉴를 보인다. 실패 뒤 Retry는 파일을 다시 로드하고, 정상 Retry는
  기존 자산을 재사용한다.
- 음악이 열리지 않거나, 디코드·time-stretch 준비·탐색·시작에 실패하면 그 시도는 음악 없는 곡처럼 진행한다(판정·점수·HP는 같다).
  오류 줄에 막지 않는 경고(`Music, playing without sound`, 파일 이름과 이유)를 보인다. Retry는 음악 파일을 다시 읽는다.
- 끝난 Clip은 엔진 `RetireClip`으로 한 번 퇴역시킨다. Stop 실패나 예외가 있어도 생략하지 않는다.

### 음악 시작과 재정렬

- 배경음악은 `Music.Track` 하나다. 음악이 없는 곡은 등록하지 않고 같은 시계로 히트사운드만 재생한다
  ([배경소리](../../Formats/Ymm.md#배경소리)).
- Pattern Offset은 노트 시각에 더하고 음악 시작 시각은 옮기지 않는다.
- 플레이 타이머는 늦어도 −2000ms에서 시작한다. 첫 박자와 노트 이동 거리에 따라 더 이를 수 있다.
- [Pause](Pause.md)와 Debug의 Space 정지는 음악 Voice를 유지하고 히트사운드·틱 음성만 멈춘다.
- Resume/Rewind/정상 Retry는 같은 음악 Voice의 위치를 다시 맞추고 새 QPC/DSP 기준으로 재예약한다. 히트사운드·틱·입력 피드백의
  이전 Voice는 다시 재생하지 않는다. 음악 채널이 끝났을 때만 새 Voice를 만든다.
- 탐색 중에는 게임 시각을 고정한다. 끝나면 두 시계에 같은 20ms 준비 여유를 예약한다. 예약 시점 전의 입력은 판정하지 않는다.
  여러 탐색 요청은 최신 목표 위치로 준비한다.
- 음악 준비·예약 실패는 위의 경고와 함께 음악 없이 이어 간다. 게임 시간은 탐색 준비가 끝난 뒤에만 흐른다.
- 양수 시각은 같은 us의 음원 위치로 탐색한다. 음수 시각은 소스 0을 차트 0ms까지 기다리게 한다. 음악 길이 뒤의 재개는
  음악 없이 진행한다.
- 이동·Retry 때 히트사운드 bus 볼륨과 효과를 기본으로 돌린 뒤 이동 위치의 자동화를 적용한다. 음악·UI 볼륨은 바꾸지 않는다.

### 개별 오프셋

osu!처럼 **패턴(난이도)마다** 따로 두는 오프셋.

- 저장: 게임 폴더 `Data/LocalOffsets.txt`(`LocalOffsetStore`). 0은 저장하지 않고 값은 ±1000 ms로 제한한다. 임시 파일을 쓴 뒤
  바꿔치기한다. 한 경로에 두 줄까지다.

  | 줄 | 뜻 |
  | --- | --- |
  | `<ms>`, 탭, `<경로>` | 오프셋. 경로는 기록 DB와 같은 정규화된 절대 경로(소문자) |
  | `0`, 탭, `chart:<채보 버전>\|<경로>` | 그 경로에서 마지막으로 본 [채보 버전](PlayOptions.md#채보-버전). 숫자는 쓰지 않는다 |

  둘째 줄을 모르는 빌드는 첫 줄만 읽고 둘째 줄을 그대로 둔다. 그 빌드가 바꾼 값과 0으로 되돌린 것은 그대로 반영된다.
- 찾기([TIME-01.9](../../Design/Decisions.md#time-01-시간과-입력)): 그 경로의 오프셋, 없으면 채보 버전이 같은 다른 경로의 오프셋.
  바꾸면 채보 버전이 같은 모든 경로의 값이 함께 바뀐다.

  | 일어난 일 | 오프셋 |
  | --- | --- |
  | 채보를 다른 폴더로 옮기거나 복사함 | 이어진다 |
  | 채보를 고침 | 그 경로의 값이 이어진다 |
  | 파일이 지금 없음 | 남겨 둔다 |
  | 내용이 같은 두 경로에 값이 다르게 저장되어 있음 | 바꾸기 전까지 각자의 값 |

- 탐색이 끝나면 읽은 채보의 버전을 적는다(`LocalOffsetStore::See`, [자원 로딩](../ResourceLoading.md)). 둘째 줄이 없는 파일의 채보를
  처음 보기 전에 옮기면 같은 채보인지 알 수 없어 이어지지 않는다.
- 적용: 곡 선택이 진입 요청에 그 패턴의 값을 넣는다(`GameplayLaunchRequest::localOffsetMs`). 세션은 글로벌 + 개별 오프셋으로
  노트·효과 시각을 컴파일한다. YMP Pattern Offset은 따로 그대로 더한다. 에디터는 글로벌 오프셋만 쓴다.
- 플레이 중 조절: 첫 노트 시각 전(Loading·Gameplay)에만 된다. 일시정지 중과 첫 노트 시각 뒤에는 바뀌지 않는다.
  리플레이·오토플레이 재생도 같다([Replay](Replay.md#재생)).
  `+`/`-`(숫자 패드 포함) 5 ms, Ctrl과 함께 1 ms, Shift와 함께 20 ms(Ctrl과 Shift를 함께 누르면 1 ms). 왼쪽·오른쪽 모두 같다.
  Alt는 단계 키가 아니다(Alt와 함께 눌러도 5 ms). 모드 키로 지정된 키는 노트 입력이 우선이다.
  키는 누른 물리 키다: 한국어 자판이 Alt+`=`를 `VK_JUNJA`로 알려도 엔진이 `=` 키로 되돌린다.
  검증: GameplayPauseTests `CheckLocalOffsetKeyMatrix`(두 줄의 +/- × 없음·Ctrl·Shift·Ctrl+Shift·Alt·Alt+Shift, 로딩과 플레이 중).
  바뀌면 화면 위쪽에 "개별 오프셋 +5 ms"가 1.5초 보인다. 로딩 화면 플레이 설정 판의 −/+ 버튼도 같은 규칙이다
  ([Presentation](Presentation.md)).
- 동작: 재생 중인 음악은 건드리지 않고 차트 시계를 바뀐 만큼 옮긴다(`RhythmTimer::ShiftTimeline`). 그 뒤 음악을 다시 맞추는
  모든 경우(시작·재개·되감기·Retry)에는 음원 위치를 차트 시각 + 누적 변경량으로 준비한다.
- 저장 시점: 씬을 나갈 때 바뀐 값이 있으면 저장한다. 결과 화면의 Retry는 저장된 값을 다시 읽는다.

### 측정으로 확인한 것

[GameplayTimingProbe](../../../Tests/Presentation/README.md#gameplaytimingprobe)로 다시 잴 수 있다(다른 무거운 작업이 없을 때).

- 재생 중 QPC와 오디오 장치 시계의 누적 어긋남은 없다. 그래서 재생 중 재동기화를 두지 않는다.
- DSP 시계는 mixer 블록 단위의 계단이다. 기준점과 위치 읽기는 엔진이 보간한 스냅샷, "이미 섞었는가" 비교는 날값을 쓴다
  ([Rules](Rules.md#한-개의-타이머)).
- 즉시 재생 소리는 다음 mix까지 기다린다(최대 약 10 ms). 판정은 입력의 QPC 시각을 쓰므로 영향이 없다. 예약한 소리는 기다리지 않는다.
- 다른 프로세스가 코어를 모두 차지하면 게임 루프가 수십 ms 멈춘다. 측정은 빌드·분석과 겹치지 않게 돌린다
  ([작업 방식](../../Contributing/Workflow.md#검증과-공유-잠금)).

## 상태 기반 히트사운드

노트 규칙은 FMOD를 직접 부르지 않는다. 상태 전이 `NoteEvent`를 `INoteSoundPolicy`가 `AudioCueRequest`로 바꾼다. binding 조건은
event, 이전/다음 상태, 판정 등급, hit index, tick index다.

- 기본 히트사운드는 수락한 입력에 맞는 Don/Kat이다. YMP의 명시적 hitsound가 우선한다.
- 큰 노트는 Good 이상인 첫 accepted hit(`hitIndex == 0`)에 전용 사운드, 두 번째 accepted hit(`hitIndex == 1`)에 일반 노트의
  Don/Kat 사운드를 낸다. 두 번 친 소리가 모두 들린다. 에디터 미리듣기도 같은 시각에 두 cue를 둔다.
  - YMP hitsound나 YME의 시간별 hitsound 변경은 두 타에 똑같이 걸린다. 그때 두 cue는 같은 소리 파일이다.
  - 같은 소리 파일이 한 시각에 두 번이면 한 번만 들린다. 플레이는 같은 믹서 주기의 두 번째 다시 시작을 건너뛰고(PERF-01.3),
    에디터는 미리듣기 cue를 소리 파일마다 같은 시각 하나로 합친다. 두 손을 다른 시각에 치면 플레이에서는 두 번 들린다.
- 범위 밖 입력은 `UserInputFeedback` bus의 일반 Don/Kat 사운드를 낸다.
- 홀드 tick은 `TickAccepted`마다 한 번만 `TickSound` bus로 간다.
- 뎅뎅의 `HitAccepted`는 횟수의 홀짝이 아니라 실제 `inputAction`으로 Don/Kat를 고른다. 교대 거부는 노트 전용 cue 없이
  일반 입력 피드백을 쓴다.

## 실시간 오디오 효과

YME Sounds의 `#Volume`, `#ReverbSend`, `#LowPassCutoff`, `#HighPassCutoff` 자동화. 문법은 [YME](../../Formats/Yme.md)가 기준이다.

- `AutomationPlayback::Evaluate`가 값을 평가하고 `GameplayAudioRouter`가 엔진 bus/effect에 원래 명령 순서대로 적용한다.
- Reverb/필터는 첫 자동화부터 켜진다.
- `#Volume`의 대상은 HitSound/TickSound/UserInputFeedback이다. 음악과 UI 볼륨은 바꿀 수 없다.
- 플레이어 음량(옵션 패널의 Master·Music·Effects)이 bus의 기본 크기다. `Music` bus는 음악 음량, 나머지는 효과음 음량을 쓰고
  `#Volume`은 그 위에 곱한다. 자동화를 초기화하면 플레이어 음량으로 돌아간다. 값은 진입 당시 설정에서 시작해
  플레이 중에 바꾼 음량을 따른다([음량](../TextManagement.md#음량)). 로드 실패 뒤 Retry가 오디오를 다시 등록해도 바꾼 음량을 유지한다.
- compressor·delay·모드 전용 효과는 미구현이다.

표시 배치·키빔·노트 이미지와 스킨 경로는 [Presentation](Presentation.md)이 소유한다.

## 소리 라이브러리

엔진의 오디오 API 아래에서 소리를 섞는 라이브러리는 둘이고 `Option.ini`의 `[Audio] Middleware`가 고른다
([AUDIO-02](../../Design/Decisions.md#audio-02-소리-라이브러리와-어긋남-로그)).

| 값 | 라이브러리 |
| --- | --- |
| `PhantomAudio`(기본) | 자체 믹서와 출력([엔진 문서](../../../Dependencies/PhantomCore/Docs/AudioPlayback.md#phantomaudio-백엔드)) |
| `FMOD` | FMOD |

- `AudioMiddleware.h`의 표 한 곳이 라이브러리마다 다른 것을 모두 담는다: `Option.ini`의 이름, 화면의 이름, 엔진 factory 한 쌍,
  버퍼의 키와 첫 값, 장치의 버퍼를 스스로 여는지, 옵션이 보이는 출력. 게임은 시작할 때 `EngineConfig`에 factory 쌍과 그 라이브러리의
  버퍼 길이를 넘기고, MP4 내보내기의 화면 밖 재생(`OffscreenReplay`)도 같은 쌍으로 섞는다. 옵션 화면은 시작할 때 읽은
  라이브러리(`OptionSettings::LoadedMiddleware`)의 줄을 보인다. 그 밖의 게임 코드는 라이브러리를 구별하지 않는다.
- 옵션 화면의 `Middleware`에서 고르면 저장하고 다음 시작부터 쓴다. 다시 시작하기 전까지 `Middleware`는 저장한 값을, 나머지 줄은
  돌고 있는 라이브러리의 값을 보이고, 안내 칸에 다시 시작 안내(`Options.audioRestart`)가 있다. FMOD의 버퍼와 같은 문장이다.
- 모르는 이름은 `Option.ini`의 다른 잘못된 값과 같이 다룬다: 기본값(PhantomAudio)으로 시작하고 게임 로그와 옵션 화면의 안내 칸에 남긴다.
  `Middleware` 줄이 없는 파일도 PhantomAudio로 시작하고, 이때는 남기지 않는다.
- 시작 로그의 `options:` 줄이 쓰는 라이브러리를 적는다.

### PhantomAudio에서 다른 것

게임에서 보이거나 들리는 것만 적는다. 라이브러리 안의 차이는 위 엔진 문서에 있다.

| 항목 | FMOD | PhantomAudio |
| --- | --- | --- |
| 프로세스가 멈췄다 깨어난 뒤 | 음악과 예약한 소리가 멈춘 만큼 늦은 채로 이어진다. 멈출 때마다 쌓인다 | 출력이 비었던 만큼 건너뛰고 제자리에서 이어진다 |
| 그때의 게임 로그 | [`audio drift:`](#어긋남-로그) | `engine: audio: audio: the output had nothing to play N times; M frames were skipped on the timeline`(1초에 한 줄까지) |
| 시작할 때의 게임 로그 | 장치 줄이 없다 | `engine: audio: audio: playing on <장치> at <Hz> Hz, blocks of <n> frames, a buffer of <n> frames` |
| 플레이 중에 다른 프로그램이 장치의 버퍼를 바꾸면(작은 버퍼를 열거나 닫음) | 음악과 직접 친 소리의 간격이 몇 ms 달라질 수 있다 | 음악과 직접 친 소리가 함께 그만큼 늦게(이르게) 들리고 둘의 간격은 그대로다. 바뀌는 순간 짧은 끊김이 있다 |
| 그때의 게임 로그 | 없음 | `engine: audio: audio: the device's latency changed N times, by M frames in all; …`(10초에 한 줄까지)와, 그동안 섞지 못했거나 더 섞은 프레임 수 |

옵션 화면의 오디오 칸([AUDIO-02.6~02.9](../../Design/Decisions.md#audio-02-소리-라이브러리와-어긋남-로그)):

| 옵션 | FMOD | PhantomAudio |
| --- | --- | --- |
| `Output` | `Automatic`, `WASAPI`, `ASIO` | `WASAPI`(공유 모드), `WASAPI Exclusive`(장치를 혼자 쥠) |
| `Driver` | `Default`와 장치 이름. `Default`는 그때의 기본 장치로 가고, 그 뒤 Windows의 기본 장치가 바뀌어도 따라가지 않는다 | `Default`와 장치 이름. `Default`는 Windows의 기본 장치를 따라간다 |
| `Audio buffer`의 목록 | 32·64·128·256·512·1024 샘플 | `Default`(장치의 기본 버퍼), 여섯 길이 가운데 장치가 그대로 여는 것, 장치가 여는 가장 짧은 길이. 긴 것부터, 한 번씩 |
| 버퍼를 고르면 | 저장하고 다음 시작부터 쓴다. 그때까지 안내 칸에 다시 시작 안내 | 바로 그 버퍼로 다시 열고 저장한다. 열지 못하면 이유를 보이고 저장하지 않는다 |
| 목록에서 고른 것으로 보이는 줄 | 저장한 길이 | 지금 열린 길이 |
| 버퍼의 저장 | `DspBufferLength`, 첫 값 256 | `PhantomAudioBufferLength`, 첫 값 `Default` |
| `Strict clock sync` | 흐리게 보이고 눌리지 않는다 | ON/OFF 스위치. 고르면 바로 적용하고 저장한다(`StrictClockSync`, 첫 값 꺼짐). 시작할 때도 적용한다 |
| `Latency` | `—` | 출력이 알려 준 지연(섞인 때부터 들릴 때까지), ms 정수 |

- `Latency`는 보이기만 한다. 게임의 어떤 시각·오프셋 계산도 이것과 버퍼 길이를 읽지 않는다.
  서랍이 보이는 동안 프레임마다 다시 읽고, 보이는 숫자가 달라질 때만 다시 그린다(버퍼·장치를 바꾼 직후에는 출력이 잠깐 옛 값을 알린다).

PhantomAudio의 `Audio buffer` 목록([AUDIO-02.8](../../Design/Decisions.md#audio-02-소리-라이브러리와-어긋남-로그)):

- 지금 소리를 내는 출력과 장치의 목록이다. 출력이나 장치를 바꾸면 그 장치의 목록으로 다시 만든다.
- 장치가 저절로 바뀌어도 따라간다(`Driver`가 `Default`일 때 Windows의 기본 장치가 바뀜, 장치를 꽂거나 뽑음). 서랍이 보이는
  동안 프레임마다 출력, 장치, 장치가 여는 길이, 열린 길이, 장치 이름 목록을 보여 준 것과 견주고, 달라졌을 때만 `Output`·`Driver`·
  `Audio buffer` 줄을 다시 만든다. 닫혀 있는 동안 바뀐 것은 열 때 맞춘다. 펼쳐 둔 목록은 줄이 바뀔 때 닫힌다. 저장 값은 그대로다.
- 장치가 여는 가장 짧은 길이는 엔진이 알려 준 값(`AudioBufferLengths::least`)이다. 기본 버퍼와 같으면 `Default` 줄이 그것이다.
  장치 없이 도는 출력은 어떤 길이든 받으므로 그 줄이 없다.

| 장치(48 kHz, 기본 버퍼 480) | 목록 |
| --- | --- |
| 가장 짧은 길이 144(`WASAPI Exclusive`) | `Default`, 256, 144 |
| 가장 짧은 길이 128, 32씩 길어짐(공유) | `Default`, 256, 128 |
| 가장 짧은 길이 32 | `Default`, 256, 128, 64, 32 |
| 기본 버퍼만 엶 | `Default` |

- 저장한 길이는 목록에서 고를 때만 바뀐다. 지금 장치가 그 길이를 그대로 열지 못하면 가까운 길이로 열리고, 저장 값은 그대로다.
  그 길이를 여는 장치로 돌아가면 다시 그 길이로 열린다.
- 고른 것으로 보이는 줄은 지금 열린 길이다.

| 저장한 길이 | 장치 | 열린 길이 | 보이는 줄 |
| --- | --- | --- | --- |
| `Default` | 어느 장치든 | 기본 버퍼 | `Default` |
| 32 | 가장 짧은 길이 144 | 144 | 144 |
| 144 | 가장 짧은 길이 128, 32씩 길어짐 | 160 | 160(목록에 없던 길이라 줄을 넣는다) |
| 144 | 기본 버퍼만 엶 | 기본 버퍼 | `Default` |

`WASAPI Exclusive`([AUDIO-02.11](../../Design/Decisions.md#audio-02-소리-라이브러리와-어긋남-로그)):

| 경우 | 동작 |
| --- | --- |
| 고름 | 바로 장치를 혼자 쥔다. 그 장치에서 다른 프로그램의 소리가 나지 않고, Windows 음량 믹서의 게임 음량이 듣지 않는다(게임 안의 음량만) |
| 쥐지 못함 | 공유 모드로 소리를 내고 안내 칸에 출력 대체 안내와 지금 출력(`WASAPI`)이 나온다. 저장 값은 그대로다 |
| 창이 뒤로 감 | `AudioDeviceHold`가 정한다: 채보가 진행 중이면 그대로 쥐고, 아니면 0.5초 뒤에 놓는다(공유 모드로 이어 냄). 창이 앞으로 오면 바로 다시 쥔다 |
| 시작·Resume | 놓았던 장치를 먼저 쥐고 나서 두 시계를 읽는다(`GameplaySessionController::ScheduleGameplay`) |
| 놓은 동안의 안내 | 놓기 전 그대로다(게임이 스스로 놓은 것은 대체가 아니다. 쥐지 못해 나온 안내는 창을 오가도 그대로 있다) |
| 놓은 동안의 `Audio buffer` 목록 | 놓기 전 그대로다(쥐었을 때의 목록). 그동안 장치가 바뀐 것은 다시 쥔 뒤에 맞춘다. 쥐지 못해 공유 모드로 내는 동안은 공유 출력의 목록이다. 어느 때도 저장 값은 그대로다 |
| 플레이 중 장치를 잃음 | 공유 모드로 기본 장치에 이어 내고 출력 대체 안내가 나온다. 다시 쥐는 때는 출력·장치를 다시 고를 때와, 게임이 장치를 놓았다가(창이 뒤로 감) 다시 쥘 때다 |

- 채보가 진행 중인지는 플레이 화면이 프레임마다 알린다: 플레이 중, 시작 시각을 두 시계에 잡아 둔 때, 끝난 뒤 결과가 뜨기 전.
  로딩과 일시정지는 아니다.
- 게임의 시각·오프셋 계산은 어느 출력에서나 같다. 출력이 바뀌는 순간의 맞춤은 라이브러리가 한다
  ([엔진 문서](../../../Dependencies/PhantomCore/Docs/AudioOutput.md)).

`Option.ini`에 직접 쓴 값이 PhantomAudio에서 뜻하는 것:

| 값 | PhantomAudio에서 |
| --- | --- |
| 출력 `Automatic`·`WASAPI` | 둘 다 WASAPI 공유다 |
| 출력 `ASIO` | 열지 않는다. 고르면 이유를 보이고 앞의 출력으로 돌아간다. `Option.ini`에 있으면 WASAPI 공유로 시작하고 안내 칸이 바뀐 출력을 알린다 |
| 출력 `WASAPIExclusive`(FMOD에서) | FMOD에는 없는 출력이다. WASAPI로 시작하고 안내 칸이 바뀐 출력을 알린다 |
| `PhantomAudioBufferLength`의 길이 | 요청하는 블록 길이다. 장치가 여는 가장 짧은 길이보다 짧으면 그 길이로 열고(예: 공유 모드에서 `32`·`64` → 128), 기본 주기(보통 10 ms) 이상이면 기본 버퍼로 연다(48 kHz 장치에서 `512`·`1024`는 `Default`와 같은 버퍼). 열린 길이는 시작 로그의 `playing on` 줄에 있다 |

## 어긋남 로그

차트 시각은 QPC로 가고, 음악과 예약한 소리([미리 아는 소리](#미리-아는-소리))는 믹서 clock으로 간다. 둘은 시작·Resume·Rewind·이동 때 한 번 잇는다
([음악 시작과 재정렬](#음악-시작과-재정렬)). 그 뒤 믹서가 뒤처지면(프로세스가 멈췄다 깨어남) 뒤의 소리가 그만큼 늦게 들린다.
`AudioDriftLog`가 이것을 게임 로그에 적는다. 시계는 고치지 않는다.

- 재는 값: 플레이가 흐르는 update마다, 그 update의 clock snapshot으로 `믹서 clock이 가리키는 차트 시각 − 차트 시각`.
  배속을 나눈 실제 시간이다. 음수면 소리가 늦다. 섞는 시각을 재므로 출력의 지연이 바뀐 것은 여기에 보이지 않는다.
- 줄: `audio drift: music and scheduled sounds are 155.0 ms behind chart time at 83.214 s`(이르면 `ahead of`).
  끝의 시각은 줄을 적은 때의 차트 시각이다.

| 규칙 | 값 |
| --- | --- |
| 적는 차이 | 10 ms 이상 |
| 이어져야 하는 시간 | 2.5초 |
| 다음 줄 | 적은 값에서 다시 10 ms 이상 움직였을 때(더 벌어지거나 돌아오거나) |
| 줄 수 | 시계를 다시 이을 때까지 8줄. 여덟째 줄이 그 뒤는 적지 않는다고 알린다 |

- 2.5초인 이유: 엔진이 다듬은 clock은 최근 2초의 mixer wake에 기대므로, mixer가 늦게 깬 뒤 2초 동안 한 wake 가까이 틀릴 수 있다.
  그것은 어긋남이 아니다. 같은 이유로 멈춘 것은 2초 뒤에야 clock에 보이고, 줄은 멈춘 뒤 4~5초에 적힌다.
- Debug 재생(시계를 손으로 움직임), 일시정지, MP4 내보내기(`Offline`은 QPC를 clock에서 계산한다)에서는 차이가 없어 줄도 없다.
- PhantomAudio는 건너뛰므로 멈춘 뒤에도 이 줄이 나오지 않는다([PhantomAudio에서 다른 것](#phantomaudio에서-다른-것)).

## 검증

`Tests/Rhythm/Submodules/SampleRestartGateTests.cpp`·`TimelineCursorTests.cpp`·`ReplayTests.cpp`(`TestReplayCues`)·`SoundPolicyTests.cpp`·`YmeEffectsTests.cpp`,
`Tests/Presentation/GameplayAudioRetirementTests.cpp`·`GameplayPauseTests.cpp`(`TestAudioDriftLog`),
`OptionsPanelTests.cpp`(`TestMiddlewareEntries`), 측정은 `GameplayTimingProbe.cpp`.
엔진 백엔드로 섞는 러너는 PhantomAudio에서 돌고, `Test.ps1 -AudioMiddleware FMOD`로 FMOD에서도 돌린다.
