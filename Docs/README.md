# 문서 지도

모르는 말은 [용어집](Glossary.md)에 있다. 문서를 고치는 규칙은 [설계 기준](Design/Principles.md#문서를-고칠-때)이다.

## 무엇부터 읽나

| 독자 | 순서 |
| --- | --- |
| 처음 참여하는 사람·AI 세션 | [AGENTS.md](../AGENTS.md) → [진행 상황](Status.md) → [전체 구조](Architecture/Overview.md). 나머지는 맡은 일에 필요한 것만 |
| 코드를 쓰는 사람 | [코드 구조 원칙](Design/Principles.md#코드-구조-원칙) → [작업 방식](Contributing/Workflow.md) → [빌드와 검증](Contributing/Verification.md) |
| 기능을 고치는 사람 | 관련 [결정 ID](Design/Decisions.md) → 아래의 기능 문서 → [변경 영향 지도](Contributing/ChangeImpactMap.md) |
| 구조를 이해하려는 사람 | [전체 구조](Architecture/Overview.md) → [실행 흐름](Architecture/ExecutionFlow.md) → [플레이 구조](Architecture/Gameplay.md) → 엔진 [EngineOverview](../Dependencies/PhantomCore/Docs/EngineOverview.md) |
| 스킨·그림을 만드는 사람 | [자산·스킨](Features/Assets.md) → [스킨 부품](Design/UI.md#스킨-부품) → [Penpot 참고](Design/References.md) |
| 채보를 쓰는 사람 | [채보 형식](Formats/README.md) → [차트 에디터](Features/ChartEditor.md) |

## 폴더가 답하는 질문

| 폴더 | 질문 |
| --- | --- |
| `Architecture/` | 코드가 어떻게 짜여 있나 |
| `Contributing/` | 어떻게 일하고 검증하나 |
| `Design/` | 무엇을 왜 그렇게 정했나 |
| `Features/` | 지금 어떻게 동작하나(기능별 계약) |
| `Formats/` | 파일을 어떻게 쓰나(YMM·YMP·YME) |

## 구조와 일하는 방법

| 문서 | 내용 |
| --- | --- |
| [Status](Status.md) | 구현된 것, 미구현·보류, 알려진 문제 |
| [Architecture/Overview](Architecture/Overview.md) | 저장소·프로젝트 의존, 영역별 책임과 경계, Scene 구성 |
| [Architecture/ExecutionFlow](Architecture/ExecutionFlow.md) | 시작, Scene 전환, 한 프레임, 종료, 소유권 |
| [Architecture/Gameplay](Architecture/Gameplay.md) | 플레이 화면의 클래스, 노트 규칙, 상태 전이 |
| [Contributing/Workflow](Contributing/Workflow.md) | 역할, 브랜치와 PR, 병합 요청, 세션 인계 |
| [Contributing/Verification](Contributing/Verification.md) | 빌드·테스트·분석, `Scripts/Verify` 도구, 스타일 검사, CI |
| [Contributing/ChangeImpactMap](Contributing/ChangeImpactMap.md) | 기능 → 소유 코드와 회귀 검사 |
| [Contributing/AddingGameMode](Contributing/AddingGameMode.md) | 새 게임 모드에 필요한 것의 목록과 더하는 절차 |
| [Glossary](Glossary.md) | 용어 |

## 설계

| 문서 | 내용 |
| --- | --- |
| [Design/Principles](Design/Principles.md) | 판단 순서, 코드 구조 원칙, 결정 ID 목록, 변경 규칙 |
| [Design/Decisions](Design/Decisions.md) | 카테고리·ID·하위 ID별 확정 내용과 이유 |
| [Design/UI](Design/UI.md) | 화면 설계, 공용 부품, 스킨 부품, 남은 미구현 |
| [Design/References](Design/References.md) | Penpot 페이지·보드 |
| [Design/AudioIdentity](Design/AudioIdentity.md) | 음원 고유값과 곡 폴더 이름, 가져오기 배치 |
| [Design/Proposals/RankedContent](Design/Proposals/RankedContent.md) | 랭크 콘텐츠 제안(미구현) |

## 기능

| 문서 | 내용 |
| --- | --- |
| [Title](Features/Title.md) | 로고, 타이틀, 음악 플레이어, F7 성능 띠 |
| [Screenshots](Features/Screenshots.md) | F12 스크린샷 저장, 오른쪽 아래 토스트 |
| [SongSelect](Features/SongSelect.md) | 곡 선택: 검색, 필터, 정렬, 컬렉션, 기록 영역, 우클릭 메뉴 |
| [EditorSongSelect](Features/EditorSongSelect.md) | 새 난이도, osu! 가져오기 화면 |
| [OsuImport](Features/OsuImport.md) | 변환기 경계, Client 검사, Songs 배치 |
| [ChartEditor](Features/ChartEditor.md) | 에디터 조작, 메뉴, 편집 이력, 파형·스펙트로그램 |
| [Difficulty](Features/Difficulty.md) | 채보 난이도: 재기, 저장, 다시 재는 때 |
| [ResourceLoading](Features/ResourceLoading.md) | 목록 캐시, 비동기 세션·자원 준비 |
| [TextManagement](Features/TextManagement.md) | 표시 이름, 번역, 글꼴, 옵션, 키 설정, `Option.ini` |
| [Assets](Features/Assets.md) | 스킨, 곡 폴더 배치, 내장 자산, 배포 |
| [Visual2DGuide](Features/Visual2DGuide.md) | Canvas, PNG, 입력, Z-order 쓰는 법 |
| [CrashDiagnostics](Features/CrashDiagnostics.md) | 로그, 덤프, 장치 끊김 기록, 진단용 실행 인자 |
| [Gameplay/Rules](Features/Gameplay/Rules.md) | 노트, 포커스, 판정, 정확도, POOR, Buzz 틱 |
| [Gameplay/Presentation](Features/Gameplay/Presentation.md) | 노트·레인·키빔·판정 표시, HUD, 로딩 화면 |
| [Gameplay/PlayOptions](Features/Gameplay/PlayOptions.md) | 플레이 옵션, HP 게이지 선택, 로컬 기록과 필터 |
| [Gameplay/Audio](Features/Gameplay/Audio.md) | 클립, 사운드 정책, PCM, DSP 예약 |
| [Gameplay/Pause](Features/Gameplay/Pause.md) | ESC 메뉴, 재개, 되감기, Retry, Retire |
| [Gameplay/Results](Features/Gameplay/Results.md) | 랭크, 통계, 그래프, 입력 로그 |
| [Gameplay/Replay](Features/Gameplay/Replay.md) | 시도 로그, 리플레이 형식, 일치 검사, 재생, 조작 부품 |
| [Gameplay/VideoExport](Features/Gameplay/VideoExport.md) | 리플레이와 오토플레이를 MP4로 만들기 |
| [Gameplay/AutoPlay](Features/Gameplay/AutoPlay.md) | 완벽하게 치는 입력과 그 실행 |
| [Gameplay/Debugging](Features/Gameplay/Debugging.md) | Debug 전용 정지·시간 탐색 |

## 형식

| 문서 | 내용 |
| --- | --- |
| [Formats](Formats/README.md) | 형식 진입점, 파서 위치, 캐시 무효화 |
| [YMM](Formats/Ymm.md) | 곡 정보, 로마자 표기 |
| [YMP](Formats/Ymp.md) | 패턴 metadata, 노트, 연타 수, HP 게이지 |
| [YME](Formats/Yme.md) | 히트사운드, 볼륨, 스크롤, 보간, Highlight |
| [Timing](Formats/Timing.md) | 분수 위치, BPM, 마디 길이, delay |
