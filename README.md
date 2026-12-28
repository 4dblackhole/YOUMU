# YOUMU

비공개 리듬게임 **Y's Orchestral Unison: Melodic Ultimatum**의 Client와 게임 자산이다. 엔진은
`Dependencies/PhantomCore`, 채보 난이도 측정은 `Dependencies/RhythmDifficulty` 서브모듈이다. 표시 이름과 EXE 이름은
[GameIdentity.props](Client/Texts/GameIdentity.props)의 `GameDisplayName`, 버전은 `GameVersion`에서 만든다.

## 문서 지도

| 알고 싶은 것 | 문서 |
| --- | --- |
| 지켜야 할 규칙 | [AGENTS.md](AGENTS.md) |
| 지금 어디까지 왔나 | [진행 상황](Docs/Status.md) |
| 어떻게 일하나(브랜치·PR·검증 잠금) | [작업 방식](Docs/Contributing/Workflow.md) |
| 빌드·테스트·분석·CI | [빌드와 검증](Docs/Contributing/Verification.md) |
| 코드 구조 | [전체 구조](Docs/Architecture/Overview.md), [실행 흐름](Docs/Architecture/ExecutionFlow.md), [플레이 구조](Docs/Architecture/Gameplay.md) |
| 왜 이렇게 정했나 | [설계 기준](Docs/Design/Principles.md), [설계 결정](Docs/Design/Decisions.md) |
| 기능별 계약, 문서 전체 목록 | [문서 지도](Docs/README.md) |
| 고칠 코드와 돌릴 회귀 검사 | [변경 영향 지도](Docs/Contributing/ChangeImpactMap.md) |
| 낯선 용어 | [용어집](Docs/Glossary.md) |

## 5분 시작

필요한 것: Visual Studio 2022(C++ 데스크톱, MSVC v143), Windows SDK, FMOD Studio API for Windows, ripgrep(`rg`), Python 3.
솔루션은 형제 폴더의 비공개 변환기 저장소도 참조한다.

```powershell
git clone --recurse-submodules https://github.com/4dblackhole/YOUMU.git
cd YOUMU
git clone https://github.com/4dblackhole/OsuTaikoConverter.git ../OsuTaikoConverter
# 빌드(개발자 환경을 스스로 열고 공유 잠금을 잡음)
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/Build.ps1
# 실행
& "./bin/x64/Debug/Y's Orchestral Unison - Melodic Ultimatum.exe"
# 로직 테스트·smoke와 러너 하나(FMOD_ROOT 필요)
powershell -NoProfile -ExecutionPolicy Bypass -File Scripts/Verify/Test.ps1 -Core -Runners GameplayPauseTests
```

- FMOD 경로는 `FMOD_ROOT` 또는 MSBuild의 `FmodRoot`다. 기본 설치 경로는 `Directory.Build.props`가 찾는다.
- Visual Studio에서 `YOUMU.sln`을 열어 빌드해도 된다. 게임 EXE는 `bin/x64/<Configuration>/`에 생긴다.
- 곡은 Git에 없다(`Client/Assets/Songs` 폴더만 추적). 시험 곡은 `Test.ps1`이 주 체크아웃에서 복사한다.

## 코드

| 위치 | 책임 |
| --- | --- |
| `Client/` | 실행, Scene 조립, UI·오디오·전역 설정·로컬 기록 |
| `YOUMU.Rhythm/` | 판정·노트 규칙·Lane·스크롤·공통 타이머 |
| `YOUMU.Chart/` | YMM/YMP/YME, 타이밍, 곡 카탈로그·캐시, 문서 편집·저장 |
| `YOUMU.Modes/` | PlaySession, Taiko 노트 구성·사운드·결과 정책 |
| `YOUMU.Editor/` | 주입받은 PCM의 파형·스펙트럼 분석 |
| `YOUMU.Assets/` | 내장 기본 스킨·글꼴 |
| `Dependencies/PhantomCore/` | Win32·D3D12·Raw Input·오디오 엔진 |
| `../OsuTaikoConverter/` | 파일 형식과 Taiko 노트 계약을 쓰는 독립 변환기 |

## 기능

| 기능 | 문서 |
| --- | --- |
| 곡 선택(플레이·에디터), 새 난이도, osu! 가져오기 | [곡 선택](Docs/Features/SongSelect.md), [에디터 곡 선택](Docs/Features/EditorSongSelect.md) |
| 플레이 옵션(배속·스크롤·Mirror/Random·JudgeLevel 등)과 기록 | [플레이 옵션](Docs/Features/Gameplay/PlayOptions.md) |
| 판정 규칙, ESC 메뉴(Resume/Rewind/Retry/Retire), Debug 조작 | [규칙](Docs/Features/Gameplay/Rules.md), [일시정지](Docs/Features/Gameplay/Pause.md), [Debug 조작](Docs/Features/Gameplay/Debugging.md) |
| 결과(정확도·랭크·판정 통계·오차 그래프·SCORE), HP 게이지. 리플레이 버튼은 비활성 | [결과](Docs/Features/Gameplay/Results.md), [HP 게이지](Docs/Formats/Ymp.md#hp-게이지) |
| 에디터(노트·타이밍·효과 편집, Undo/Redo, 파형·스펙트로그램, 미리듣기) | [에디터](Docs/Features/ChartEditor.md) |
| `Option.ini`, 언어 INI, 오디오 장치·해상도·키 설정 | [TextManagement](Docs/Features/TextManagement.md) |
| 음악 재생과 PCM 시간축 | [Audio](Docs/Features/Gameplay/Audio.md) |
| 자산 위치(개발 `Client/Assets`, 배포는 EXE 옆 `Asset`), 스킨, 라이선스, 배포 | [자산·스킨](Docs/Features/Assets.md) |
| 파일 문법(YMM/YMP/YME) | [채보 형식](Docs/Formats/README.md) |
