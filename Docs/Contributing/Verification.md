# 빌드와 검증

이 문서는 재현 가능한 현재 절차입니다. 날짜별 완료 로그는 Git 이력에서 확인합니다.
문서만 바꾸면 로컬 링크·앵커와 `git diff --check`를 검사하며 C++ 빌드는 필요하지 않습니다.

검사 결과는 [관련 설계 결정](../Design/Decisions.md)의 조건·예외·회귀 사례와 대조합니다.
통과한 코드/테스트가 확정 설계와 다르면 차이를 먼저 확인하며, 테스트 통과 자체를
설계 변경 근거로 사용하지 않습니다. 명시적으로 승인된 변경은 결정과 기능 문서도 함께 갱신합니다.

## 환경과 필수 검사

Visual Studio 2022/v143(C++ 데스크톱), Windows SDK, FMOD SDK, `../OsuTaikoConverter` checkout,
ripgrep(`rg`), Python 3이 필요합니다. 시험 곡(AngelDream Handshaking)은 Git에 없으며, 워크트리에 없으면 `Test.ps1`이 주 체크아웃에서 복사합니다(`EnsureTestSong.ps1`). `Scripts/CheckArchitecture.ps1`은 `rg`로 프로젝트·소스 목록을 만듭니다.
`FmodRoot`는 `FMOD_ROOT` 또는 `Directory.Build.props`의 기본 설치 경로를 사용합니다.
Presentation 실행기에는 `-FmodRoot`를 전달하거나 `FMOD_ROOT`를 설정합니다.

코드 변경은 main에 병합되기 전에 두 구성의 솔루션 빌드, 로직·카탈로그, 네 smoke, 변경 기능의 회귀,
실제 프로젝트 설정의 정적 분석, 아키텍처 검사와 조건식 검사를 완료합니다.

### 검사 단계

검사는 때에 따라 넓어집니다. 앞 단계를 줄이지 않고, 같은 검사를 단계마다 되풀이하지 않습니다.

| 언제 | 무엇을 | 명령 |
| --- | --- | --- |
| 문서만 바꿨을 때 | 링크·앵커, 공백 | `python Scripts/Verify/check_links.py`, `git diff --check` |
| PR 전(대상 검사) | 바꾼 범위의 빌드, 로직·smoke, 바꾼 기능의 러너([새 테스트](#기능-테스트-만들기) 포함), 조건식, [스타일 검사](#스타일-검사), 코드·프로젝트를 바꿨으면 아키텍처 | `Build.ps1`, `Test.ps1 -Core -Runners <관련 러너>`, `count_conditions.py --check`, `check_style.py --changed`, `Scripts/CheckArchitecture.ps1` |
| 기능을 새로 만들거나 바꿨을 때 | 그 기능을 빠르게 되풀이하는 [대상 스트레스](#장시간-시험은-관련-변경이-있을-때만) | 아래 |
| main 병합 전(전체) | 위 단락의 전체 | `VerifyAll.ps1` |
| 데모 갱신 전 | 병합 전 검사. 병합된 변경이 그 경로를 바꿨을 때만 같은 부하를 1~2분씩 | 아래 |
| 변경이 상당히 쌓였을 때 한 번 | [GPU 장시간 시험](#gpu-장시간-시험)과 `--stress` 경로 | 아래 |

### 기능 테스트 만들기

기능을 만들거나 바꾸는 PR은 그 기능의 테스트를 같은 PR에 더하거나 고칩니다(사용자 요청 12-03, `AGENTS.md`의 품질 관리 규칙).

1. 구현 전에 기능 문서의 규칙에서 확인할 경우를 뽑습니다. 기대값은 규칙에서 정하고, 지금 코드의 출력을 옮겨 적지 않습니다.
   - 보통의 경우, 실패하는 경우, 경계값(바로 안과 바로 밖)
   - 이어지는 순서: 앞 동작이 뒤 동작의 결과를 바꿀 수 있으면 순서를 바꿔 가며 넣습니다.
   - 종류별: 같은 규칙을 쓰는 것(노트 종류, 모드, 화면)마다 넣습니다.
   - 되돌리기: 되감기·Retry·실행 취소·재시작이 있으면 그 뒤에 다시 해도 결과가 같은지 봅니다.
2. 결과가 닿는 값을 한꺼번에 봅니다. 판정이면 개수·콤보·최대 콤보·정확도·점수·HP이고, 처리 중과 끝난 뒤, 다음 동작 뒤를 모두 봅니다.
3. 기능의 코드를 잠깐 망가뜨려(커밋하지 않음) 테스트가 실패하는지 확인하고 되돌립니다. 실패하지 않으면 그 테스트는 확인하는 것이 없는 것입니다.
4. PR의 "검사"에 더한 경우와 3의 결과를 적습니다. 동작을 바꾸지 않는 리팩터링은 이미 있는 테스트로 충분하면 그 이름을 적습니다.
   자동으로 확인할 수 없는 것(보이는 모양, 들리는 소리)은 이유를 적고 "사람이 볼 것"에 넣습니다.

5. 기능 테스트는 그 규칙이나 코드를 바꿀 때 확인합니다. 매번 따로 볼 필요는 없습니다(사용자 결정 12-03).
   금방 끝나는 것(`TestBadPoorSequences`는 0.02초)은 로직 테스트에 두어 따로 신경 쓰지 않아도 함께 돌게 하고,
   오래 걸리는 것은 [장시간 시험](#장시간-시험은-관련-변경이-있을-때만)처럼 관련 변경이 있을 때만 돌립니다.

본보기는 `TestBadPoorSequences`([JudgementSequenceTests](../../Tests/Rhythm/Submodules/JudgementSequenceTests.cpp))입니다. BAD·POOR·복귀의 순서를
노트 종류별 표로 두고, 값 전체를 처리 중·끝난 뒤·다음 노트 뒤에 보며, 되감기와 Retry 뒤에 같은 입력을 되풀이합니다.

### 장시간 시험은 관련 변경이 있을 때만

사용자 결정(12-03): 장시간 시험은 변경이 상당히 쌓였을 때 한 번 정도만 합니다. 같은 동작을 여러 번 되풀이하거나 객체를 최대 수까지
만들면 오래 켜 둔 효과를 얻으므로 스트레스 시험 위주로 합니다. 알고리즘의 시간 복잡도가 적절한지, 용량 부족을 어떻게 해결하는지도 봅니다.

사용자 결정(12-02)의 요지는 다음과 같습니다.
- 스트레스 시험처럼 자원이나 시간이 오래 걸리는 시험은 그 기능이나 코드를 바꿨을 때만 돌립니다.
- 처음 일시정지-재개를 구현했을 때처럼, 바꾼 기능을 빠르게 되풀이하도록 잠깐 고쳐 확인합니다. 그때는 F1을 누르고 있으면 일시정지-재개가 빠르게 되풀이되게 했습니다.
- 확인할 것은 자원 해제·재할당, 음악 재생, 버벅임입니다.

- **대상 스트레스가 기본입니다.** 새 기능이나 바꾼 기능은 PR 전에 그 동작만 빠르게 되풀이하는 시험으로 확인합니다.
  - 방법은 임시 코드(커밋하지 않음)나 숨은 디버그 경로입니다.
  - 볼 것: 자원 해제·재할당(memory·handles·vram), 음악 재생, 버벅임. 결과는 PR 본문의 "검사"에 적습니다.
  - 시간 복잡도: 입력을 2배씩 늘려 걸린 시간을 재고, 2배쯤 느는지(선형) 그보다 빨리 느는지 봅니다.
  - 용량: 그 기능이 쓰는 한도(풀·캐시·버퍼·heap)를 모두 적고, 한도까지 채웠을 때 무엇을 하는지(다시 쓰기, 빈칸, 거절, 종료)를 봅니다.
    한도가 없는 것은 무엇이 크기를 정하는지 적습니다.
  - 이미 있는 경로가 그 동작을 되풀이하면(`--stress=cycle`·`--stress=editor`, 아래 2) 그것을 씁니다.
- **전체 장시간 시험은 변경이 상당히 쌓였을 때 한 번만 돌립니다.** 데모를 갱신할 때마다 돌리지 않습니다.
  - 그 사이의 데모 갱신에서는, 직전 데모 이후 병합된 변경이 아래 경로를 바꿨을 때 같은 부하를 1~2분씩 돌립니다.
  - 그리기(엔진 Visual2D·text·mesh·swap chain·descriptor) → 1
  - 곡 선택 → 플레이 → 결과, 플레이의 오디오 → 2의 `--stress=cycle`
  - 에디터 → 2의 `--stress=editor`
  - 건너뛴 장시간 시험은 데모 갱신 보고에 적습니다.
- 일반 병합 검사(빌드, `VerifyAll.ps1`, 엔진이 바뀌면 엔진 검증)는 그대로 모든 병합에서 돌립니다.

### GPU 장시간 시험

엔진 `2d601bc`(10-14)가 들인 GPU 멈춤(device lost)은 6주 동안 어떤 자동 검사에도 걸리지 않았습니다.
몇 초짜리 smoke로는 그 멈춤을 잡지 못했지만, 멈추게 하는 부하를 쓰면 15~56초 만에 재현됩니다. 그래서 그 경로가 바뀐 데모를
갱신하기 전에는 같은 부하를 1~2분 돌리고, 아래의 긴 시간은 변경이 상당히 쌓였을 때 한 번 돌립니다([위](#장시간-시험은-관련-변경이-있을-때만)).
결과는 데모 갱신 보고에 적습니다.

1. 직전 데모 이후 엔진의 그리기(Visual2D·text·mesh·swap chain·descriptor)가 바뀌었으면, 엔진 저장소의 Release x64 빌드로
   부하 client를 돌립니다. 첫 줄은 이력 탐색에서 원인 commit을 15~56초 만에 멈추게 한 것과 같은 부하
   (한 문장 안에서 glyph atlas page가 번갈아 나오는 큰 글자)입니다.

   ```powershell
   # PhantomCore 저장소에서
   bin\x64\Release\PhantomCore.StressClient.exe --out build\stress\text-mixed --kind text --draws 40 --glyphs 20 --mixed 12 --font-size 48 --rate double --seconds 1800
   bin\x64\Release\PhantomCore.StressClient.exe --out build\stress\image --kind image2 --rate double --seconds 600
   bin\x64\Release\PhantomCore.StressClient.exe --out build\stress\mesh --kind meshtex2 --rate double --seconds 600
   ```

   글자 그리기(엔진 `Text/`)가 바뀌었으면 글자 스트레스 네 가지도 돌립니다(엔진 `Docs/Testing.md`의 글자 스트레스).

   `--out` 폴더에 `loss.txt`가 생기면 device lost입니다. 데모를 갱신하지 않고 원인을 먼저 봅니다.
   다른 무거운 검사와 겹치지 않게 돌립니다.
2. 데모 후보 빌드(시험용 폴더의 exe, `--log-dir`)를 감시 모드로 숨은 스트레스 경로에 돌립니다
   ([크래시 진단 기록](../Features/CrashDiagnostics.md)의 `--stress=`). 곡 선택 → 플레이 → 결과를 빠르게 되풀이하는
   `--stress=cycle`(10분)과 에디터의 편집·undo·redo를 되풀이하는 `--stress=editor`(5분)에서 감시 로그의 memory·handles·
   vram·heap 변경이 늘지 않아야 합니다. 사람이 30분 동안 직접 플레이하는 시험은 하지 않습니다(사용자 결정 11-30: 렌더 속도와
   상관없이 재현되던 멈춤은 이 반복 부하로 보고, 장시간 손 플레이는 필요 없음).

### 검증 스크립트

`Scripts/Verify`의 스크립트가 아래 절차를 그대로 실행합니다. 일반 PowerShell에서 실행해도 Visual Studio 개발자 환경을
스스로 열고, 모든 워크트리가 함께 쓰는 잠금을 잡아 다른 세션의 빌드·게임 실행과 겹치지 않게 합니다.
잠금과 세션 이름 설정은 [작업 방식](Workflow.md#검증과-공유-잠금)에 있습니다. 로그는 `build/verify/`입니다.

```powershell
# 전체: Debug/Release 빌드·로직·smoke·러너 → 두 구성 Client 코드 분석 → 아키텍처 → 조건식 → 스타일(YOUMU·엔진)
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/VerifyAll.ps1
# 러너를 골라서(쉼표로 구분), 분석을 빼고
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/VerifyAll.ps1 -Runners "GameplayPauseTests,ResultPresentationTests" -SkipAnalysis
# 부분 실행
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/Build.ps1 -Configuration Release
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/Test.ps1 -Configuration Debug -Core -Runners GameplayPauseTests
python Scripts/Verify/count_conditions.py --check
python Scripts/Verify/check_style.py --changed
python Scripts/Verify/check_links.py
```

`-Runners`의 이름은 `Tests/Presentation/Run<이름>.ps1`의 `<이름>`입니다. 비우면 측정 하네스
`RunGameplayTimingProbe`를 뺀 전부를 돌립니다. `SyntaxCheck.ps1 -Files a.cpp,b.cpp`는 잠금 없이 `cl /Zs`로 문법만 봅니다.

`Test.ps1 -Core`의 smoke는 Client 프로젝트가 만든 게임 exe(msbuild의 `TargetPath`)만 실행하고, 실행한 경로를 `smoke exe:` 줄로 출력합니다.
그 파일이 없으면 실패합니다. `bin/x64/<구성>`에 측정·진단용 exe가 있어도 smoke 대상이 되지 않습니다.

`Test.ps1`은 테스트하는 동안 이 워크트리의 게임 exe와 테스트 exe가 내는 소리를 그 앱의 볼륨(볼륨 믹서의 앱별 슬라이더) 10%로 줄입니다
(사용자 요청 11-29). Windows 전체 볼륨과 다른 프로그램의 소리는 그대로입니다.

- `Scripts/Verify/TestAudioVolume.ps1`을 감시 프로세스로 띄우고 끝날 때 멈춥니다. 감시는 `Test.ps1`이 끝나면 스스로도 끝나므로 남지 않습니다.
  실행 파일이 워크트리 아래에 있는 프로세스의 오디오 세션만 0.1초마다 맞추므로, 세션이 생긴 직후 잠깐은 원래 크기로 납니다.
  줄인 세션은 `build/verify/test-audio-volume.log`에 한 줄씩 남습니다.
- 크기는 환경 변수 `YOUMU_TEST_AUDIO_VOLUME`(0~1, 기본 0.1)으로 바꾸고, 1이면 감시를 띄우지 않습니다.
- Windows는 앱별 볼륨을 실행 파일 경로마다 기억합니다. 한 번 줄어든 워크트리의 exe는 직접 실행해도 줄어든 크기로 시작하므로,
  그 exe로 소리를 들어 볼 때는 볼륨 믹서에서 그 앱을 올립니다. 배포 폴더의 exe는 경로가 달라 영향이 없습니다.
- 러너를 `Test.ps1` 없이 직접 실행하면 적용되지 않습니다. Presentation 러너는 대부분 소리를 내지 않는 출력(NoSound)을 씁니다.

스크립트는 검사를 줄이지 않고, 지난 실행 뒤에 바뀌지 않은 부분을 다시 만들지 않습니다.

- **러너의 테스트 exe**: 러너는 테스트 소스를 컴파일해 Client 오브젝트와 링크한 exe를 만든 뒤 실행합니다. `Test.ps1`은 이 exe를
  `build/verify/test-builds`에 보관하고, 명령줄·컴파일러·테스트 소스·읽은 헤더·링크한 `.obj`/`.lib`/`.res`가 모두 같으면 다시 만들지 않고
  그대로 실행합니다(로그에 `test build up to date`, 지난 컴파일 출력도 함께 남음). 테스트는 언제나 실행합니다.
- **Client 코드 분석**: `Build.ps1 -Analyze`는 분석 전용 오브젝트 폴더(`build/obj/YOUMU.Client.Analysis`)에서 컴파일과 분석 결과 보고만
  하고 링크하지 않습니다. 일반 빌드의 오브젝트와 게임 exe를 건드리지 않으므로 분석 뒤의 솔루션 빌드와 테스트 exe가 다시 만들어지지
  않습니다. 지난 분석 뒤에 바뀐 소스와 바뀐 헤더를 쓰는 소스만 다시 분석합니다. 경고는 오류입니다: 분석 경고는 파일별 결과 파일에 남아
  고칠 때까지 매번 단계가 실패하고(`CodeAnalysisTreatWarningsAsErrors`), 컴파일 경고가 난 파일은 오브젝트가 생기지 않아 매번 다시
  컴파일됩니다(`Scripts/Verify/Analysis.targets`의 `/WX`).
- **`VerifyAll.ps1 -Full`**(`Test.ps1 -NoBuildCache`, `Build.ps1 -Analyze -Target Rebuild`)은 테스트 exe와 분석을 처음부터 다시 만듭니다.
  Visual Studio·Windows SDK·FMOD SDK를 바꾼 뒤나 보관한 결과가 의심될 때 씁니다. 파일은 크기와 수정 시각으로 비교하므로, 시각을 되돌려 놓는
  도구로 파일을 바꿨을 때도 `-Full`을 씁니다.

스크립트로 빌드하는 코드의 경고는 오류입니다. 경고가 나면 그 단계가 실패하고, 고칠 때까지 다시 돌려도 실패합니다.

| 대상 | 방법 | 다시 돌렸을 때 |
| --- | --- | --- |
| Presentation 러너의 테스트 exe | `Test.ps1`이 러너의 `cl` 호출에 `/WX`(컴파일·분석 경고)와 `/link` 뒤 `/WX`(링커 경고)를 붙입니다. 러너 스크립트는 그대로입니다 | exe가 만들어지지 않아 보관되지 않으므로 매번 다시 빌드되어 실패 |
| 솔루션의 모든 프로젝트(게임, 도메인 라이브러리, 로직 테스트, 엔진, 형제 저장소의 변환기와 그 테스트) | `Build.ps1`이 `Scripts/Verify/BuildWarnings.targets`를 끼워 넣어 컴파일·링크·라이브러리 경고를 오류로 올립니다. 프로젝트 파일은 그대로입니다 | 경고가 난 파일은 오브젝트가 생기지 않아 매번 다시 컴파일되어 실패 |
| Client 코드 분석 | 위의 `Build.ps1 -Analyze` | 위와 같음 |

- 이 설정은 러너의 캐시 키와 솔루션 빌드의 명령줄에 들어갑니다. 설정이 처음 들어온 뒤의 첫 실행에서는 솔루션과 테스트 exe가 한 번 전부 다시 빌드됩니다.
- 러너를 `Test.ps1` 없이 직접 실행하거나 Visual Studio에서 솔루션을 빌드할 때는 적용되지 않습니다. 관문과 같은 결과를 보려면 스크립트를 씁니다.
- 엔진과 변환기는 다른 저장소의 코드지만 이 솔루션에서 함께 빌드하므로 같은 규칙을 받습니다. 거기서 경고가 나면 그 저장소에서 고칩니다. 그 저장소 자체의 검증 절차는 이 설정과 무관합니다.
- 표준 라이브러리나 외부 헤더 줄에 찍히는 경고도 우리 코드가 원인이면 우리 코드를 고칩니다. 경고를 끄는 옵션이나 `#pragma`로 덮지 않습니다.

### 스타일 검사

`Scripts/Verify/check_style.py`는 [코드 구조 원칙](../Design/Principles.md#코드-구조-원칙)을 어긴 자리 가운데 기계적으로 찾을 수 있는 것을 셉니다(사용자 요청 12-02).
엔진 저장소에 같은 파일이 있고, 저장소마다 `style-config.json`이 범위를 정합니다.
- YOUMU 범위: Client와 도메인 라이브러리. Tests, 서드파티, 자산, 생성 파일은 뺍니다.
- `VerifyAll.ps1`은 YOUMU와 서브모듈 엔진의 검사를 둘 다 돌립니다.
- 도메인 CI도 YOUMU 검사를 돌립니다.

| 규칙 | 세는 것 |
| --- | --- |
| `singleton-instance` | `static ... Instance(` 접근자 |
| `static-local` | 함수 안의 가변 `static` 객체(`const`·`constexpr` 아님) |
| `global-mutable` | namespace 범위의 가변 변수, 클래스의 가변 `static` 데이터 멤버 |
| `shared-ptr-reason` | `shared_ptr`를 담는 클래스 멤버·namespace 변수인데 그 선언이나 바로 윗줄에 주석이 없음 |
| `raw-pointer-member` | 클래스의 raw pointer 데이터 멤버인데 그 선언이나 바로 윗줄에 주석이 없음 |
| `raw-new`, `release` | `new` 식, `.release()` |
| `throw`, `catch` | `throw`, `catch (` |
| `mutable` | 클래스의 `mutable` 데이터 멤버 |
| `const-cast` | `const_cast<` |
| `bool-out-error` | bool을 돌려주며 const가 아닌 `std::string&`/`std::wstring&` 인자를 받는 함수 |
| `sentinel-default` | 클래스 멤버의 `{-1}`·`= -1` 기본값 |
| `enum-switch` | `switch (` |

**기준치(ratchet)**
- 처음 도입할 때 남아 있던 자리는 파일·규칙별 기준치(`style-baseline.json`)로 둡니다. 그래서 검사가 바로 실패하지 않습니다.
- 어느 파일이든 기준치보다 늘면 실패합니다. 새 파일의 기준치는 0입니다.
- 줄면 검사가 `--update-baseline`을 안내합니다. 낮춘 기준치는 같은 PR에 커밋합니다.
- `--update-baseline`은 기준치를 낮추기만 하고, 늘리거나 새 파일을 더하지 않습니다.

**정말 필요한 자리**
- 실제 오류에 쓰는 `throw`, OS API가 요구하는 `const_cast` 같은 자리입니다.
- 그 줄이나 바로 윗줄에 `// style-allow(규칙): 이유`를 답니다. 그러면 그 자리는 세지 않습니다.
- 폴더 단위 예외는 `style-config.json`의 `allow`에 이유와 함께 둡니다.

```powershell
python Scripts/Verify/check_style.py --changed        # PR 전: origin/main과 다른 파일과 새 파일만
python Scripts/Verify/check_style.py                  # 전체(VerifyAll이 돌림)
python Scripts/Verify/check_style.py --list throw     # 지금 잡히는 자리
python Scripts/Verify/check_style.py --update-baseline
python Scripts/Verify/check_style.py --self-test      # 규칙마다 일부러 넣은 위반을 잡는지
```

문법을 정확히 분석하지 않으므로 오탐이 적은 쪽으로 좁혔습니다. 아래는 잡지 못합니다. 리뷰에서 봅니다.
- **트리 참조(순환)**: 서로를 가리키는 객체, 자기를 담은 콜백, `shared_ptr` 고리는 찾지 않습니다.
- **필요 없는 동적 할당**
  - `new`만 셉니다.
  - `make_unique`·`make_shared`·`vector` 성장, 프레임마다 되풀이되는 할당은 보지 않습니다.
- **`enum-switch`**: 모든 `switch`를 셉니다. enum인지, 동작이 갈리는지는 가리지 않습니다.
- **`global-mutable`**: `T g(1);`처럼 괄호로 초기화한 전역은 함수 선언과 구별하지 못해 놓칩니다. 지역 변수의 공동 소유도 보지 않습니다.
- **비소유 참조 멤버**: `T &member_`, `span`·`string_view` 멤버의 수명 근거는 보지 않습니다. raw pointer 멤버만 봅니다.
- **주석 규칙**: 주석이 있는지만 봅니다. 그 내용이 소유자와 수명을 맞게 설명하는지는 보지 않습니다.
- **오류 반환**: `bool` + out 오류 인자 말고 다른 모양의 out 인자(`T&` 결과), 0·`INT64_MIN` 같은 sentinel은 보지 않습니다.
- **예외**: `throw`가 정상 실행 경로인지 실제 오류인지 가리지 않습니다. 정상 실행에서 예외가 0인지는 smoke가 확인합니다.
- **`const` 기본**: 이 검사는 보지 않습니다. clang-tidy `misc-const-correctness`로 따로 봅니다.

### 직접 실행

스크립트 없이 x64 Developer PowerShell에서 같은 검사를 할 때의 명령입니다.

```powershell
git submodule update --init --recursive
msbuild YOUMU.sln /m /t:Rebuild /p:Configuration=Debug /p:Platform=x64
msbuild YOUMU.sln /m /t:Rebuild /p:Configuration=Release /p:Platform=x64
```

구성별 로직과 GUI smoke의 종료 코드를 확인합니다. GUI EXE의 직접 호출에서는
`$LASTEXITCODE`가 비어 있을 수 있으므로 `Start-Process -Wait -PassThru`를 사용합니다.

smoke는 실행 중 던진 C++ 예외 수도 확인합니다(정상 실행은 예외를 던지지 않는다는 코드 구조 원칙).
게임은 smoke 경로에서만 엔진의 `ThrownExceptionWatch`를 켜고, 하나라도 던졌으면 형식·`what()`·스택(모듈+오프셋)을
로그에 적은 뒤 **종료 코드 3**으로 끝냅니다. `Test.ps1 -Core`는 smoke마다 로그를 검증 로그 폴더(`--log-dir`)에 두고,
실패하면 그 줄을 보여 줍니다. 스택 오프셋은 그 빌드의 PDB와 cdb의 `ln <모듈>+<오프셋>`으로 함수 이름을 봅니다.

```powershell
foreach ($configuration in 'Debug', 'Release') {
    & "./bin/x64/$configuration/YOUMU.Rhythm.Tests.exe" --catalog-root Client/Assets/Songs
    if ($LASTEXITCODE -ne 0) { throw "$configuration logic tests failed" }
    $exe = (Resolve-Path "./bin/x64/$configuration/Y's Orchestral Unison - Melodic Ultimatum.exe").Path
    foreach ($route in '--smoke-test', '--smoke-lobby', '--smoke-gameplay', '--smoke-editor') {
        $process = Start-Process -FilePath $exe -ArgumentList $route -WorkingDirectory (Split-Path $exe) -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "$configuration $route failed: $($process.ExitCode)" }
    }
}
powershell -NoProfile -File Scripts/CheckArchitecture.ps1
git diff --check
```

`--list`는 로직 테스트 이름, `--filter Chart`는 이름 부분 일치 선택입니다.
실패 또는 빈 선택은 종료 코드 1이며 나머지 검사는 계속 실행합니다.
전체 필수 검증에서는 filter를 사용하지 않습니다. 사용자 Songs·스킨·음원·Option.ini·
실제 기록은 보존하고 검증 데이터/로그는 ignored `build/`에 둡니다.

## 정적 분석과 기능별 회귀

MSVC Code Analysis 또는 clang-tidy를 실제 x64 구성의 include/define/C++20 설정으로
실행합니다. 파싱 오류를 성공으로 처리하지 않습니다. 종속 프로젝트를 빌드한 뒤
Client만 분석하는 예는 다음과 같습니다. 변경한 도메인 프로젝트도 같은 방식으로 분석합니다.
`Build.ps1 -Analyze`는 같은 설정으로 바뀐 파일만 다시 분석합니다([검증 스크립트](#검증-스크립트)).

```powershell
foreach ($configuration in 'Debug', 'Release') {
    msbuild Client/YOUMU.Client.vcxproj /t:Rebuild /p:Configuration=$configuration /p:Platform=x64 /p:BuildProjectReferences=false /p:RunCodeAnalysis=true
    if ($LASTEXITCODE -ne 0) { throw "$configuration analysis failed" }
}
```

`.clang-format`/`.editorconfig`는 변경 영역의 서식 기준이며 `.clang-tidy`에는
clang-analyzer/bugprone/performance 규칙이 있습니다. 일괄 서식 변경·진단 억제는 하지 않습니다.
새 경고는 해결하고 범위 밖 기존 경고·도구 제한은 별도로 보고합니다.

[Tests/Presentation/README](../../Tests/Presentation/README.md)에 실제 Client object를 연결하는
실행기가 있습니다. [변경 영향 지도](ChangeImpactMap.md)에서 관련 검사를 골라 두 구성으로
실행합니다. 에디터·옵션·키 설정·기록·변환 결과·Pause·결과·판정 표시·전체 노트 replay를
포함하며, `RunGameplayPauseTests.ps1`은 Debug 정지 중 입력과 Release 비활성화도 검사합니다.
실제 엔진을 실행하는 검사는 빌드나 다른 검사와 동시에 돌리지 않습니다. 재생 중 시간 검사는
측정한 실제 경과 시간에 배속을 곱한 범위와 비교하지만, 숨김 실행의 준비 대기 한도(cold start 15초·
Pause transport 10초)는 멈춤을 잡기 위한 고정 시간입니다.

화면 합성 비용은 Debug 빌드 게임 실행 중 F7 성능 띠의 `Draws` 값(1초 평균과 `peak` 최대 draw 수)으로 확인합니다.
Release 빌드의 띠에는 FPS와 UPS만 있습니다.
같은 파이프라인과 텍스처 페이지를 쓰는 연속 primitive는 draw 하나로 묶이므로, 사각형·이미지·
글자가 번갈아 나오는 화면일수록 값이 커집니다. 자세한 의미는 엔진
[PerformanceStatistics](../../Dependencies/PhantomCore/Docs/PerformanceStatistics.md)를 따릅니다.

엔진 변경은 독립 저장소의 AGENTS/SDK 회귀를 따릅니다. 엔진 코드 분석은 SDK와 공개 SDK
테스트 프로젝트의 결과를 모두 확인합니다. 변환기 변경은 전용 저장소의
단위·CLI 검사를 수행하고 실제 출력의 카탈로그·모드 세션 검증은 Client에서 수행합니다.
재구축 가능한 목록 캐시와 영속 기록 DB를 같은 복구 정책으로 다루지 않습니다.

## 도메인 CI와 검증 한계

`.github/workflows/domain-tests.yml`은 Windows Debug/Release에서
`Tests/Rhythm/YOUMU.Rhythm.Tests.vcxproj`의 로직 테스트를 돌립니다. 곡은 Git에 없으므로 곡 목록·판정 회귀·YME·전체 노트 재생(`--catalog-root`)은 개발 PC의 `Test.ps1`만 돌립니다.
도메인 빌드 작업에는 엔진 checkout/FMOD SDK가 필요하지 않으며 다음 명령으로 같은 경계를 빌드할 수 있습니다.

```powershell
msbuild Tests/Rhythm/YOUMU.Rhythm.Tests.vcxproj /m /t:Rebuild /p:Configuration=Debug /p:Platform=x64
```

별도 `architecture` 작업은 엔진 서브모듈을 checkout하고 `rg`를 확인한 뒤
`Scripts/CheckArchitecture.ps1 -AllowMissingConverter`를 실행합니다. 엔진을 빌드하거나
FMOD를 설치하지 않습니다. 변환기 형제 저장소가 없을 때만 변환기 프로젝트 세 개와
그 저장소 아래의 누락 참조를 경고로 낮춥니다. 다른 누락 참조·도메인 경계·순환 참조·
소스/filter 검사는 유지합니다. 변환기 저장소가 일부만 있거나 로컬에서 스위치를
생략하면 누락은 계속 오류입니다.

도메인 CI는 전체 Client·presentation·smoke·실제 장치 검증을 대체하지 않습니다.
smoke는 초기화/실행/정리 검사입니다. 시각 지정 replay·자동 UI 입력·PCM/mixer 검사는
물리 키보드·마우스 조작이나 수동 청음을 의미하지 않습니다. 완료 보고에서 구분합니다.

현재 알려진 빌드 관련 사항:

- Release Client는 엔진 SDK의 LIB/공개 헤더 또는 Client 프로젝트가 변경되면 자기 `IntDir`의
  증분 LTCG `.iobj`/`.ipdb`만 제거합니다. 성공한 Link 뒤에 입력 확인 stamp를 기록하고,
  입력이 같은 Client 빌드에서는 캐시를 계속 재사용합니다. `/GL`과 Release 최적화는 유지합니다.
  LNK1103 재발 시 OBJ/LIB/대상 PDB/링크 캐시와 실제 링크 명령을 먼저 보존한 뒤 비교합니다.

- Release 증분 LTCG의 LNK4020/LNK1318이 나면 같은 구성의 OBJ/LIB/compiler PDB를
  재생성하는 전체 Rebuild로 복구합니다. 필요하면 직렬 빌드와 전체 LTCG 링크를 사용합니다.
  최적화를 끄거나 경고를 억제하지 않으며 마지막 성공한 빌드·검사를 기준으로 합니다.

## 완료와 동기화

변경 코드와 직접 호출부의 정확성·수명·오류/경계·동시성·책임을 검토합니다.
실행한 구성·분석 도구·검사·미검증 범위와 사용자 데이터 보존 여부를 보고합니다.
기능 계약은 해당 문서에 갱신하고 문서에 완료 로그를 덧붙이지 않습니다.

작업은 최신 `origin/main`에서 만든 작업 브랜치에서 하고, PR을 연 뒤 지휘 세션에 병합 요청을 보냅니다.
지휘 세션이 병합 묶음을 `VerifyAll.ps1`로 검증한 뒤 main에 병합·push합니다. 엔진 변경은 엔진 PR 병합 →
YOUMU gitlink 갱신 순서를 지키고, 병합 뒤 `git ls-files -s Dependencies/PhantomCore`가 서브모듈 HEAD와 같은지
확인합니다. 자세한 절차는 [작업 방식](Workflow.md)입니다.
