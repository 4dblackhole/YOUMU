# 용어집

한 줄 정의다. 규칙은 링크한 문서가 기준이다.

## 저장소와 파일

| 용어 | 뜻 |
| --- | --- |
| YOUMU | 이 게임의 프로젝트·코드 이름([ID-01.1](Design/Decisions.md#id-01-제품과-이름)) |
| PhantomCore | 재사용 엔진. 서브모듈 `Dependencies/PhantomCore` |
| OsuTaikoConverter | `.osu` 하나를 YMM·YMP·YME로, YMP 하나를 `.osu`로 바꾸고 osu! 팩의 곡 이름을 추측하는 별도 저장소의 변환기 |
| Client | 엔진 위의 게임 쪽 코드(`Client/`) |
| RPG | 플레이 규칙의 원래 코드베이스 `../RPG`([GAME-01](Design/Decisions.md#game-01-rpg-포커스)) |
| 곡 폴더 | `Songs/<곡 폴더>`. YMM 하나와 그 곡의 YMP·YME·음원·배경([배치](Features/Assets.md#곡-폴더-배치)) |
| YMM · YMP · YME | 곡 정보 · 패턴(난이도 하나) · 효과 파일([형식](Formats/README.md)) |
| 마디·위치 | 채보 시각을 적는 `마디, 분자/분모` 유리수 위치([Timing](Formats/Timing.md)) |
| SongCatalog · SongLibrary | Songs를 훑어 만든 곡·패턴 목록 · 목록·선택 상태·미리듣기 묶음 |
| 내장 자산 | EXE에 묶인 기본 스킨·글꼴·기본곡([자산](Features/Assets.md)) |
| 스킨 | `Skins/<폴더>`. 같은 상대 경로의 그림이 내장 그림보다 먼저 쓰인다 |

## 노트

| 용어 | 뜻 |
| --- | --- |
| 동 · 캇 | 빨강(가운데)·파랑(테두리) 기본 노트. 큰 동·큰 캇은 두 번 친다 |
| 보라 | 동과 캇을 한 번씩(순서 무관) 치는 노트 |
| 롤 · 틱 롤 | 구간 동안 연타하는 롱노트. 틱 롤은 틱마다 한 번만 받는다 |
| 풍선 · 뎅뎅 | 정해진 횟수를 구간 안에 치는 롱노트. 풍선은 동만, 뎅뎅은 동·캇 교대 |
| Buzz | 헤드를 친 뒤 같은 색을 누르고 있는 롱노트([GAME-04](Design/Decisions.md#game-04-buzz와-틱)) |
| 헤드 · 테일 · 틱 | 롱노트의 시작·끝, 그 사이의 판정 격자 지점 |
| Lane · Gear | 노트가 흐르는 줄 하나 · Lane 묶음과 스크롤(`ScrollGear`) |
| 논리 노트 | 정확도 집계의 단위. 큰 노트·롱노트도 하나다 |

## 판정과 점수

| 용어 | 뜻 |
| --- | --- |
| MAX · Perfect · Great · Good · Bad | 타이밍 등급. 레벨 50에서 ±4.5/9.5/23.5/54.5/90 ms([Rules](Features/Gameplay/Rules.md#판정과-점수)) |
| MISS | 치지 못하고 지나간 노트, 또는 Retire로 남은 노트 |
| POOR | 거부된 틀린 입력. 그 노트의 최종 정확도는 0([GAME-03](Design/Decisions.md#game-03-poor)) |
| OK | 타격·틱을 하나라도 처리하고 끝난 롤 계열 노트 |
| 정확도 | 논리 노트 점수의 평균(%)([GAME-02.8](Design/Decisions.md#game-02-판정과-정확도)) |
| SCORE | 정확도 × 100,000,000 × 처리한 논리 노트 비율 |
| JudgeLevel | 판정 폭 레벨. 레벨 `L`의 폭은 레벨 50의 `50/L`배 |
| 싱코페이션 · Highlight | YME 구간 설정. 판정 폭을 등급마다 10 ms 넓힘 · 판정원 강조 연출 |
| HP 게이지 | 판정에 따라 오르내리는 체력. 기본 게이지는 60% 이상이면 클리어([Ymp HP](Formats/Ymp.md#hp-게이지)) |
| 배드말림 방지 | 앞 노트가 늦은 Bad이고 다음 노트가 Good 범위에 들면 앞 노트를 바로 MISS로 넘기는 규칙 |

## 플레이

| 용어 | 뜻 |
| --- | --- |
| 플레이 옵션 | Scroll Speed·Accelerate(재생 속도 0.5~2.0배)·Mirror·Random·Metronome·JudgeLevel 덮어쓰기·HP 게이지([PLAY-01](Design/Decisions.md#play-01-플레이-옵션)) |
| PlayState | 플레이 실행 상태 Loading·Gameplay·Pause·Ending([상태 전이](Architecture/Gameplay.md#상태-전이)) |
| Resume · Rewind · Retry · Retire | 일시정지 메뉴의 재개·되감기·새 시도·포기([Pause](Features/Gameplay/Pause.md)) |
| 개별 오프셋 | 패턴마다 저장하는 오프셋. 글로벌 오프셋에 더해진다([Audio](Features/Gameplay/Audio.md#개별-오프셋)) |
| 재시작 키 | 플레이 중 0.5초 누르면 처음부터 다시 시작하는 키 |
| 결과 · 기록 DB | 결과 화면으로 넘기는 값(`IPlayResult`) · 그것을 저장하는 `Data/Result/plays.sqlite3` |

## 시간·엔진·작업

| 용어 | 뜻 |
| --- | --- |
| QPC · Raw Input | Windows 고해상도 시계 · 키 입력을 순서와 QPC 시각 그대로 받는 Win32 입력. 판정의 기준([TIME-01](Design/Decisions.md#time-01-시간과-입력)) |
| DSP 시각 | 오디오 mixer의 sample 시계. 소리를 미래 시각에 예약할 때 쓴다 |
| RhythmTimer | 세션마다 하나인 시계. QPC·채보 시각·DSP 시각을 서로 바꾼다 |
| Scene | 화면 하나의 객체([Scene 표](Architecture/Overview.md#화면scene)) |
| KeepAlive · DestroyOnExit | Scene 수명 정책. 나갈 때 남길지, 파기하고 다음에 새로 만들지 |
| Visual2D · Canvas | 엔진의 2D 노드 트리와 그것을 그리는 화면([Visual2DGuide](Features/Visual2DGuide.md)) |
| Snapshot(진입 요청) | 곡 선택이 넘기는 `GameplayLaunchRequest` 값 복사본 |
| 지휘 세션 · 작업 세션 | PR을 검증·병합하는 세션 · 자기 워크트리에서 일하고 병합을 요청하는 세션([역할](Contributing/Workflow.md#역할)) |
| 공유 잠금 | 여러 세션의 빌드·게임 실행이 겹치지 않게 하는 `Scripts/Verify`의 대기열 잠금 |
| 러너 | `Tests/Presentation/Run*.ps1`. 실제 Client 코드를 링크한 화면·입력 회귀 테스트 |
