# 크래시 진단 기록

실행마다 로그 파일을, 죽거나 멈춘 순간에는 덤프 파일을 남긴다. 기록은 그 PC에만 남고 어디로도 보내지 않는다.
엔진 쪽 계약(받는 쪽 인터페이스, 장치 끊김 보고서, 멈춤 감시, 덤프, 검증 메시지, GPU 크래시 덤프)은
[엔진 진단 기록](../../Dependencies/PhantomCore/Docs/EngineDiagnostics.md)이 소유한다. 여기에는 게임이 남기는 것만 적는다.

## 남는 파일

| 위치(게임 폴더 = 실행 파일 폴더) | 내용 | 보관 |
| --- | --- | --- |
| `Data/Logs/youmu-YYYYMMDD-HHMMSS.log` | 실행 한 번의 로그(UTF-8) | 최근 10개(`game_log::KeptLogFiles`), 시작할 때 정리 |
| `Data/Crash/youmu-YYYYMMDD-HHMMSS-<사유>.dmp` | 죽거나 멈춘 순간의 덤프 | 최근 5개(`KeptCrashDumps`) |
| `Data/Crash/youmu-YYYYMMDD-HHMMSS-gpu…` | [GPU 크래시 덤프](#gpu-크래시-덤프nvidia-aftermath) 묶음 | 지우지 않음 |

- 폴더에 쓸 수 없으면 로그·덤프 없이 실행한다. 덤프를 켜지 못하면 로그에 `crash dumps are off: …`.
- 문제가 나면 두 폴더에서 이름의 시각이 가장 늦은 파일을 본다. 개발자에게는 로그와 같은 시각의 덤프를 함께 보낸다.

## 일반 실행과 감시 모드

실행 파일은 둘이다. 어느 쪽도 `Option.ini`를 바꾸지 않는다.

| 실행 파일(빌드 구성) | 모드 | 남는 것 |
| --- | --- | --- |
| `<게임 이름>.exe`(Release) | 일반. 인자 `--diagnostics=watch`가 있으면 감시 | 로그, 덤프, 문제가 났을 때의 최근 2분 통계, 오류 창. 1초마다 쓰는 것 없음 |
| `<게임 이름> QA.exe`(QA) | 언제나 감시 | 일반 기록 + [DRED](#장치-제거-추가-정보dred) + 1초 통계 줄 + [작업](#메인-루프-밖의-작업) 시작·끝 줄 + 멈춤 한도 3초 + 빌림 검사 |

- QA는 Release 최적화에 엔진의 [빌림 검사](../../Dependencies/PhantomCore/Docs/BorrowedPointers.md)를 켠 구성이다
  ([ARC-02.4](../Design/Decisions.md#arc-02-빌린-포인터-검사)). 빌림이 남은 채 객체가 소멸하면 그 자리에서 멈추고,
  `-terminate.dmp`와 로그의 `crash cause:` 줄이 객체와 빌린 자리(소스 파일·줄)를 남긴다. 보통 실행 파일은 검사하지 않는다.
- QA 실행 파일 이름은 Client 프로젝트의 `TargetName`(게임 이름 + ` QA`)이다. 전처리기 정의 `YOUMU_QA_BUILD`가 감시 모드를
  켠다(`LaunchDiagnostics`). QA에서는 `--diagnostics=watch`를 줘도 같다.

- 로그의 `mode: normal`, `mode: watch (--diagnostics=watch): …` 또는 `mode: watch (QA build): …` 줄이 모드와 그 까닭을 말한다.
  감시 모드의 창 제목 끝(버전 뒤)에는 `[감시 모드]`가 붙는다(언어 파일 `Startup.watchTitle`).
- 감시 모드는 켜는 쪽으로만 합친다. [그래픽 장치 시험 설정](#그래픽-장치-시험-설정)은 건드리지 않는다
  (화면 동작이 달라지면 일반 실행과 비교할 수 없다).
- 멈춤 한도: 일반 10초(`GameDiagnostics::MainLoopStallSeconds`), 감시 3초(`WatchedMainLoopStallSeconds`).
  Windows가 멈춘 드라이버를 약 10초 뒤 되살리므로 10초 한도로는 그 사이의 `-stall.dmp`를 남기지 못한다.
- 1초 통계 줄은 [최근 통계](#문제가-났을-때-적히는-것)와 같은 모양이다. 디스크 도착을 기다리지 않으므로 프로세스가 밖에서
  끝나도 마지막 1초가 남지만 PC가 통째로 꺼지면 마지막 몇 초는 없을 수 있다.
  실행 한 번에 16MB(`WatchLogBytes`, 약 하루치)까지만 적는다. 사건 줄은 계속 적는다.

## 로그에 적히는 것

정상 실행은 수십 줄이다. 한 줄은 `[시:분:초.밀리초] 내용`.

| 줄 | 언제 | 뜻 |
| --- | --- | --- |
| `YOUMU <버전>, built <날짜> <시각> (Release)` | 시작 | [게임 버전](TextManagement.md#게임-이름과-버전-변경), 빌드 날짜·시각·구성(`Debug`, `Release`, `QA`). 보관한 PDB와 짝을 찾는 열쇠 |
| `windows …` | 시작 | Windows 빌드, 논리 프로세서 수, 메모리 |
| `start: scene YOUMU.Lobby, smoke test no, crash test none` | 시작 | 첫 Scene, smoke 여부, 크래시 시험 이름 |
| `mode: …` | 시작 | 일반/감시 |
| `startup error: …` | 시작 실패 | 자산 설치 실패, 잘못된 `--crash-test=`, `Run` 밖으로 나온 예외 |
| `Option.ini was not read: …` | 시작 | 기본값을 쓴 키와 원인([Option.ini](TextManagement.md#optionini)) |
| `options: …` | 시작 | 소리 라이브러리(`FMOD`, `PhantomAudio`)·오디오 출력·버퍼·Strict clock sync, 언어, 스킨, Songs 폴더, DRED |
| `graphics switches: …` | 시작 | `Option.ini`가 요청한 시험 설정. 빌드가 무시하면 `ignored by this build,`가 붙음 |
| `texts: …` | 시작 | 언어 파일에서 버린 항목 |
| `engine: …` | 장치 생성 뒤, 값이 바뀔 때 | 엔진 기록(어댑터·드라이버, 스왑 체인, 실제로 쓴 설정, 창, 검증 메시지). 형식은 엔진 문서 |
| `scene: YOUMU.Lobby` | 화면 전환 | 지금 Scene ID |
| `audio cues: N cues, N new voices, N restarts, N skipped in the same mix, N unregistered, N failed` | 플레이 세션 끝(cue가 있을 때) | 라우터가 받은 소리 cue(히트사운드·메트로놈)가 어떻게 끝났는지(`GameplayAudioRouter::CueCounts`): 새 voice, 재생 중인 Sample 다시 시작, 같은 믹서 주기이거나 예약이 5 ms 안에 겹쳐 건너뜀([PERF-01](../Design/Decisions.md#perf-01-밀집-틱의-표시와-소리)), 등록 안 된 SoundId, 엔진 거절 |
| `audio drift: music and scheduled sounds are N ms behind chart time at T s` | 플레이 중 음악이 차트 시각에서 10 ms 넘게 벌어졌을 때 | [어긋남 로그](Gameplay/Audio.md#어긋남-로그). `ahead of`면 소리가 이르다 |
| `exit code N` | 끝 | `Run`의 종료 코드. 0이 정상 |

### 폴더 이름 가리기

로그를 남에게 건넬 수 있으므로 게임 폴더는 `<game>`, Windows 사용자 프로필 폴더는 `%USERPROFILE%`로 바꿔 적는다(경로를 `/`로 적은 문구도 같다).
대소문자까지 같은 경우만 바꾼다. 그 밖의 위치(다른 드라이브의 Songs 폴더 등)는 그대로 적힌다.
크래시·멈춤 처리기의 줄도 할당 없이 같게 바꾼다(`game_log::WritePlain`). 1초 통계 줄(`WriteRaw`)에는 경로가 없다.
`crash cause:` 줄의 소스 파일은 빌드한 소스 폴더를 뺀 저장소 기준 경로다(`BuildSourceRoot`, 예: `Client\App\YOUMUGame.cpp(447)`).

## 문제가 났을 때 적히는 것

1초 표본을 최근 120개(2분, `RecentStatistics::Capacity`)까지 메모리에 두었다가 아래 경우에만 로그에 쏟는다.

| 경우 | 줄 | 함께 적히는 것 |
| --- | --- | --- |
| 그래픽 장치 끊김 | `graphics device lost: …` | 실패한 호출·결과, 제거 사유, 프레임 번호·화면 크기·draw 수, 그래픽 메모리, DRED 줄(끈 실행은 켜는 법), GPU 덤프 상태·파일, `work in progress`, 최근 통계 |
| 실행을 끝낸 예외 | `fatal error: …` | 예외 문구, 최근 통계(장치 끊김 뒤에 오면 다시 적지 않음) |
| 메인 루프가 한도 동안 한 바퀴도 못 돎 | `main loop stalled: …` | 멈춘 시간, 메인 스레드 ID, 그 전까지 돈 횟수, `work in progress`, 최근 통계, `-stall.dmp`. 풀리면 `main loop resumed after … s` |
| 잡히지 않은 예외로 죽음 | `crash: …` | 사유, 예외 코드·주소, 스레드 ID, 덤프 파일 이름, 원인 글(`crash cause:` 줄, 있을 때), 최근 통계 |

멈춤은 창을 끌거나 크기를 바꾸는 동안, 메뉴·대화 상자, 디버거 중단에는 알리지 않는다(엔진이 구분).

최근 통계는 `recent statistics, N seconds, oldest first:` 아래에 한 줄이 1초다.

| 칸 | 뜻 |
| --- | --- |
| `1s`, 마지막 칸 | 엔진 시작 뒤 지난 초, 그때의 Scene ID |
| `fps`, `ups`, `draws A/B` | 그 1초의 렌더 프레임 수, Update 수, 프레임당 draw call 평균 / 최대 |
| `longest … us` | 가장 길었던 메인 루프 한 바퀴(µs). 한 번의 끊김이 보인다 |
| `vram A/B MB` | 쓰는 그래픽 메모리 / Windows가 허용한 예산 |
| `memory`, `handles` | 프로세스 메모리와 커널 핸들 수. 계속 늘면 해제되지 않는 것이 있다 |
| `heap N changes` | 한 프레임의 descriptor heap 변경 최대. 1이 정상 |
| `A/B blocks`, `A/B targets` | 텍스처 heap의 64칸 묶음, render target 칸의 사용 / 전체. 다 차면 새로 만들 수 없다 |
| `text P pages N new E evicted` | 글자 아틀라스 장 수, 새로 구운 글자 수, 비운 장 수. 화면이 그대로인데 `new`·`evicted`가 계속 나오면 아틀라스가 모자란다 |

## 메인 루프 밖의 작업

게임 루프가 아닌 스레드의 일을 엔진 `BackgroundWork`로 표시하고 `Client/Diagnostics/BackgroundWorkLog`가 로그에 적는다.

| 표시하는 곳 | 이름 |
| --- | --- |
| Client 곡 선택 | `read song list`, `read records`, `open record`, `open chart in editor`, `convert osu! folder`, `place converted charts` |
| Client 그 밖 | `load chart`(`PlaySessionLoader`), `save record`(`RecordWriter`), `analyze editor sounds`, `draw editor spectrum` |
| 엔진 | `prepare images`, `read sound`, `stream sound in blocks`, `stretch sound` |

- 장치 끊김·멈춤 기록에는 모드와 상관없이 `work in progress: read sound (thread 1234, 15 ms); …` 또는
  `work in progress: none`이 들어간다. 스레드 ID는 덤프의 스레드와 맞춰 본다.
- 감시 모드는 작업마다 두 줄을 더 적는다: `work started: <이름> (thread N)`,
  `work ended: <이름>, succeeded after 127.6 ms (thread N)`. 끝은 `succeeded`·`failed`·`cancelled` 중 하나다.
- 이름에 파일 경로를 넣지 않는다(사용자 이름이 로그에 남지 않게).
- 게임·엔진이 만들지 않은 스레드(FMOD 등)의 일은 여기에 없고 덤프에만 있다.

## 덤프 파일

엔진 `CrashDumpService`가 쓴다. `wWinMain`이 로그 다음에 만든다.

| 파일 이름 끝 | 언제 | 로그의 줄 |
| --- | --- | --- |
| `-crash.dmp` | 잡히지 않은 구조적 예외(접근 위반, 스택 넘침) | `crash: unhandled exception, code 0x… at 0x…, thread …, dump written: …` |
| `-terminate.dmp` | `std::terminate`. 빌림 검사 실패(QA·Debug)와 계약 위반(`FailContract`, 모든 빌드)도 여기다 | `crash: std::terminate, …`. 빌림 검사 실패면 이어서 `crash cause: PhantomCore: <객체> was destroyed while borrowed N time(s):`와 빌림마다 `  borrowed at <저장소 기준 파일>(<줄>) in <함수>`. 계약 위반이면 `crash cause: contract failed: <무엇> at <저장소 기준 파일>(<줄>) in <함수>` |
| `-purecall.dmp` | 순수 가상 함수 호출 | `crash: pure virtual call, …` |
| `-invalid-parameter.dmp` | C 런타임이 인자를 거부 | `crash: the C runtime rejected an argument, …` |
| `-stall.dmp` | 메인 루프 멈춤. 게임은 계속 돈다 | `dump requested, …, dump written: …` |

- 모든 스레드의 호출 스택과 모듈 목록이 들어가고 힙은 없다(수백 KB~수 MB). 빌림 검사 실패와 계약 위반의 덤프에는 로그의
  `crash cause:`와 같은 글이 comment stream으로 들어간다(디버거가 열 때 보임). 계약 위반의 글은 stderr와 디버거에도 나간다.
- 로그에는 덤프 파일 이름만 적는다. 덤프 안에는 모듈의 전체 경로(사용자 이름 포함 가능)가 있다.
- 장치 끊김과 `Run`이 잡는 예외는 프로세스가 죽는 것이 아니므로 덤프 없이 로그만 남는다.
- 자동 실행(smoke, `--crash-test=`, `--log-dir=`)은 C 런타임의 abort 대화상자와 assert 창(`assert()`, Debug 런타임 검사)을 끈다. `std::terminate`는
  덤프와 로그 줄을 남기고 종료 코드 3으로 끝나고, 사람을 기다리지 않는다. C 런타임 문구는 stderr로 간다.
  빌림 검사 보고(대상, 빌린 파일·줄)는 stderr와 함께 로그·덤프에도 남는다(`Test.ps1`은 smoke의 stderr를 `<로그 폴더>/stderr.txt`에
  받아 실패 때 보인다). 사람이 띄운 실행은 그대로다. QA도 같다(Release 런타임이라 assert 창은 원래 없다).

### 덤프 읽기와 PDB 보관

호출 스택을 함수 이름으로 보려면 **그 빌드의** 실행 파일과 PDB가 필요하다.

- 배포 폴더를 만들 때 같은 빌드의 `bin/x64/Release/Y's Orchestral Unison - Melodic Ultimatum.exe`와 `.pdb`,
  `bin/x64/QA/Y's Orchestral Unison - Melodic Ultimatum QA.exe`와 `.pdb`를 보관 폴더에 함께 복사한다. 로그 첫 줄의 빌드 시각으로 짝을 찾는다. PDB는 배포 폴더에 넣지 않는다([자산·스킨](Assets.md#release-배포-절차)).
- Visual Studio에서 `.dmp`를 열고 기호 경로에 보관 폴더를 넣거나 아래처럼 본다.
  `-stall.dmp`는 예외 정보가 없으므로 `.ecxr` 대신 `~*k`로 본다(메인 스레드는 `main loop stalled` 줄의 스레드 ID).

```powershell
cdb -z youmu-20261125-101010-crash.dmp -y <exe와 PDB를 보관한 폴더> -c ".ecxr; k; q"
```

## 치명적 오류 창

`Run`이 잡은 예외로 끝날 때, 창이 있는 실행은 게임이 오류 창을 띄운다: 엔진의 예외 문구, 언어 파일 `Startup.logNote`,
로그 파일의 전체 경로. 숨김 실행(smoke)과 프로세스가 죽는 크래시에서는 창을 띄우지 않는다.

## 장치 제거 추가 정보(DRED)

`Option.ini`의 `[Diagnostics] DeviceRemovedData=1`로 켠다. 기본 `0`, 옵션 창에 항목 없음, 엔진은 시작할 때만 읽는다.
일반 실행에서도 켜지고, [감시 모드](#일반-실행과-감시-모드)는 이 값과 상관없이 켠다.
켜면 장치가 끊겼을 때 명령 목록마다 GPU가 마지막으로 끝낸 동작이 `graphics device lost` 아래에 붙는다.
모든 그리기에 비용이 조금 붙는다.

## GPU 크래시 덤프(NVIDIA Aftermath)

NVIDIA 드라이버가 남기는 덤프로, 장치 상태·돌던 셰이더·프레임 안의 위치를 담는다. 내용과 읽는 법은 엔진 문서에 있다.

- 켜지는 조건(모두 만족): `/p:PhantomCoreAftermath=true` 빌드, 감시 모드, `DeviceRemovedData=0`, 실행 파일 옆의
  `GFSDK_Aftermath_Lib.x64.dll`, NVIDIA 그래픽 카드. 아니면 DRED를 쓴다.
  로그의 `engine: gpu crash dumps: on (NVIDIA Aftermath)` 또는 `off (이유)`가 말한다.
- DRED와 함께 쓰지 않는다. `DeviceRemovedData=1`은 "DRED를 쓰겠다"는 뜻이라 감시 모드에서도 덤프를 요청하지 않는다.
- 기본 빌드(속성 `false`)에는 호출도 DLL도 없다. 검증 스크립트와 러너는 기본 빌드를 쓴다. 일반 실행은 DLL을 열지 않는다.
- 빌드: NVIDIA Nsight Aftermath SDK를 저장소 밖에 풀고 `NSIGHT_AFTERMATH_SDK` 환경 변수나 `/p:AftermathRoot=`로 가리킨다.
  Client 프로젝트가 DLL과 라이선스를 실행 파일 옆에 복사한다. SDK의 헤더·`.lib`는 저장소에 넣지 않는다(배포 불가).
- 장치가 끊기면 `Data/Crash`에 `youmu-<시각>-gpu` 뒤에 아래가 붙은 파일이 생기고 로그에 상태·파일 이름 줄이 붙는다.

| 끝 | 내용 |
| --- | --- |
| `.nv-gpudmp`, `.nv-gpudmp.json` | 드라이버 덤프 원본(NVIDIA Nsight Graphics로 엶)과 그것을 글로 푼 것 |
| `-frames.txt`, `-frames.bin` | 마지막 프레임들의 그리기 기록과 그 그리기가 읽은 인스턴스 바이트 |
| `-process.dmp` | 그 순간 프로세스 메모리 전체(수백 MB). 그 빌드의 PDB로 연다. 개인 정보가 있을 수 있어 밖으로 보내지 않는다 |

## 그래픽 장치 시험 설정

장치가 멈추는 원인을 가르는 시험용 스위치다. `Option.ini`의 `[Diagnostics]`에 적고 시작할 때만 읽는다. 옵션 창에 항목 없음.
엔진이 하는 일과 기록 줄 형식은 엔진 문서에 있다.

| 키 | 기본 | 값 |
| --- | --- | --- |
| `GraphicsValidation` | `0` | `0` 끔, `1` D3D12 디버그 레이어, `2` 디버그 레이어 + GPU 기반 검증(몇 배 느림). Windows "Graphics Tools"가 없으면 검사 없이 실행하고 로그에 적는다 |
| `GraphicsAdapter` | `Default` | `Default`(빈 값 포함), `WARP`(소프트웨어, 느림), 숫자(어댑터 번호, 0부터), 그 밖의 글자(이름에 그 글자가 든 첫 어댑터). 못 찾으면 기본 어댑터 |
| `AllowTearing` | `1` | `0`이면 찢어짐 허용 없이 표시 |
| `SwapChainBuffers` | `2` | `2` 또는 `3`(back buffer 수) |
| `WaitableSwapChain` | `0` | `1`이면 표시 대기열을 1프레임으로 줄이고 프레임마다 스왑 체인을 기다림 |
| `RenderRateOverrideHz` | `0` | `0` 끔. `10`~`5000`이면 모니터 주사율 대신 그 값이 렌더 기준 속도(`[Display] RenderRate`가 `display`면 그 속도, `double`이면 두 배, `unlimited`면 효과 없음) |

- 잘못된 값은 그 키만 기본값으로 읽고 경고를 남긴다([Option.ini](TextManagement.md#optionini)).
- `graphics switches:` 줄이 요청한 값, `engine: swap chain:`·`engine: graphics options:` 줄이 실제로 쓴 값이다.
  `RenderRateOverrideHz`는 `graphics switches:` 줄의 `render rate override`에만 나온다.

### 빌드에서 끄기

MSBuild 속성 `YoumuGraphicsSwitches=false`로 빌드하면 위 여섯 키를 무시하고 엔진 기본값으로 실행한다
(`graphics switches: ignored by this build, …`). 배포한 빌드가 검증이나 소프트웨어 어댑터로 돌지 않게 한다.

- 전처리기 정의 `YOUMU_GRAPHICS_SWITCHES`로 넘어가고 `Client/Diagnostics/GraphicsSwitches.cpp`만 그 값을 본다.
- 기본값은 `true`다. 데모 빌드는 켠 채로 두고 실제 배포 빌드만 `false`로 빌드한다. `DeviceRemovedData`는 속성과 상관없이 읽는다.

## 일부러 일으켜 보기

기록이 남는지 확인하는 숨은 실행 인자다. 옵션 창이나 `Option.ini`로는 켤 수 없다(`Client/Diagnostics/LaunchDiagnostics`).

| 인자 | 하는 일 |
| --- | --- |
| `--crash-test=device` | 600프레임 뒤 엔진이 그래픽 장치를 제거한다. 장치 끊김으로 끝난다(종료 코드 1) |
| `--crash-test=gpu-hang` | 600프레임 뒤 GPU가 끝내지 못하는 그리기를 넣는다. 약 2초 뒤 Windows가 드라이버를 되살리고 `DXGI_ERROR_DEVICE_HUNG`으로 끝난다. **화면이 잠깐 꺼지고 다른 프로그램도 장치를 잃을 수 있다.** 사람만 띄운다(자동 테스트 금지) |
| `--crash-test=stall` | 시작 0.5초 뒤 Update 한 번이 3초 동안 돌아오지 않는다. 이 실행만 멈춤 한도 1초 |
| `--crash-test=exception` | 시작 0.5초 뒤 Update가 예외를 던진다. 치명적 오류로 끝난다(로그, 오류 창, 종료 코드 1, 덤프 없음) |
| `--crash-test=crash` | 시작 0.5초 뒤 Update가 접근 위반을 일으킨다. `-crash.dmp`가 남고 종료 코드 0xC0000005 |
| `--crash-test=borrow` | 시작 0.5초 뒤 Update가 빌린 노드(`crash test node`)를 지운다. 빌림을 검사하는 빌드(Debug, QA)만 받는다: `-terminate.dmp`, `crash cause:` 줄, 자동 실행이면 종료 코드 3. Release는 시작 오류(`--crash-test=borrow needs a build that checks borrows (Debug or QA)`, 종료 코드 1) |
| `--crash-test=contract` | 시작 0.5초 뒤 Update가 `FailContract`를 부른다. 모든 빌드: `-terminate.dmp`와 그 comment, `crash cause: contract failed: …` 줄, 자동 실행이면 종료 코드 3 |
| `--log-dir=<폴더>` | 로그를 준 폴더에, 덤프를 `<폴더>/Crash`에 쓴다(따옴표 경로 가능). 시험이 사용자 폴더를 건드리지 않게 한다 |

- `--crash-test=`는 한 실행에 하나다. 둘 이상(같은 이름 두 번 포함)이거나 모르는 이름이면 `start:`·`mode:` 줄 다음에
  `startup error: --crash-test= was given 2 times; …` 또는 `startup error: --crash-test=<값> is not a crash test; …`를 쓰고
  창을 열기 전에 종료 코드 1로 끝난다. 어느 시험도 돌지 않는다. smoke가 아닌 실행은 같은 문구의 오류 창도 띄운다.
- 다른 숨은 인자(`--stress=` 등)는 모르는 값을 조용히 무시한다.

## 스트레스 실행

`--stress=cycle|editor`는 한 동작을 빠르게 되풀이하고 `--stress-seconds=<초>`(기본 600) 뒤에 끝나는 숨은 시험 경로다
(`Client/Diagnostics/StressDriver`). `--diagnostics=watch`와 함께 띄워 1초 통계의 memory·handles·vram·heap·draw가 늘어나는지 본다.
이 경로의 플레이 요청은 로딩 화면의 시작 대기를 쓰지 않는다(`GameplayLaunchRequest::loadingStartWait`; 창이 포인터 아래에 열려도
시도가 로딩 화면에 머물지 않음). 보통 실행의 시작 대기는 그대로다.
10초마다 `stress: …` 줄에 되풀이한 횟수를 적는다.

| 인자 | 하는 일 |
| --- | --- |
| `--stress=cycle` | 곡 선택 → 플레이 → 결과 → 곡 선택. Songs의 패턴을 차례로 골라 곡 선택과 같은 로드 경로로 들어가고 Retire한다. 결과가 실제 기록 DB에 저장되므로 `--log-dir`와 시험용 폴더의 exe로 돌린다 |
| `--stress=editor` | 에디터에서 노트 넣기, 모두 Undo, 모두 Redo를 되풀이한 뒤 에디터 곡 선택에 나갔다가 다음 채보로 다시 들어간다 |
| `--stress-screenshots` | 위 경로와 함께: Update마다 F12 스크린샷을 요청한다(엔진 한도를 넘는 요청은 건너뜀 토스트). 그 실행이 저장한 파일은 저장되자마자 지운다(디스크가 차지 않게. 다른 스크린샷은 건드리지 않음). 끝날 때 쓰고 있던 몇 장(엔진 한도 이하)은 남는다. 이 경로가 도는 동안 사람이 F12로 찍은 스크린샷도 지워지므로 남지 않는다. 저장 수는 로그의 `screenshot: saved` 줄로 센다([Screenshots](Screenshots.md)) |

## smoke의 예외 검사

smoke 경로(`--smoke-*`)는 엔진 `ThrownExceptionWatch`를 만든다. 성공으로 끝났는데 C++ 예외를 던졌으면 로그에 개수와
던진 예외의 스레드·형식·`what()`·스택(`<모듈>+0x<오프셋>`)을 적고 종료 코드 3으로 끝난다.
`--crash-test=`가 붙은 실행과 보통 실행은 만들지 않는다.

## 코드

| 파일(`Client/Diagnostics`, 따로 적은 것 빼고) | 맡은 일 |
| --- | --- |
| `YOUMU.Diagnostics/GameLog/GameLog` | 로그 파일 하나. `wWinMain`의 `game_log::Session`이 소유하고(로그 폴더·게임 폴더를 받음) 어느 코드든 `game_log::Write`로 쓴다 |
| `RecentStatistics` | 1초 표본 고정 배열(할당 없음) |
| `GameDiagnostics` | 엔진 `IEngineDiagnosticSink` 구현. 표본 보관, 장치 끊김·치명적 오류·멈춤 기록, 멈춤 덤프 요청, 오류 창, GPU 덤프 파일 |
| `BackgroundWorkLog`, `CrashDumpLog` | 작업 줄, 덤프 통지(`ICrashDumpObserver`) 줄 |
| `LaunchDiagnostics`, `GraphicsSwitches`, `StressDriver` | 숨은 실행 인자, 시험 설정의 빌드 스위치, 스트레스 실행 |
| `ContractFailureReport` | 게임의 `ReportContractFailure`(계약 위반 글을 stderr·디버거·엔진 crash cause로). 할당하지 않는다 |

- 멈춤 통지(엔진 감시 스레드)와 크래시 통지(덤프 스레드, 죽어 가는 프로세스)의 경로는 할당하지 않는다.
- `wWinMain`이 로그 → `GameDiagnostics` → `CrashDumpLog` → `CrashDumpService` → `YOUMUGame` 순서로 만들고 반대로 없앤다.
- 미구현: `SkinSetSelection`과 `RhythmTestScene`의 저장 실패 문구는 아직 디버그 출력으로만 나간다.

## 검증

- `Tests/Presentation/RunCrashDiagnosticsTests.ps1`(Debug, Release, QA): 단위 검사 뒤 게임을 숨김 창으로 열 번 실행해(정상, 감시,
  크래시 시험 여섯, 잘못 준 크래시 시험 둘) 종료 코드, 로그 줄, 덤프 파일을 본다. `borrow`는 Debug·QA에서 덤프의 comment까지,
  Release에서 시작 오류를, `contract`는 모든 구성에서 덤프의 comment까지 본다. `VerifyAll.ps1`이 QA로도 돌린다.
- `Tests/Presentation/RunGraphicsSwitchesTests.ps1`: 빌드 스위치가 켜진 빌드와 꺼진 빌드를 본다.
