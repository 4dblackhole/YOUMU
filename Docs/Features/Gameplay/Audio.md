# 플레이 오디오

파일 등록·자원 준비·메트로놈: `GameFlow/Submodules/GameplayAudioSession.*`. 모드별 기본 타격음 파일 목록은
`Client/Presentation/ModePresentation.cpp`의 등록부가 소유합니다.
규칙별 정책: `YOUMU.Modes/Taiko/Submodules/TaikoSoundPolicy.cpp`, 공통 ID: `TaikoSoundIds.h`.
실제 재생: `Client/Audio/GameplayAudioRouter.*`. 엔진 API 변경 때만 엔진 Audio 문서를 읽습니다.

파일 등록은 라우터의 `RegisterSound`가 SoundId와 경로를 연결하고
`AudioSystem::LoadSound`로 Clip을 로드합니다. 플레이 음악은 [음악 불러오기](#음악-불러오기) 옵션의 방식, 히트사운드는
SampleAsync 방식이며 전역 파일 자동 검색이나 캐시는 없습니다. 압축 파일의 디코딩은
엔진의 공통 DecodeAudioPcm이 맡고 FMOD는 준비한 원본 sample rate의 float PCM을 재생합니다.
MP3의 Info/LAME 패딩은 여기서 한 번 제거하며 파형 분석도 같은 함수를 사용합니다.
`한꺼번에`는 음원 전체 PCM을 메모리에 준비하므로 파일 크기보다 메모리 사용량이 큽니다.
음악/히트사운드의 0ms는 이 유효 PCM의 샘플 0이며 의도된 무음은 보존합니다. 같은 Sample을 가리키는
SoundId 별칭은 하나의 활성 Voice를 공유합니다. 이전 재생이 끝나기 전에 같은
Sample을 다시 요청하면 새 Channel을 만들지 않고 기존 Channel의 위치를 처음으로
되돌려 재생하며, 끝난 뒤 요청한 경우에만 새 Voice를 만듭니다.
즉시 재생에서 이 되돌리기는 `SampleRestartGate`를 거칩니다. 믹서 시계(DSP clock)가 마지막
되돌리기 이후 그대로이고 버스·음량·음높이가 같으면 믹서가 아직 그 Voice를 읽지 않았으므로
다시 보내지 않습니다. 하나라도 다르면 지금처럼 되돌려 마지막 요청이 남고, 시계가 0(알 수 없음)이면
항상 보냅니다. 예약 재생은 거치지 않으며 그 Voice의 기록을 지웁니다. 요청의 출처(노트·모드)는
보지 않으므로 밀집 틱처럼 한 믹스 주기에 몰린 재시작만 줄어듭니다([PERF-01](../../Design/Decisions.md#perf-01-밀집-틱의-표시와-소리)). 재생 관리자는 재생 중
Clip/Bus의 공유 소유권을 유지합니다. 오디오 장치와 FMOD system은 `Run`이
소유하는 AudioSystem 하나가 관리합니다.

## 음악 불러오기

옵션 `MusicLoading`(사용자 결정 2026-12-03). 플레이·미리듣기·에디터가 `MusicLoadMode`(`Client/App/MusicLoadMode.h`) 하나로 엔진의
로딩 방식을 고르므로 동작이 같습니다. 이미 불러온 음악은 바꾸지 않습니다.

- `한꺼번에`(`whole`, 기본): 곡 전체를 풀고 나서 재생합니다(`StreamAsyncAccurate`).
- `더블 버퍼링`(`double`): 6분짜리 칸 두 개만 씁니다(`StreamAsyncBuffered`).
  - 로딩 때 첫 6분을 모두 풀고, 끝나자마자 다음 6분을 1분에 걸쳐 고르게 풉니다. 다음 칸으로 넘어갈 때마다 그다음 6분을 같은 속도로 풉니다.
  - 칸 밖으로 이동하면 그 자리의 2초만 먼저 풀고 이어 재생하며, 나머지는 같은 속도로 채웁니다.
  - 음높이를 유지하는 배속, MP3·OGG가 아닌 음원, 길이가 적혀 있지 않은 음원은 한꺼번에 풉니다.

재생 중 소리가 모자라 무음이 나갔으면 그 횟수를 음악을 놓을 때 로그에 남깁니다. 두 방식의 소리는 샘플까지 같습니다. 큰 PCM은 엔진의 배경 스레드에서 해제하므로 화면 전환이 멈칫하지 않습니다.

YME 표의 실제 참조 항목만 세션의 HitSoundFiles에 모읍니다. 비동기 Clip을 등록한 뒤
이미지 준비와 함께 PCM 로딩을 진행하며, cold 샘플과 음악 Voice 준비가 끝나 실제
Gameplay가 시작한 뒤 플레이 화면을 표시합니다. 소유권과 캐시 무효화 규칙은
[자원 로딩](../ResourceLoading.md)을 참고합니다.
Controller는 2ms 주기로 Loading/Ready/Failed를 확인하며, 준비가 끝난 시점에 QPC/DSP를 고정하고
음악을 예약합니다. 종료 Clip은 엔진 RetireClip으로 안전한 해제를 기다립니다.
라우터 종료는 공유 참조 수가 아닌 등록 별칭의 마지막 소유를 기준으로 Clip을 한 번 퇴역시킵니다.
Stop 실패나 예외로 전역 재생 관리자가 Voice를 보유하더라도 퇴역 등록은 생략하지 않습니다.
종료된 Voice를 수거한 뒤에도 준비 중인 Clip은 오디오 서비스가 보관하고 Ready/Failed 뒤 해제합니다.
히트사운드/음악 로딩 실패는 시작·재개를 막고 오류와 ESC 메뉴를 표시합니다.
실패 후 Retry는 파일을 다시 로드하고 새 시도를 시작하며, 정상 Retry는 기존 자산을 재사용합니다.
라우터는 성공한 자동화 값이 같으면 native setter를 반복하지 않고, Voice 종료 확인은
공통 PlaybackManager에 맡깁니다. SceneGameClient의 native 유지관리 주기는 2ms이며
입력 판정이나 DSP 예약 시각은 이 주기로 양자화하지 않습니다.

풍선 완료 cue는 선택한 스킨의 `HitSounds/TaikoMode/pop.wav`를 사용하며 파일이
없으면 내장 기본 스킨의 같은 파일로 대체합니다.

일반 플레이의 음악은 `PrepareMusicAt`으로 일시정지 Voice를 준비한 뒤
Voice의 PreparationState가 Ready인지 확인하고 `StartPreparedMusic`으로 차트 0ms의 소스 시작을 예약하며,
`RhythmTimer::ToDspClock`과 FMOD `setDelay`로 mixer sample clock에 연결합니다.
Pattern Offset은 노트 시각에 더하고 음악 시작 시각은 옮기지 않습니다.
플레이 타이머는 항상 최소 −2000ms에서 시작하며 첫 박자와 노트 이동 거리에 따라
더 이른 시각에서 시작할 수 있습니다. [Pause](Pause.md)의 Resume/Rewind와 Debug의 Space 재개는
살아 있는 배경음악 Voice를 Pause로 유지하고 히트사운드·틱 음성만 정지합니다.
Resume/Rewind/정상 Retry는 같은 음악 Voice의 위치를 재정렬하고 새 QPC/DSP 기준으로 재예약합니다.
히트사운드·틱·입력 피드백의 이전 Voice는 재생하지 않습니다. 현재 배경음악은 Music.Track 하나이고, 없는 곡은 등록하지 않고 같은 시계로 히트사운드만 재생합니다
([배경소리](../../Formats/Ymm.md#배경소리)).
Raw Input 히트사운드는 timestamp를 판정에만 사용하고 즉시 재생합니다.
장시간 QPC/DSP 드리프트가 입력음을 미래로 예약하여 지연시키지 않도록 분리합니다.
기존 음악 채널이 종료된 경우에만 새 paused Voice를 생성합니다. 내부 초기 탐색과 요청 위치의
탐색 순서는 엔진 Voice가 관리하고 Client는 PreparationState의 Loading/Ready/Failed를 확인합니다.
여러 탐색 요청은 native 탐색을 겹치지 않게 처리하며 최신 목표 위치로 준비합니다.
비동기 탐색 중에는 게임 시각을 고정하며, 완료 후 새 clock snapshot으로 두 시계에 동일한
20ms 준비 여유를 예약합니다. 예약 시점 전 입력은 판정하지 않고 그 이후 입력부터 처리합니다.
음악 준비/예약 실패는 Pause에서 오류를 표시하며 자동으로 게임 시간만 진행시키지 않습니다. 양수 시각은 같은 us의
음원 소스 위치로 탐색하고 음수 시각은 소스 0을 새 차트 0ms의 DSP 시각까지 기다리게 합니다.
정확한 MP3 탐색표는 비동기 로딩 중에 준비합니다. 음악 길이 이후의 재개는 음악 없이 진행합니다.
이동/Retry 시 히트사운드 bus 볼륨과 DSP bypass를 기본 상태로 돌린 뒤 이동 위치의 자동화를
적용하여 이전 위치의 효과가 남지 않게 합니다. 음악/UI 볼륨은 변경하지 않습니다.

### 개별 오프셋

osu!처럼 **패턴(난이도)마다** 따로 두는 오프셋입니다(사용자 지시·결정 2026-11-21).

- 저장: 게임 폴더 `Data/LocalOffsets.txt`(`LocalOffsetStore`). 한 줄에 `<ms>`, 탭, `<패턴 키>`, 키는 기록 DB와 같은 정규화된 절대 경로(소문자)입니다.
  0은 저장하지 않고, 값은 ±1000 ms로 제한합니다. 파일은 임시 파일을 쓴 뒤 바꿔치기합니다.
- 적용: 곡 선택이 진입 요청에 그 패턴의 값을 넣고(`GameplayLaunchRequest::localOffsetMs`), 세션은 글로벌 + 개별 오프셋으로
  노트·효과 시각을 컴파일합니다(`CompiledOffset`). YMP Pattern Offset은 채보 데이터라 따로 그대로 더해집니다. 에디터는 글로벌 오프셋만 씁니다.
- 플레이 중 조절: 첫 노트의 시각이 오기 전(Loading·Gameplay)에 `+`/`-`(숫자 패드 포함)로 5 ms, Alt와 함께 1 ms, Shift와 함께 20 ms씩 바꿉니다.
  모드 키로 지정된 키는 노트 입력이 우선입니다. 일시정지 중과 첫 노트 시각 이후에는 바뀌지 않습니다.
  바뀌면 화면 위쪽에 "개별 오프셋 +5 ms"가 1.5초 동안 보입니다(`GameplayOffsetNotice`).
- 동작 방식: 이미 재생 중인 음악은 건드리지 않고 차트 시계를 바뀐 만큼 뒤로 옮깁니다(`RhythmTimer::ShiftTimeline`, QPC·DSP 대응 함께).
  그 뒤 음악을 다시 맞추는 모든 경우(시작·재개·되감기·Retry)에는 음원 위치를 차트 시각 + 누적 변경량으로 준비합니다(`GameplayAudioSession::SetMusicLead`).
- 로딩 화면의 플레이 설정 판에서도 −/+ 버튼으로 같은 규칙대로 바꿉니다([Presentation](Presentation.md)).
- 저장 시점: 씬을 나갈 때 바뀐 값이 있으면 저장합니다. 결과 화면의 Retry는 저장된 값을 다시 읽어 새 세션을 만듭니다.

### 측정으로 확인한 것

[GameplayTimingProbe](../../../Tests/Presentation/README.md#gameplaytimingprobe)로 이 PC(i5-7600 4코어, FMOD WASAPI 48 kHz, DSP 버퍼 256×4,
360 Hz)에서 잰 결론입니다. 같은 하네스로 다시 잴 수 있으며, 다른 무거운 작업이 없을 때 잽니다.

- **재생 중 누적 어긋남은 없습니다.** QPC와 오디오 장치 시계의 차이는 약 −2 ppm(3분에 0.3 ms)이고, Accelerate(음높이 유지 켬·끔)와
  창 최소화 뒤 복귀도 같았습니다. 그래서 재생 중 재동기화는 두지 않습니다.
- **시작·재개 때마다 달라지던 오프셋**(폭 약 11 ms)은 FMOD mixer가 약 10 ms마다 블록 1~2개를 한꺼번에 처리해 DSP 시계가 계단으로 움직이는데,
  기준점이 그 계단 값을 QPC와 그대로 짝지었기 때문이었습니다. 엔진이 블록 계단을 보간한 스냅샷을 내도록 고쳐(PhantomCore#21) 흔들림이 약 0.04 ms가
  됐습니다. 기준점과 위치 읽기는 스냅샷, "이미 섞었는가" 비교는 날값을 씁니다([Rules](Rules.md#한-개의-타이머)).
- **즉시 재생 소리는 다음 mix까지 기다립니다**(중앙값 5 ms, 최대 약 10.7 ms). 판정은 입력의 QPC 시각을 쓰므로 영향이 없습니다.
- **밀집 Buzz**: Release는 1024분할에서도 360 FPS를 지키고 틱 소리 요청 지연이 1 ms 미만입니다. Debug는 256·1024분할에서 FPS·Update 빈도가
  떨어져 틱 요청이 몇 ms 늦어질 수 있습니다. 틱 그리기와 같은 clip 재시작 규칙은 [PERF-01](../../Design/Decisions.md#perf-01-밀집-틱의-표시와-소리)입니다.
- **게임 루프가 30~165 ms 멈추는 현상**은 게임 안이 아니라 다른 프로세스가 4코어를 모두 차지할 때 생깁니다(아무 일도 하지 않는 대조 프로세스도
  같이 늦게 깨어났고, CPU 부하로 재현됨). 측정과 시간 검사는 빌드·분석과 겹치지 않게 돌립니다([작업 방식](../../Contributing/Workflow.md#검증과-공유-잠금)).
- **Accelerate 로딩**이 길어 보이는 것은 멈춤이 아니라 BGM 음정 유지용 PCM 변환(time-stretch)을 기다리는 시간입니다. Debug 빌드에서는 Release보다
  약 16배 느립니다. 준비 막대는 파일 수로 채워지므로 그동안 음악 파일 칸 앞에서 멈춰 있습니다([Presentation](Presentation.md)).

## 상태 기반 히트사운드

노트 규칙은 직접 FMOD를 호출하지 않습니다. 상태 전이인 `NoteEvent`를 만들고
`INoteSoundPolicy`가 이를 `AudioCueRequest`로 변환합니다. binding은 event,
이전/다음 상태, 판정 등급, hit index, tick index를 조건으로 사용할 수 있습니다.

- 큰 노트는 Good 이상인 첫 번째 accepted hit(`hitIndex == 0`)에서만 전용
  사운드를 냅니다.
- 범위 밖 입력은 노트 전용 사운드가 아니라 `UserInputFeedback` bus의 일반
  Don/Kat 사운드를 냅니다.
- 홀드 tick은 `TickAccepted`마다 한 번만 `TickSound` bus로 전달됩니다.
- 뎅뎅의 `HitAccepted`는 횟수의 홀짝이 아니라 실제 `inputAction`으로 Don/Kat를 선택합니다.
  캇으로 시작해도 Kat 사운드가 나오며, YMP의 명시적 히트사운드 지정은 그대로 우선합니다.
  교대 거부는 노트 전용 cue를 만들지 않고 기존의 일반 입력 피드백을 사용합니다.

이 분리 덕분에 같은 노트 규칙을 유지한 채 스킨별 파일, 볼륨, pitch, pan,
우선순위와 bus를 바꿀 수 있습니다.

## 실시간 오디오 효과

YME Sounds의 `#Volume`, `#ReverbSend`, `#LowPassCutoff`, `#HighPassCutoff` 자동화는
`PlaySession::EvaluateAutomation`에서 timeline 값으로 평가한 후
`GameplayAudioRouter`가 엔진 bus/effect에 적용합니다. 명령은 종류/대상별 시간 인덱스로
최신 값만 조회하고 같은 시각의 Controller/Presenter 조회는 평가 결과를 공유합니다.
대상이 같은 실제 출력에 연결되는 경우에도 원래 명령 순서대로 적용합니다.
Reverb/필터 DSP는 세션 진입에 미리 만들고 bypass 상태로 두며 첫 자동화부터 활성화합니다.
향후 compressor,
delay 또는 모드 전용 효과는 차트 명령과 라우터 mapping을 추가하되 노트
규칙에서는 FMOD 타입을 참조하지 않습니다.

기본 히트사운드는 수락한 입력에 맞는 Don/Kat이며 명시적 hitsound도
지원합니다. 이는 게임별 라우터를 거치며 새 오디오 채널 정책을 추가하지 않습니다.

`#Volume`은 히트사운드 크기를 제어하며 대상은 HitSound/TickSound/UserInputFeedback입니다.
음악과 UI 볼륨은 이 명령으로 변경할 수 없습니다.
플레이어 음량(옵션 패널의 Master·Music·Effects)은 bus의 기본 크기입니다. `Music` bus는 음악 음량,
나머지 bus는 효과음 음량을 쓰고 `#Volume` 값은 그 위에 곱하며, 자동화를 초기화하면 플레이어 음량으로 돌아갑니다.
값은 실행 요청에 복사한 진입 당시 설정입니다([음량](../TextManagement.md#음량)). 히트사운드 표는 YME가 소유하고
등록할 파일은 YME 폴더 기준으로 해석합니다. YMP는 Effect file과 노트별 표 인덱스만
참조합니다. 지점/Area 및 보간식 문법은 [YME](../../Formats/Yme.md)가 기준입니다.

표시 배치·키빔·노트 이미지와 스킨 경로는 [Presentation](Presentation.md)이 소유합니다.
