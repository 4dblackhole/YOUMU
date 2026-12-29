# Presentation 회귀 러너

실제 Client 오브젝트를 링크한 테스트 exe로 화면·입력·오디오 동작을 검사한다. 러너는 솔루션 프로젝트가 아니라
`Run<이름>.ps1`이며, Client 프로젝트에서 오브젝트 목록을 읽어 직접 컴파일(`/analyze`)·링크한다.
값과 동작의 계약은 기능 문서([문서 지도](../../Docs/README.md))가 소유한다. 여기는 어느 러너가 무엇을 보는지만 적는다.

## 실행

보통은 공유 잠금을 잡는 [검증 스크립트](../../Docs/Contributing/Verification.md#검증-스크립트)로 돌린다.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/Test.ps1 -Configuration Debug -Runners GameplayPauseTests,ResultPresentationTests
# 직접: 솔루션을 빌드한 뒤 x64 개발자 PowerShell, 저장소 루트에서
./Tests/Presentation/RunGameplayJudgementTests.ps1 -Configuration Release
```

- 모든 러너를 Debug와 Release로 돌린다. 종료 코드 0이 통과다.
- 실제 엔진을 띄우는 러너는 빌드나 다른 장치 테스트와 동시에 돌리지 않는다(GameplayPauseTests의 숨긴 cold start 15초·
  pause transport 10초는 고정 대기 한도다).
- 내장 자산은 테스트마다 `TestAssets.h`의 `InstallTestAssets()`로 만든다. 이미 설치된 캐시는 검사만 한다.
- 테스트 데이터는 `build/` 아래 고유 임시 폴더에 두고 끝나면 지운다(`ScopedTestFolder.h`). 사용자의 Songs·스킨·
  `Option.ini`·기록 DB·내장 자산 캐시는 바꾸지 않는다.
- 엔진의 백엔드로 실제로 섞는 시험은 `TestAudioMiddleware.h`의 `TestAudioMiddleware()`(직접 만든 `AudioSystem`)나
  `UseTestAudioMiddleware(config)`(`EngineConfig`)로 소리 라이브러리를 정한다. 기본은 게임의 기본값(PhantomAudio)이고 `Test.ps1 -AudioMiddleware FMOD`가
  같은 시험을 FMOD로 돌린다. `nullptr` factory나 `CreateFmod…`를 직접 쓰지 않는다.
- 가짜 오디오 백엔드는 `TestAudioBackends.h`의 `TestAudioBackend`·`TestAudioVoice`·`TestAudioClip`을 상속해 시험이 확인하거나
  주입하는 메서드만 override한다. 엔진 오디오 인터페이스의 서명이 바뀌면 이 헤더를 고친다.
- 러너가 보는 것은 합성한 입력 의도·그리기 기하·오디오 실행이다. 실제 키보드·마우스 조작, 눈으로 보는 화면, 청음을
  대신하지 않는다. 완료 보고에서 구분한다.

## 러너 표

모든 러너는 `-Configuration Debug|Release`(기본 Debug)를 받는다. "FMOD"는 `-FmodRoot <경로>`(기본 `FMOD_ROOT`)도 받는다는 뜻이다.
`-SongFilter <카탈로그 메타데이터 경로의 일부>`는 테스트 전용이며 게임 명령줄 옵션이 아니다.

| 러너 | 확인하는 것 | 그 밖의 인자 |
| --- | --- | --- |
| AllNotesGameplayTests | AngelDream `All Notes Verification`을 실제 D3D12·FMOD 출력(NoSound 아님)·`GameplayPresenter`로 끝까지 재생·판정. 논리 노트 19개, 틱 한 번씩, 정확도가 로직 재생과 같음. 노트 노드의 늦은 생성·삭제·Reset, 진행 막대 100% | FMOD, [아래](#allnotesgameplaytests의-인자) |
| AssetPathTests | 같은 exe를 격리한 개발·배포 폴더에 복사해 작업 폴더를 반대쪽에 두고 실행: Songs·기본 스킨 경로와 `Option.ini`가 EXE 옆에 남음, Songs 덮어쓰기와 빈 값, 내장 글꼴 bytes가 EXE 안에 있고 `UiFonts`가 빌림 | |
| CrashDiagnosticsTests | `Client/Diagnostics` 단위(실행 인자 읽기, 최근 통계 고리 120개, 로그 보관 개수, 폴더 이름 가림, 문제 줄 문구, 감시 모드 줄)와 [게임 exe 여덟 번 실행](#crashdiagnosticstests의-게임-실행). 계약: [크래시 진단 기록](../../Docs/Features/CrashDiagnostics.md) | |
| EditorPresentationTests | 에디터(GPU 없이 기록 렌더러). `EditorAudioViewTests`(화면·분석 그리기·범위와 FFT 타일 캐시·재생 속도·경고 대화상자·곡 미리듣기), `EditorAudioAnalysisIntegrationTests`(실제 WAV/Ogg/MP3 분석), `EditorModeTests`(도구·배치·삭제·Compose·Score·새 난이도 초안·Undo/Redo·모드 독립), `EditorMenuTests`(Save 메뉴), `EditorPlaybackTests`(MP3 재생·탐색·일시정지·cue·음량), `EditorMetronomeTests`. 계약: [에디터](../../Docs/Features/ChartEditor.md) | `-SongFilter <곡>`: 그 곡의 첫 노트가 파형 어택의 10 ms 안인지 본 뒤 평소 검사 |
| FailureBoundaryTests | 자기 프로세스의 C++ 할당을 바꿔 끼움: 할당 실패 때 수 파서와 자산 초기화가 false를 돌려줌 | |
| GameplayAudioRetirementTests | 플레이 오디오 라우터(NoSound, 주입한 clip·voice): Stop의 성공·실패·예외, Loading clip의 은퇴와 한 번 해제, 음악/효과음 bus 음량과 YME 음량 자동화의 곱, Reset 뒤 유지 | FMOD |
| GameplayJudgementTests | 플레이 표시(GPU·오디오 없음): 판정 표시, 타이밍 인디케이터와 평균 오차 탭, HUD 숫자·콤보·점수·판정 수, HP 틀, 마디선·Highlight 판정원·화면 오류 줄, `ScrollGear`와 노트 위치, 횟수 롤·풍선·뎅뎅 표시, 배경, Debug 타이머, 진행 막대. 이어서 `LaneKeyBeamTests.cpp`(키빔)를 따로 빌드해 돌림. 계약: [플레이 표시](../../Docs/Features/Gameplay/Presentation.md) | FMOD |
| GameplayPauseTests | 일시정지 메뉴, 숨긴 D3D12의 transport(Resume·Rewind·Retry·Retire, 비동기 탐색, 실제 MP3 탐색), Debug 조작(Release에서 꺼짐), 재시작 키 길게 누르기, 포커스 자동 MISS, 유효 노트 없는 채보 차단, 두 번째 테스트 모드의 세션 수명. 계약: [일시정지](../../Docs/Features/Gameplay/Pause.md), [Debug 조작](../../Docs/Features/Gameplay/Debugging.md) | FMOD |
| GraphicsSwitchesTests | `Option.ini` `[Diagnostics]`의 그래픽 장치 시험 설정 읽기·저장·범위·주석 줄. `YOUMU_GRAPHICS_SWITCHES=1`·`0`으로 두 번 빌드해 `0` 빌드가 값을 무시하는지, `YoumuGraphicsSwitches=false`가 정의 `0`이 되는지. 엔진 실행 없음. 계약: [그래픽 장치 시험 설정](../../Docs/Features/CrashDiagnostics.md#그래픽-장치-시험-설정) | |
| LanguageFileTests | UI 키마다 영어 기본값이 있는지(스크립트), 외부 UTF-8 언어 파일의 BOM·이스케이프·잘못된 UTF-8·영어 대체·형식 인자·EN/KO/JA. 계약: [TextManagement](../../Docs/Features/TextManagement.md) | |
| MusicSelectViewTests | 게임·에디터 곡 선택: 목록 가상화(곡 5,000개)·정렬·난이도 클릭, 화면 틀, 대표 이름, 필터 모달, 즐겨찾기 폴더, BG, 기록과 기록 필터, HP 정보, F7 띠, 에디터의 `+`와 실제 변환기 프로세스 가져오기. `SongSearchInputTests`(네이티브 검색 칸·IME), `PlayOptionsPanelTests.cpp`(플레이 옵션 모달), `StillPointerTests.cpp`(열린 창에서 멈춘 포인터 아래의 컨트롤, 창이 바뀐 것을 알렸는지). 계약: [곡 선택](../../Docs/Features/SongSelect.md), [에디터 곡 선택](../../Docs/Features/EditorSongSelect.md), [플레이 옵션](../../Docs/Features/Gameplay/PlayOptions.md) | |
| NewDifficultyTests | 새 난이도 만들기와 네이티브 대화상자(타이머가 자동 조작): Unicode 메타데이터, 기본 타이밍, YME·YMM 경로, 덮어쓰기 없음, 잘못된 이름·BPM·JudgeLevel, 취소, `SongCatalog` 다시 찾기 | |
| OptionsPanelTests | 옵션 서랍, 음량, 키 설정과 모드 표현 등록부, 설정 저장·되돌리기(오디오 장치·해상도·Songs 경로, 실제 FMOD의 Automatic → WASAPI), 공용 툴팁·옵션 드롭다운(엔진 `Dropdown`)·경고 대화상자. 계약: [TextManagement](../../Docs/Features/TextManagement.md), [UI](../../Docs/Design/UI.md) | |
| OsuImportValidationTests | `OsuImportValidation`(변환기 출력의 JSON·파일 참조·실제 세션 노트 수)과 `OsuSongPlacement`(이름, 참조 다시 쓰기, 같은 음원·배경 재사용, 충돌, 잠금, 실패한 게시 되돌리기). 계약: [osu! 가져오기](../../Docs/Features/OsuImport.md) | exe 직접: `OsuImportValidationTests.exe <result.json> <출력 폴더>` |
| OsuPlayTests | `.osu`를 게임의 로더와 실제 읽기로 연다(창·소리 없음): 노트 시각, 오프셋·NSV·메트로놈, 오토플레이, 기록의 리플레이, 난이도, 거절 이유, 순서가 섞인 오브젝트, 취소를 섞은 400번 반복. 계약: [.osu를 바로 플레이](../../Docs/Features/OsuImport.md#osu를-바로-플레이) | `-Folder <osu! Songs> [-DifficultyEvery N]`: 그 폴더의 태고 채보 전부(난이도는 N개마다 하나) |
| ReplayControlsTests | 리플레이 조작 부품(GPU 없음): 버튼과 키의 명령, 속도 양 끝, 막대의 양 끝·창 밖·끌기 취소(창 전환, Esc, 길이·창 크기 변경), 제어 표시의 위치·툴팁·겹침, 4:3~32:9 배치, 표시 500개로 1,000번 반복. 계약: [리플레이](../../Docs/Features/Gameplay/Replay.md#조작-부품) | |
| ReplaySceneTests | 실제 결과 화면·플레이 Scene·Replay 버튼(숨긴 D3D12, NoSound): 끝까지 재생하며 게임 키를 눌러도 그대로, 정지·±5초·Esc, 로딩 첫 프레임의 Esc, 90번 반복의 음성·그림·메모리, 바뀐 채보의 이유, 없는 음악 파일, 열리지 않는 채보의 이유와 Esc. 곡 선택에서 시작한 오토플레이의 Back·결과·Retry·60번 반복, 저장하지 않음, 그 뒤 사람이 친 플레이의 기록. 같은 검사를 `.osu` 채보로 한 번 더 한다(`--osu`). 계약: [리플레이](../../Docs/Features/Gameplay/Replay.md#재생), [오토플레이](../../Docs/Features/Gameplay/AutoPlay.md#시작과-끝) | FMOD |
| ResultPresentationTests | 결과 화면: 판정 비율 원, 랭크 11개의 경계(정확도 21개), 정확도 버림 표시, 오차 그래프(표본 10,003개), 점수·최대 콤보 숫자, 툴팁, BG, HP 그림과 실패 표시. 숨긴 D3D12/FMOD의 실제 Scene 전환(플레이 → 결과 → Retry·돌아가기). 계약: [결과](../../Docs/Features/Gameplay/Results.md) | FMOD |
| SkinTests | `SkinManifest` 읽기(인코딩·경로·중복), 부품별 내장 대체, 캐시·다시 읽기, 로고·곡 선택·옵션 아이콘의 그림 교체와 기본 스킨 복원. 계약: [자산·스킨](../../Docs/Features/Assets.md) | |
| SongSelectOptionsTests | 실제 SceneManager·곡 목록·채보 로더로 돌리는 곡 선택 Scene(GPU 없음): 채보를 여는 동안 옵션을 열면 진입 취소, 옵션 패널이 열린 동안의 클릭·끌기·키·목록·숫자 입력·키 설정 창, 어둡게 하기와 밀기(4:3~32:9), 300번 반복. 계약: [열린 동안의 뒤 화면](../../Docs/Features/TextManagement.md#열린-동안의-뒤-화면) | |
| TitlePlayerTests | `LogoView`·`TitlePlayerView`의 키(Space·Left·Right·Enter), 버튼·진행 막대 클릭과 끌기 탐색, 빈 재생 목록, 앨범 아트 자르기. 계약: [타이틀](../../Docs/Features/Title.md) | |
| Utf8Tests | `YOUMU.Text/Utf8/Utf8.h`를 Win32 `CP_UTF8` 변환과 견줌: 짧은 바이트 조합·무작위·긴 글(UTF-8↔UTF-16, 엄격·치환), 경로 변환 | |
| VideoExportTests | 실제 결과 화면과 곡 선택의 MP4 내보내기(숨긴 D3D12, NoSound): 만든 파일을 다시 읽어 프레임·겹침·히트사운드 시각 확인, 나갈 때 질문, 24번 취소 뒤 남는 것 없음, Play options의 오토플레이 영상. `--sample <ymp> <음악> <out.mp4> [<BG>]`는 그 채보의 오토플레이 영상을 만든다. 계약: [MP4 내보내기](../../Docs/Features/Gameplay/VideoExport.md) | FMOD |
| [GameplayTimingProbe](#gameplaytimingprobe) | 측정 하네스(통과/실패 없음, `-AllRunners`·`VerifyAll`에서 제외) | FMOD, `-BuildOnly`, probe 인자. 기본 구성 Release |
| [ScreenCapture](#screencapture) | 화면 캡처 도구(통과/실패 없음, `-AllRunners`·`VerifyAll`에서 제외) | 숨긴 D3D12 창, 실제 오디오 장치(소리 없음), `-BuildOnly`, 캡처 인자. 기본 구성 Release |

러너가 보지 않고 로직 테스트(`Tests/Rhythm`)나 다른 곳이 보는 것:

| 항목 | 보는 곳 |
| --- | --- |
| YME 판정 경계 확장·보간·사운드 우선순위·Highlight 상태 | YmeEffectsTests |
| HP 수치·롱노트·POOR·되감기·종료 판정 | HpGaugeTests |
| 콤보, 롱노트 일곱 종류, BAD/POOR, 이벤트 순서, Retire | PlayResultTests |
| Buzz 안 되감기, 반복 취소, 입력 기록 보존 | PlayPauseTests |
| 기록 조건식 | RecordFilterTests |
| us 시각 변환과 저장 채보 불변 | OptionTimingTests |
| 에디터 32단계 상한·저장 상태·롱노트 짝 복원, 즐겨찾기 저장 | ChartEditorTests, SongFavoritesTests |
| 타이틀 오디오 transport(일시정지·탐색·정지·곡 끝) | EditorPresentationTests |
| 네이티브 창의 실제 크기 변경 | 엔진 SDK `--window-control` |
| 네이티브 폴더 선택 대화상자, 실제 ASIO 장치, 소리, 화면 모양 | 사람 |

### AllNotesGameplayTests의 인자

| 인자 | 동작 |
| --- | --- |
| `-Effects` | `TEST_YME_EFFECTS`로 컴파일해 AngelDream `YME Effects Verification`(논리 노트 15개)을 연주한다. 모든 노트가 정확도 100%여야 한다 |
| `-SongFilter <곡>` | 원본 PCM의 첫 어택과 컴파일된 첫 노트 시각을 1 ms 안에서 비교하고 처음 4초를 재생·판정한다(첫 노트를 첫 어택에 맞춘 채보용) |
| `-FullResult -SongFilter <곡>` | 그 곡을 보이는 창과 실제 출력으로 끝까지 돌리고 결과 화면을 60초 보여 준다. 개인 기록을 쓰지 않는다 |

### CrashDiagnosticsTests의 게임 실행

숨김 창, 모두 `--smoke-lobby`와 함께, 로그와 덤프는 `--log-dir`의 임시 폴더. 덤프는 표에 적힌 실행에만 하나씩 있어야 한다.
구성은 Debug·Release·QA다(`-Configuration`). QA가 다른 칸은 표에 따로 적는다.

| 실행 | 종료 코드 | 확인 | QA |
| --- | --- | --- | --- |
| 정상 | 0 | `mode: normal`, 작업 시작·끝 줄 없음 | `(QA)`, `mode: watch (QA build)`, 곡 목록 읽기의 시작 줄 |
| `--diagnostics=watch` | 0 | `mode: watch`, `device removed data on`, `main loop watched at 3 s`, 곡 목록 읽기의 시작·끝 줄 | 같음 |
| `--crash-test=device` | 1 | 장치 끊김·진행 중인 작업·최근 통계·치명적 오류 줄 | 감시 모드라 `frame draws file:`, `process memory file:` 줄과 `-gpu-process.dmp` |
| `--crash-test=stall` | 0 | 멈춤·진행 중인 작업·풀림 줄, `-stall.dmp` | 같음 |
| `--crash-test=exception` | 1 | 치명적 오류 줄 | 같음 |
| `--crash-test=crash` | 0xC0000005 | 크래시 줄, `-crash.dmp` | 같음 |
| `--crash-test=borrow` | Debug 3, Release 1 | Debug: 크래시 줄, `crash cause:` 줄, 저장소 기준 경로 `borrowed at Client\App\YOUMUGame.cpp(`, `-terminate.dmp`와 그 comment. Release: `startup error:` 줄 | Debug와 같음 |
| `--crash-test=contract` | 3 | 크래시 줄, `crash cause: contract failed: … at Client\App\YOUMUGame.cpp(`(저장소 기준 경로), `-terminate.dmp`와 그 comment | 같음 |
| 크래시 시험 두 개, 모르는 이름(`devices`) | 1 | `startup error:` 줄, Scene 줄·시험 줄 없음 | 같음 |

## ScreenCapture

화면 하나를 숨긴 창에서 실제 렌더러로 그리고, 그 프레임을 엔진의 화면 저장(`RenderContext::SaveImageFile`, F12가 쓰는 코드)으로
PNG에 남긴다. 마우스·키보드 입력을 보내지 않고 창을 앞에 띄우지 않는다. 화면은 시험처럼 action으로 움직인다.

```powershell
./Tests/Presentation/RunScreenCapture.ps1 -Configuration Release --screen options-audio --options <Option.ini> --out <그림.png>
```

| 인자 | 뜻 |
| --- | --- |
| `-BuildOnly` | 빌드만 하고 실행하지 않는다 |
| `--screen options-audio` | 옵션 서랍을 Audio 칸에서 연 화면(1280×720). 지금 있는 화면은 이것 하나다 |
| `--options <Option.ini>` | 화면을 만드는 설정. 읽기만 하고 쓰지 않는다. 오디오는 게임처럼 그 파일의 미들웨어·출력·버퍼로 실제 장치에서 시작하고 `StrictClockSync`도 적용한다. 소리는 내지 않는다 |
| `--out <그림.png>` | 저장할 PNG. 있던 파일은 바꾼다 |

- 저장하는 프레임은 시작 2초 뒤의 것이다(그림 읽기와 출력의 지연 값이 자리 잡은 뒤).
- GPU와 오디오 장치를 쓰므로 다른 시험처럼 공유 잠금 아래에서, 데모·EternalReturn이 없을 때 돌린다.


## GameplayTimingProbe

실제 `RhythmTestScene`, FMOD 출력, 보이는 창으로 채보 하나를 재생하고 시계 차이와 프레임·틱 소리 요약을 낸다.
혼자 돌린다(동시 빌드·엔진 검사가 측정값을 바꾼다). 하네스가 `GameplayLaunchRequest::timingProbe`
(`Client/GameFlow/GameplayTimingProbe.h`)를 넘긴다. 게임은 probe를 설정하지 않는다.

```powershell
./Tests/Presentation/RunGameplayTimingProbe.ps1 -Configuration Release --songs-root <Songs> --pattern "<채보 경로 일부>" --pause-every 4 --pause-count 30 --max-seconds 150 --label pause
```

| 인자 | 뜻 |
| --- | --- |
| `-BuildOnly` | 빌드만 하고 실행하지 않는다 |
| `--pattern <채보 경로 일부>`, `--songs-root <Songs>` | 재생할 채보 |
| `--label <이름>`, `--out <폴더>` | 결과 위치 `<out>/<label>/`(기본 `build/timing-probe`) |
| `--replay` | 모드의 오토플레이(`IPlayGameMode::CreateAutoPlay`)가 만든 입력으로 친다 |
| `--stall-every <s>`, `--stall-ms <ms>`, `--stall-count <n>` | 프로세스 전체를 주기적으로 멈춘다(다른 스레드를 모두 세움) |
| `--dsp-buffer <samples>` | 엔진에 요청하는 버퍼 길이(`Option.ini`의 `DspBufferLength`). 없으면 엔진 기본값 |
| `--pause-every <s>`, `--pause-count <n>` | 주기적인 일시정지·재개 |
| `--accelerate <0.5..2>`, `--keep-pitch 0\|1` | 배속과 음정 유지 |
| `--music whole\|double`, `--block-seconds <s>` | 음악 재생 방식. `--block-seconds`는 `double`의 칸 길이 |
| `--minimize-at <s>`, `--minimize-for <s>` | 창 최소화 시점과 길이 |
| `--max-seconds <s>` | 최대 실행 시간(기본 900) |
| `--width <px>`, `--height <px>` | 창 크기(기본 1600×900) |

요약 `<out>/<label>/summary.txt`(옆에 CSV):

- **시계 차이 d**: QPC로 얻은 채보 시각에서, 함께 읽은 날 mixer 시계(`AudioSystem::DspClock()`)의 채보 시각을 뺀 값(실제 ms).
  기준점(시작·Resume·Rewind·Retry)마다, 그리고 20초 이상 구간의 시작·중간·끝 중앙값과 기울기.
- **Buzz마다, 구간마다**: 틱 시각 대비 틱 소리 요청의 늦음, 오디오 라우팅 시간, Update 빈도와 시간, 주 루프 반복 시간, FPS,
  Render 시간, 그려진 프레임 사이 최대 간격.
- **5 ms 이상의 주 루프 멈춤**: Update, Render 전 엔진 단계, Render, 그 뒤 단계(Present·메시지)로 나눈다.
