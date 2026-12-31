# 빌드와 검증

검사 결과는 [설계 결정](../Design/Decisions.md)의 조건·예외와 대조한다. 통과한 코드·테스트가 확정 설계와 다르면 차이를
먼저 확인한다. 테스트 통과는 설계 변경의 근거가 아니다.

## 환경과 필수 검사

- 필요한 것: Visual Studio 2022/v143(C++ 데스크톱), Windows SDK, 형제 폴더 `../OsuTaikoConverter`, `rg`, Python 3.
- 시험 곡(AngelDream Handshaking)은 Git에 없다. 워크트리에 없으면 `Test.ps1`이 주 체크아웃에서 복사한다(`EnsureTestSong.ps1`).
- 사용자 Songs·스킨·음원·`Option.ini`·기록은 보존한다. 검증 데이터와 로그는 git이 무시하는 `build/`에 둔다.

### 검사 단계

앞 단계를 줄이지 않고, 같은 검사를 단계마다 되풀이하지 않는다.

| 언제 | 무엇을 | 명령 |
| --- | --- | --- |
| 문서만 바꿨을 때 | 링크·앵커, 공백(C++ 빌드 없음) | `python Scripts/Verify/check_links.py`, `git diff --check` |
| PR 전(대상 검사) | 바꾼 범위의 빌드, 로직·smoke, 바꾼 기능의 러너([새 테스트](#기능-테스트-만들기) 포함), 조건식, [스타일](#스타일-검사), 같은 색·똑같은 코드, 화면 글자 키, 코드·프로젝트를 바꿨으면 아키텍처 | `Build.ps1`, `Test.ps1 -Core -Runners <러너>`, `count_conditions.py --check`, `count_expressions.py --check`, `check_style.py --changed`, `check_colors.py`, `check_duplicates.py`, `check_text_keys.py`, `Scripts/CheckArchitecture.ps1`, `git diff --check` |
| 기능을 만들거나 바꿨을 때 | 그 동작만 되풀이하는 [대상 스트레스](#장시간-시험은-관련-변경이-있을-때만) | 임시 코드, `--stress=` |
| main 병합 전(전체) | 화면 글자 키, Debug/Release 솔루션 빌드, 로직·카탈로그, 구성마다 smoke 4종, 러너, QA 빌드와 그 smoke 4종·`CrashDiagnosticsTests`, Client 코드 분석, 아키텍처, 조건식, 스타일, 같은 색·똑같은 코드 | `VerifyAll.ps1` |
| 데모 갱신 전 | 병합 전 검사. 병합된 변경이 그 경로를 바꿨을 때만 [같은 부하](#gpu-장시간-시험)를 1~2분씩 | `StressClient`, `--stress=` |
| 변경이 상당히 쌓였을 때 한 번 | [GPU 장시간 시험](#gpu-장시간-시험) 전체 | 같음 |
| 큰 묶음을 병합한 뒤 한 번 | 러너를 AddressSanitizer로(해제한 메모리 읽기 같은 메모리 오류) | `VerifyAll.ps1 -Asan` |

### 기능 테스트 만들기

기능을 만들거나 바꾸는 PR은 그 기능의 테스트를 같은 PR에 더하거나 고친다.

1. 구현 전에 기능 문서의 규칙에서 경우를 뽑는다. 기대값은 규칙에서 정하고, 지금 코드의 출력을 옮겨 적지 않는다.
   - 보통의 경우, 실패하는 경우, 경계값(바로 안과 바로 밖).
   - 이어지는 순서: 앞 동작이 뒤 동작의 결과를 바꿀 수 있으면 순서를 바꿔 가며 넣는다.
   - 종류별: 같은 규칙을 쓰는 것(노트 종류, 모드, 화면)마다 넣는다.
   - 되돌리기: 되감기·Retry·실행 취소·재시작 뒤에 다시 해도 결과가 같은지 본다.
2. 결과가 닿는 값을 한꺼번에 본다. 판정이면 개수·콤보·최대 콤보·정확도·점수·HP를 처리 중, 끝난 뒤, 다음 동작 뒤에 본다.
3. 기능 코드를 잠깐 망가뜨려(커밋하지 않음) 테스트가 실패하는지 확인하고 되돌린다. 실패하지 않으면 확인하는 것이 없다.
4. PR의 "검사"에 더한 경우와 3의 결과를 적는다. 동작을 바꾸지 않는 리팩터링은 이미 있는 테스트 이름을 적는다.
   자동으로 확인할 수 없는 것(모양, 소리)은 이유를 적고 "사람이 볼 것"에 넣는다.
5. 금방 끝나는 테스트는 로직 테스트에 둔다. 오래 걸리는 것은 그 규칙·코드를 바꿀 때만 돌린다.

본보기: `TestBadPoorSequences`([JudgementSequenceTests](../../Tests/Rhythm/Submodules/JudgementSequenceTests.cpp)).
BAD·POOR·복귀 순서를 노트 종류별 표로 두고, 값 전체를 세 시점에 보며, 되감기와 Retry 뒤에 같은 입력을 되풀이한다.

### 장시간 시험은 관련 변경이 있을 때만

같은 동작을 빠르게 되풀이하거나 객체를 최대 수까지 만들면 오래 켜 둔 효과를 얻으므로 스트레스 시험이 기본이다.

- **대상 스트레스(PR 전)**: 새 기능·바꾼 기능의 동작만 빠르게 되풀이한다. 방법은 임시 코드(커밋하지 않음)나
  `--stress=cycle`·`--stress=editor`다. 결과는 PR의 "검사"에 적는다.
  - 자원 해제·재할당(memory·handles·vram), 음악 재생, 버벅임.
  - 시간 복잡도: 입력을 2배씩 늘려 걸린 시간이 2배쯤 느는지(선형) 본다.
  - 용량: 쓰는 한도(풀·캐시·버퍼·heap)를 모두 적고, 한도까지 채웠을 때의 처리(다시 쓰기, 빈칸, 거절, 종료)를 본다.
    한도가 없는 것은 무엇이 크기를 정하는지 적는다.
- **전체 장시간 시험**: 변경이 상당히 쌓였을 때 한 번만 돌린다.
- **데모 갱신**: 직전 데모 이후 병합된 변경이 아래 경로를 바꿨을 때만 같은 부하를 1~2분씩 돌린다.
  건너뛴 장시간 시험은 데모 갱신 보고에 적는다.

  | 바뀐 경로 | 부하 |
  | --- | --- |
  | 그리기(엔진 Visual2D·text·mesh·swap chain·descriptor) | [GPU 장시간 시험](#gpu-장시간-시험) 1 |
  | 곡 선택 → 플레이 → 결과, 플레이 오디오 | 2의 `--stress=cycle` |
  | 에디터 | 2의 `--stress=editor` |

### GPU 장시간 시험

몇 초짜리 smoke는 GPU 멈춤(device lost)을 잡지 못하므로 멈추게 하는 부하를 따로 돌린다. 다른 무거운 검사와 겹치지 않게
돌리고 결과는 데모 갱신 보고에 적는다. 아래 시간은 전체 시험의 값이다.

1. 엔진 그리기가 바뀌었으면 엔진 저장소의 Release x64 빌드로 부하 client를 돌린다(첫 줄: glyph atlas page가 번갈아 나오는 큰 글자).

   ```powershell
   # PhantomCore 저장소에서
   bin\x64\Release\PhantomCore.StressClient.exe --out build\stress\text-mixed --kind text --draws 40 --glyphs 20 --mixed 12 --font-size 48 --rate double --seconds 1800
   bin\x64\Release\PhantomCore.StressClient.exe --out build\stress\image --kind image2 --rate double --seconds 600
   bin\x64\Release\PhantomCore.StressClient.exe --out build\stress\mesh --kind meshtex2 --rate double --seconds 600
   ```

   - 글자 그리기(엔진 `Text/`)가 바뀌었으면 엔진 `Docs/Testing.md`의 글자 스트레스 네 가지도 돌린다.
   - `--out` 폴더에 `loss.txt`가 생기면 device lost다. 데모를 갱신하지 않고 원인을 먼저 본다.
2. 데모 후보 빌드(시험용 폴더의 exe, `--log-dir`)를 감시 모드로 [스트레스 경로](../Features/CrashDiagnostics.md#스트레스-실행)에
   돌린다: `--stress=cycle` 10분, `--stress=editor` 5분. 감시 로그의 memory·handles·vram·heap 변경이 늘지 않아야 한다.
   사람이 오래 직접 플레이하는 시험은 하지 않는다.

### 검증 스크립트

`Scripts/Verify`의 스크립트는 일반 PowerShell에서 Visual Studio 개발자 환경을 스스로 열고 워크트리 공유 잠금을 잡는다
([잠금](Workflow.md#검증과-공유-잠금)). 로그는 `build/verify/`다.
공유 잠금·테스트 음량·빌드 재시도 도우미는 서브모듈 엔진의 `Scripts/Verify`에 있고, 엔진 검증(`VerifyEngine.ps1`)과 같은 잠금 폴더를 쓴다.
잠금 폴더와 엔진 병합 전 검증은 [엔진 테스트 문서](../../Dependencies/PhantomCore/Docs/Testing.md#병합-전-검증)다.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/VerifyAll.ps1 -Runners "GameplayPauseTests,ResultPresentationTests" -SkipAnalysis
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/Test.ps1 -Configuration Debug -Core -Runners GameplayPauseTests
```

| 스크립트 | 인자(기본값) | 하는 일 |
| --- | --- | --- |
| `VerifyAll.ps1` | `-Runners "A,B"`(비우면 전부), `-SkipAnalysis`, `-Full`, `-Asan` | 화면 글자 키 → Debug 빌드 → Debug 테스트 →(`-Asan`: Debug ASan 러너) → Release 빌드 → Release 테스트 → QA 빌드 → QA smoke 4종·`CrashDiagnostics` → Client 코드 분석 Debug/Release → 아키텍처 → 조건식 둘 → 스타일 self-test → 스타일(YOUMU, 서브모듈 엔진) → 같은 색 → 똑같은 코드(각각 self-test 먼저). 첫 실패에서 멈춘다 |
| `Build.ps1` | `-Configuration`(Debug, Release, QA), `-Target`(Build), `-Analyze` | 솔루션 빌드. 프로젝트 파일의 XML이 깨져 솔루션이 그 프로젝트를 건너뛰면(경고 MSB4078, msbuild는 종료 코드 0) 실패로 끝낸다. 로그에 오류 줄이 있으면 msbuild가 0을 내도 실패다. 손상된 obj·pdb(LNK1103, LNK4209, LNK1236)로 실패하면 그 구성(QA는 솔루션이 잇는 Release 포함)의 중간 파일 폴더를 지우고 한 번만 다시 빌드한다. 첫 로그는 `build-<구성>.log.first`다. `-Analyze`는 Client 코드 분석만. QA는 솔루션(이 스크립트, `YOUMU.sln`)으로만 빌드한다: 도메인 라이브러리를 Release로 쓰는 매핑이 솔루션에만 있어 Client 프로젝트만 QA로 빌드하면 MSB8013으로 실패한다 |
| `Test.ps1` | `-Configuration`(Debug, Release, QA), `-Core`, `-Smoke`, `-Runners A,B`, `-AllRunners`, `-NoBuildCache`, `-Asan` | `-Core`: 로직·카탈로그 테스트와 smoke 4종. `-Smoke`: smoke 4종만. 이어서 고른 러너. 모르는 인자·러너 이름, 아무 시험도 고르지 않은 실행은 시험 없이 실패한다. |
| `SyntaxCheck.ps1` | `-Files a.cpp,b.cpp`, `-Tests` | 잠금 없이 `cl /Zs`로 문법만. `-Tests`는 `Pch.h`를 강제로 넣지 않는다 |
| `Architecture.ps1` | `CheckArchitecture.ps1`의 인자 | `rg`를 확인하고 `Scripts/CheckArchitecture.ps1` 실행 |
| `count_conditions.py` | `--check`, `--list`, `[폴더…]` | `if`·`while` 조건 안에 `&&`·`\|\|`가 세 개 이상인 자리(Tests 포함). `--check`는 있으면 종료 코드 1 |
| `count_expressions.py` | 위와 같음, `--exclude-from <파일>` | 조건 밖의 식(`return`, 초기화, 대입, 인자, `for` 조건, 삼항)에서 같은 것 |
| `check_links.py` | `[파일…]`(비우면 추적하는 md 전부, `Dependencies` 제외) | 상대 링크와 제목 앵커. 깨지면 종료 코드 1 |
| `check_text_keys.py` | `--self-test` | `Client` 코드가 글자 그대로 부르는 `Get("…")`·`Format("…")` 키가 `en.ini`에 있는지(빌드 없음). 없으면 종료 코드 1. `RunLanguageFileTests`, `VerifyAll.ps1`, 도메인 CI가 같이 부른다 |
| `check_colors.py` | `--self-test` | 색 표(`UiColors.h`, `UiTheme.h`·`.cpp`)의 값이나 두 파일 이상에 적힌 색을 `Rgb(0x…)`처럼 16진수로 직접 적은 자리(불투명도는 가리지 않음). 있으면 종료 코드 1. 고칠 수 없는 자리만 `// style-allow(shared-colour): 이유`. 소수로 적은 색(`{1, 1, 1, .5F}`)은 세지 않는다 |
| `check_duplicates.py` | `--self-test` | 함수 안의 똑같은 8줄 이상이 두 곳에 있는 자리(주석·빈칸 무시, 문장이 두 줄이 안 되는 표·목록과 선언 목록은 제외). 있으면 종료 코드 1. 뽑으면 나빠지는 자리만 `// style-allow(duplicate-code): 이유` |
| `list_large_code.py` | `--changed [기준]`(기본 `origin/main`), `--self-test` | [크기 기준](../Design/Principles.md#읽기-쉬운-코드)(파일 600줄, 함수 80줄)을 넘는 목록. `--changed`는 새로 넘었거나 커진 것만. 실패시키지 않는다 |

- 러너 이름은 `Tests/Presentation/Run<이름>.ps1`의 `<이름>`이다. "전부"는 통과/실패가 없는 도구(측정 하네스 `GameplayTimingProbe`, 화면 캡처 `ScreenCapture`)를 뺀다.
- **러너의 통과와 실패**: 러너는 실패를 예외로 알린다. 예외가 없어도 러너가 실행한 마지막 프로그램의 종료 코드가 0이 아니면 실패다.
  프로그램을 실행하지 않는 러너는 예외로만 실패한다. 앞 러너의 결과는 영향을 주지 않는다(`TestRunner.ps1`의 `Invoke-TestRunner`, `RunTestRunnerTests`).
- **오래된 오브젝트**: 러너는 `Tests/Presentation/ClientObjects.ps1`의 `Get-ClientObjects`로 링크할 Client 오브젝트를 받는다. 오브젝트가 없거나 MSBuild 빌드 기록(`YOUMU.Client.tlog`)에 적힌 입력(.cpp·헤더)보다 오래되면 링크 전에 `Build.ps1 -Configuration <구성>`을 안내하며 멈춘다. `Build.ps1 -Analyze`와 병합은 이 오브젝트를 새로 만들지 않는다.
  같은 검사가 라이브러리(`YOUMU.*.lib`, `PhantomCore.lib`)에도 걸린다. 빌드 기록이 있는 라이브러리 전부를, 링크하지 않는 것까지 본다. 라이브러리가 없거나, 그 오브젝트들이 읽은 .cpp·헤더보다 오래됐거나, 그 구성의 기록이 하나도 없으면 같은 안내와 함께 멈춘다(QA는 도메인 라이브러리로 Release 기록을 본다). `Get-ClientObjects`를 쓰지 않는 러너는 `Assert-LibrariesCurrent`를 직접 부른다.
  검사 자체는 `RunBuildRecordTests`가 가짜 빌드 폴더로 확인한다(컴파일 없음).
- **smoke**: Client 프로젝트의 `TargetPath` exe만 실행한다(`smoke exe:` 줄). 없거나, 이미 있던 `Option.ini`를 바꾸거나, 게임이
  끝날 때 `ImageLease`가 남았으면(로그의 `image leases left at shutdown`, 화면보다 오래 산 소유자) 실패한다.
  C++ 예외를 하나라도 던졌으면 종료 코드 3이다([smoke의 예외 검사](../Features/CrashDiagnostics.md#smoke의-예외-검사)).
- **테스트 음량**: `Test.ps1`은 이 워크트리 아래 exe의 앱별 볼륨만 10%로 줄인다(Windows 전체 볼륨은 그대로).
  `YOUMU_TEST_AUDIO_VOLUME`(0~1, 기본 0.1, 1이면 줄이지 않음)으로 바꾼다. Windows가 앱별 볼륨을 exe 경로마다 기억하므로
  그 exe로 소리를 들어 볼 때는 볼륨 믹서에서 올린다. 러너를 직접 실행하면 적용되지 않는다.
- **데모·EternalReturn**: 떠 있으면 `Test.ps1`(`VerifyAll.ps1`의 테스트 단계 포함)은 잠금을 잡기 전, smoke마다, 러너마다
  끝날 때까지 기다리고 5분마다 한 줄 적는다(조건은 `Common.ps1`의 `Wait-UserApps`). 빌드·코드 분석은 기다리지 않는다.
- **다시 만들지 않는 것**: 입력이 같은 러너 테스트 exe(로그 `test build up to date`, 테스트는 언제나 실행)와
  바뀌지 않은 소스의 Client 코드 분석. 분석은 전용 폴더에서 하므로 일반 빌드 산출물을 건드리지 않는다.
- **`-Full`**(`Test.ps1 -NoBuildCache`, `Build.ps1 -Analyze -Target Rebuild`): 둘 다 처음부터 다시 만든다.
  Visual Studio·Windows SDK를 바꾼 뒤, 보관한 결과가 의심될 때, 수정 시각을 되돌리는 도구로 파일을 바꿨을 때 쓴다.
- **`-Asan`**(`Test.ps1 -Asan`): 러너의 테스트 소스를 `/fsanitize=address`로 늘 다시 빌드해 돌린다. `-Core`와 함께 쓰지 않는다.
  - 할당기는 프로세스 전체에서 바뀌므로, 계측하지 않은 Client 객체의 해제된 메모리를 테스트가 읽어도 잡힌다.
    Client 코드 자체의 접근은 계측하지 않는다.
  - 계측하지 않은 .obj와 섞이므로 vector·string 컨테이너 주석은 끈다.
  - 오류가 나면 그 러너 로그(`build/verify/<러너>-Debug.log`)에 `ERROR: AddressSanitizer`와 호출 스택이 남는다.
  - 돌린 뒤 `bin/x64/Debug`의 러너 exe는 계측된 것이다. 다음 `Test.ps1`이 다시 가져다 놓는다.

**경고는 오류다.** 스크립트로 빌드하는 모든 것(러너 테스트 exe, 솔루션의 모든 프로젝트, Client 코드 분석)의 컴파일·링크·
분석 경고는 그 단계를 실패시키고, 고칠 때까지 다시 돌려도 실패한다.

- 러너를 직접 실행하거나 Visual Studio에서 빌드할 때는 적용되지 않는다.
- 엔진·변환기에서 난 경고는 그 저장소에서 고친다.
- 표준 라이브러리·외부 헤더 줄의 경고도 우리 코드가 원인이면 우리 코드를 고친다. 옵션이나 `#pragma`로 끄지 않는다.

### 스타일 검사

`Scripts/Verify/check_style.py`는 [코드 구조 원칙](../Design/Principles.md#코드-구조-원칙)을 어긴 자리 가운데 기계적으로
찾을 수 있는 것을 센다. 엔진 저장소에 같은 파일이 있고, 저장소마다 `style-config.json`이 범위를 정한다.

- YOUMU 범위: `Client`와 도메인 라이브러리. `Tests`, `/ThirdParty/`, `/Assets/`, 생성 파일 `Client/Texts/GameIdentity.h`는 뺀다.
- 엄격 규칙(`style-config.json`의 `strict`): YOUMU는 `raw-pointer-member`와 `reference-member`. 이유 주석이 있어도 세므로 멤버로 남는 빌림은
  `Borrowed<T>`로 두고, `Borrowed<T>`로 둘 수 없는 포인터·참조·view만 `style-allow`에 종류(`static table`, `one call`, `identity key: compared only`,
  `domain type: no anchor`, `ClientLogic: no engine dependency`, `domain library: no engine dependency`)를 적는다. 엔진은 `reference-member`만 엄격하고, 이유에 실제 수명을 적는다.
- `VerifyAll.ps1`은 YOUMU와 서브모듈 엔진을, 도메인 CI는 YOUMU를 검사한다.

| 규칙 | 세는 것 |
| --- | --- |
| `singleton-instance` | `static ... Instance(` 접근자 |
| `static-local` | 함수 안의 가변 `static` 객체(`const`·`constexpr` 아님) |
| `global-mutable` | namespace 범위의 가변 변수, 클래스의 가변 `static` 데이터 멤버 |
| `shared-ptr-reason` | `shared_ptr`를 담는 클래스 멤버·namespace 변수인데 그 선언이나 바로 윗줄에 주석이 없음 |
| `raw-pointer-member` | 클래스의 raw pointer 데이터 멤버(멤버 포인터 `T C::*` 제외)인데 그 선언이나 바로 윗줄에 주석이 없음. 엄격 규칙이면 주석이 있어도 |
| `reference-member` | 엄격 규칙일 때만 센다. 클래스의 참조(`T &`) 데이터 멤버와, 이름이 `_`로 끝나는 `span`·`string_view`·`reference_wrapper` 데이터 멤버 |
| `raw-new`, `release` | `new` 식, `.release()` |
| `throw`, `catch` | `throw`, `catch (` |
| `mutable` | 클래스의 `mutable` 데이터 멤버 |
| `const-cast` | `const_cast<` |
| `bool-out-error` | bool을 돌려주며 const가 아닌 `std::string&`/`std::wstring&` 인자를 받는 함수 |
| `sentinel-default` | 클래스 멤버의 `{-1}`·`= -1` 기본값 |
| `enum-switch` | `switch (` |

- **위반 0**: 위반이 하나라도 있으면 실패한다. 기준치는 없다.
- **새 규칙**: 규칙을 더하거나 넓히는 PR은 그 규칙에 걸리는 기존 위반을 같은 PR에서 고친다.
- **고칠 수 없는 자리만**(실제 오류의 `throw`, OS API가 요구하는 `const_cast` 등): 그 줄이나 바로 윗줄에
  `// style-allow(규칙): 이유`를 달면 세지 않는다. 고칠 수 있는 위반에 달지 않는다. 폴더 단위 예외는
  `style-config.json`의 `allow`에 이유와 함께 둔다.
- **허용 조건**: 아래 규칙은 조건에 맞는 `style-allow`만 받는다. 맞지 않으면 주석이 없는 것으로 센다. `reference-member`는 YOUMU만, 나머지는 두 저장소가 같다.

  | 규칙 | `style-config.json` | 받는 `style-allow` |
  | --- | --- | --- |
  | `enum-switch` | `allow-reasons` | 이유가 `small`·`simple`·`closed`로 시작([구조](../Design/Principles.md#구조)) |
  | `reference-member` | `allow-reasons` | 이유가 위 엄격 규칙의 종류 가운데 `static table`·`one call`·`domain …`·`ClientLogic`의 첫 낱말로 시작 |
  | `mutable` | `allow-reasons` | 이유가 `counter`(감시용 카운터)나 `lazy`(dirty 플래그로 무효화하고 `const` get에서 다시 계산하는 캐시)로 시작 |
  | `global-mutable` | `allow-only` | 감시 모듈 파일 안. YOUMU `YOUMU.Diagnostics/`와 테스트의 할당 횟수 hook(`Tests/Presentation/EditorFoundationTests.cpp`, `Tests`는 지금 검사 범위 밖), 엔진 `CrashDump.cpp`·`ThrownExceptionWatch.cpp`·`BackgroundWork.cpp` |

```powershell
python Scripts/Verify/check_style.py --changed [기준]  # PR 전: 기준(기본 origin/main)과 다른 파일과 새 파일만
python Scripts/Verify/check_style.py --files a.cpp b.h
python Scripts/Verify/check_style.py                   # 전체
python Scripts/Verify/check_style.py --list [규칙]     # 지금 잡히는 자리
python Scripts/Verify/check_style.py --self-test       # 규칙마다 일부러 넣은 위반을 잡는지
```

잡지 못하는 것(리뷰에서 본다): 순환 참조, `new` 말고 다른 동적 할당(`make_unique`·`vector` 성장·프레임마다의 할당),
`switch`가 enum인지와 동작이 갈리는지(모든 `switch`를 센다), 괄호로 초기화한 전역(`T g(1);`), 지역 변수의 공동 소유,
이름이 `_`로 끝나지 않는 `span`·`string_view`·`reference_wrapper` 멤버(아래), `style-allow`한 참조·view의 수명, 주석의 내용(허용 조건이 보는 첫 낱말 말고), 문자열 말고 다른 out 인자와 0·`INT64_MIN` sentinel,
`throw`가 정상 실행 경로인지(smoke가 확인), `const` 기본(clang-tidy `misc-const-correctness`).

`reference-member`는 view를 이름으로 가른다. `_`로 끝나면 class가 간직하는 상태로 보고 세고, 끝나지 않으면 struct 필드로 보고 세지 않는다.
struct의 view 필드는 거의 모두 정적 표, 화면 글자 묶음(`Client/Texts`), 호출 한 번의 인자·결과이고, view는 `Borrowed<T>`로 바꿀 수 없어
세어도 이유 주석만 늘기 때문이다. 이름에 기댄 기준이므로 `_` 없이 지은 상태나 오래 보관하는 struct의 view는 빠져나간다. `using`으로 다른 이름을 붙인 참조·view(`NodeRef`)도 세지 못한다. 리뷰에서 본다.

### 직접 실행

스크립트 없이 x64 Developer PowerShell에서 할 때(경고를 오류로 올리는 설정과 잠금은 적용되지 않는다):

- 빌드: `msbuild YOUMU.sln /m /t:Rebuild /p:Configuration=Debug /p:Platform=x64`.
- 로직: `bin/x64/<구성>/YOUMU.Rhythm.Tests.exe --catalog-root Client/Assets/Songs`. `--list`는 테스트 이름, `--filter Chart`는
  이름 부분 일치 선택. 실패나 빈 선택은 종료 코드 1. 전체 검증에서는 `--filter`를 쓰지 않는다.
- smoke: 게임 exe에 `--smoke-test`, `--smoke-lobby`, `--smoke-gameplay`, `--smoke-editor`. 종료 코드 0이 통과다.
  GUI exe는 `$LASTEXITCODE`가 비어 있을 수 있으므로 `Start-Process -Wait -PassThru`의 `ExitCode`를 본다.

## 정적 분석과 기능별 회귀

- MSVC Code Analysis 또는 clang-tidy를 실제 x64 구성의 include·define·C++20 설정으로 돌린다. 파싱 오류는 실패다.
  `Build.ps1 -Analyze`가 Client를 분석한다. 바꾼 도메인 프로젝트는 같은 방식으로 직접 분석한다.

  ```powershell
  msbuild Client/YOUMU.Client.vcxproj /t:Rebuild /p:Configuration=Debug /p:Platform=x64 /p:BuildProjectReferences=false /p:RunCodeAnalysis=true
  ```
- `.clang-format`·`.editorconfig`는 변경 영역의 서식 기준이다. `.clang-tidy`에는 clang-analyzer·bugprone·performance 규칙이 있다.
  일괄 서식 변경과 진단 억제는 하지 않는다. 새 경고는 고치고, 범위 밖 기존 경고와 도구 제한은 따로 보고한다.
- 기능별 회귀는 [Presentation 러너](../../Tests/Presentation/README.md)다. [변경 영향 지도](ChangeImpactMap.md)에서 골라
  두 구성으로 돌린다.
- 실제 엔진을 띄우는 검사는 빌드나 다른 검사와 동시에 돌리지 않는다(숨김 실행의 준비 대기 한도가 고정 시간이다).
- 화면 합성 비용: Debug 빌드의 F7 성능 띠 `Draws`(엔진
  [PerformanceStatistics](../../Dependencies/PhantomCore/Docs/PerformanceStatistics.md)). Release 띠에는 FPS·UPS만 있다.
- 엔진 변경은 엔진 저장소의 `AGENTS.md`와 SDK 회귀를 따른다. 엔진 코드 분석은 SDK와 공개 SDK 테스트 프로젝트를 모두 본다.
- 변환기 변경은 변환기 저장소의 단위·CLI 검사를 한다. 실제 출력의 카탈로그·모드 세션 검증은 Client에서 한다.
- 다시 만들 수 있는 목록 캐시와 영속 기록 DB를 같은 복구 정책으로 다루지 않는다.

## 도메인 CI와 검증 한계

`.github/workflows/domain-tests.yml`(Windows, main push·PR)의 작업은 둘이다.

| 작업 | 하는 일 | 하지 않는 것 |
| --- | --- | --- |
| `domain` | Debug/Release로 `Tests/Rhythm/YOUMU.Rhythm.Tests.vcxproj`를 빌드하고 로직 테스트 실행 | 엔진 빌드. 곡이 Git에 없어 `--catalog-root` 테스트(곡 목록·판정 회귀·YME·전체 노트 재생)는 개발 PC의 `Test.ps1`만 돌린다. QA는 도메인 라이브러리의 Release를 쓰므로 따로 없다(QA 빌드는 엔진 CPU CI와 `VerifyAll.ps1`) |
| `architecture` | 서브모듈(엔진, 난이도 모듈) checkout, `Scripts/CheckArchitecture.ps1 -AllowMissingConverter`, 화면 글자 키 self-test와 검사, 스타일 self-test와 스타일 검사, 같은 색·똑같은 코드 검사 | 엔진 빌드 |

- `-AllowMissingConverter`는 변환기 형제 저장소가 없을 때만 변환기 프로젝트 네 개와 그 저장소 아래의 누락 참조를 경고로
  낮춘다. 다른 검사(누락 참조·도메인 경계·순환 참조·소스/filter)는 유지한다. 변환기 저장소가 일부만 있거나 스위치를
  생략하면 누락은 오류다.
- 도메인 CI와 smoke는 Presentation·실제 장치 검증을 대신하지 않는다. 시각 지정 replay·자동 UI 입력·PCM/mixer 검사는
  실제 키보드·마우스 조작이나 청음이 아니다. 완료 보고에서 구분한다.

알려진 빌드 사항:

- `Build.ps1`의 자동 재시도 뒤에도 LNK1103이 나면 OBJ·LIB·대상 PDB와 실제 링크 명령을 먼저 보존한 뒤 비교한다.
  재시도가 실패하면 중간 파일은 지우지 않고 남는다.
- Release·QA는 증분이 아닌 전체 LTCG(`/LTCG`)로 링크한다(`Directory.Build.targets`에 이유). Visual Studio나 명령줄에서
  `/LTCG:incremental`로 바꾸지 않는다. 링크 오류를 피하려고 최적화를 끄거나 경고를 억제하지 않는다.

## 완료와 동기화

- 변경 코드와 직접 호출부의 정확성·수명·오류/경계·동시성·책임을 검토한다.
- 실행한 구성·분석 도구·검사·미검증 범위와 사용자 데이터 보존 여부를 보고한다.
- 브랜치·PR·병합 요청·엔진 gitlink 순서는 [작업 방식](Workflow.md)과 `AGENTS.md`의 Git 절을 따른다.
