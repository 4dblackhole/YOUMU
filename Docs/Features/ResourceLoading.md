# 목록·패턴·자원 로딩

설계 기준: [LOAD-01](../Design/Decisions.md#load-01-로딩과-캐시),
[FMT-01](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본),
[DATA-01](../Design/Decisions.md#data-01-결과와-기록).

목록용 메타데이터와 실제 플레이 세션을 분리합니다. 목록 표시를 위해 모든 노트를
상주시킬 필요가 없으며, 플레이 직전에는 선택한 원본을 다시 검증합니다.
노트 수는 주입한 모드 계산기가 YMP와 YME로 실제 세션을 구성해 논리 노트 객체 수를 얻고,
임시 세션을 해제한 뒤 수치만 캐시합니다. Chart는 Modes를 참조하지 않습니다. YME 변경도
해당 YMP의 집계 캐시를 무효화합니다. 계산기를 주지 않은 전체 문서 API의 노트 수는 미상입니다.

## 소유권과 스레드

| 소유자 | 책임 |
| --- | --- |
| `BuiltInAssets` | 내장 팩 설치와 팩·EXE·외부 자산 폴더 해석. `wWinMain`이 게임 클라이언트보다 먼저 선언해 소유하고 게임 클라이언트·Scene·View에 const 참조로 빌려줌(전역·싱글턴이 아님, [내장 자산](Assets.md#소유권)) |
| `UiFonts` | 내장 UI 글꼴 경로를 생성 때 한 번 찾아 보관. `YOUMUGame`이 값 멤버로 소유하고 Scene·View에 const 참조로 빌려줌 |
| `SongCatalogLoader` | 복사한 루트·파서 캐시의 작업 수명, 최신 루트의 부분/최종 결과만 게시 |
| `ChartLoadJob` | 두 worker(`ChartLoadWorkers`)의 데이터 작업 큐, future Poll·협력 취소; Scene에서 join하지 않음. 게임 클라이언트(`YOUMUGame`)가 하나를 값 멤버로 소유하고 곡 목록·곡 선택·플레이·Retry·에디터 문서 로드에 참조로 빌려줌(싱글턴이 아님) |
| `SongCatalog::MetadataIndex` | 목록용 메타데이터·노트 수·유효 BPM 범위·진단; 일반 `Load`는 전체 문서 API |
| `SongCatalogIndex` | 버전·루트·체크섬을 검증하는 재생성 가능한 디스크 캐시 |
| `PlaySessionLoader` | 선택 YMP/YME 파싱·검증·모드 세션 생성; 완료 future만 Poll로 이동 |
| `MusicSelectScene` | 선택/루트/Scene 변경 시 오래된 진입 결과 제외, 성공 세션을 launch store로 전달 |
| `GameplaySessionController` | 검증 세션 재사용, 직접 진입/Retry의 비동기 로딩, 자원 준비 후 clock 시작 |
| `RhythmTestScene` | 오디오/이미지 준비 병행, 실제 Gameplay 전 플레이 Canvas 노출 방지 |

worker는 경로와 데이터를 소유하며 Scene·노드·엔진 observer를 참조하지 않습니다.
GPU 등록과 Canvas 조립은 Scene 스레드에서 수행합니다. 메인 Update는 파일 읽기 완료를
기다리지 않습니다. 화면/선택/루트 변경은 이전 세션 작업에 취소를 요청하고 그 결과를 버립니다.
취소는 예상된 결과이므로 예외를 쓰지 않고, 단계 사이에서 `ChartLoadStopped`로 확인합니다
(`YOUMU.Chart/Parsing/LoadCancellation.h`).
- 카탈로그: 색인 읽기 뒤, 탐색 중 곡 폴더마다, 곡(YMM)마다, 패턴마다, 색인 쓰기 전.
- 플레이 로드: 파일마다, 그리고 세션 구성의 단계마다(타임라인·노트 컴파일 뒤, 노트 구성 뒤, 마무리 전).

멈춘 로드는 `cancelled`가 표시된 결과(`ModeLoadResult::Cancelled()`, `SongCatalogLoadResult::cancelled`)를 돌려주고,
Client 로더는 그것을 끝나지 않은 결과처럼 버립니다. 한 파일의 해석과 타임라인 계산·정렬은 짧아서 중간에 끊지 않습니다.
완료된 세션·타임라인에는 취소 토큰을 보관하지 않습니다. 취소를 차트 오류 진단으로 캐시하지 않습니다.
카탈로그의 노트 세기는 차트마다 끝까지 세므로, 세다 만 값이 캐시에 남지 않습니다.
열 수 없는 차트 파일도 예외 없이 그 파일의 진단이 됩니다.
작업 자체는 복사 데이터만 소유합니다. 프로세스 종료는 worker에 취소를 전달하고 join하며,
실행 중인 OS 파일 I/O나 점검 사이의 연산을 강제로 중단하는 계약은 아닙니다.

검색에서 얻은 크기/수정 시각과 문서별 정렬 키를 재사용합니다. 캐시를 읽은 뒤에도
추가/삭제 및 음원·YME 의존성을 확인합니다. 화면 인근 카드만 만들고 선택한 패턴만
플레이 세션으로 구성합니다. 오디오 준비 실패는 오류/Pause/Retry 경로로 전달합니다.
첫 입력음이 준비 전에 버려지지 않도록 샘플·음악·이미지가 준비되고 공통 QPC/DSP
시작 시점에 도달한 뒤 플레이 화면을 표시합니다. [오디오 계약](Gameplay/Audio.md)을 참고합니다.

## 점진 목록과 조기 진입

카탈로그는 유효한 YMM 메타데이터를 먼저 게시하고, 참조 음원·YMP/YME 검증과 논리 노트 수
계산을 시도한 패턴을 각각 추가합니다. 부분 결과는 메타데이터/패턴 경로로 합치며, 같은 항목을
중복 생성하지 않습니다. 최종 정렬 뒤에도 선택 경로를 복원하고 검색·필터를 유지합니다.
첫 탐색 중 비어 있는 목록은 전용 로딩 문구 없이 `NO DIFFICULTIES`를 표시합니다.

탐색은 타이틀과 게임 곡 선택이 함께 쓰는 `SongLibrary`가 처음 초기화될 때(보통 타이틀 첫 진입) 시작하므로
타이틀 음악 플레이어도 같은 목록을 씁니다. 에디터 곡 선택의 `SongLibrary`는 그 화면에 처음 들어올 때 따로 탐색합니다.
읽힌 패턴은 전체 탐색 중에도 선택해 플레이/편집기에 진입할 수 있습니다. 플레이는 현재
원본을 다시 검증하고, KeepAlive Scene이 빌린 `SongLibrary`의 카탈로그 탐색은 계속됩니다. 같은 루트의
진행 중 탐색을 재진입 때문에 초기화하지 않으며, 같은 루트를 다시 훑을 때는 지금 목록과 선택을 둔 채 새 항목으로
갈아 끼웁니다(재생 중인 곡이 끊기지 않음). 루트 변경은 이전 세대를 취소하고 빈 목록에서 다시 시작합니다.
원본을 바꾸는 새 난이도 생성·가져오기는 전체 탐색이 끝난 뒤 허용합니다.

## 캐시와 포맷 변경

캐시: `%LOCALAPPDATA%/YOUMU/SongCatalog/<곡 루트 해시>.bin`.
원본 YMM/YMP/YME와 독립적이며 손상·쓰기 불가·버전 불일치는 원본 로딩으로 복구합니다.
`YOUMU.Chart/Catalog/SongCatalogCacheVersion.h`의 두 값을 구분합니다.

- `SongCatalogParserRevision`: 문법·기본값·진단·노트 수·목록 해석 변경 시 증가.
  허용 문법 추가도 이전 실패 진단이 캐시에 남을 수 있으므로 포함합니다.
- `SongCatalogCacheSchema`: 캐시 필드 또는 바이너리 배치 변경 시 증가.
  캐시 항목은 문서와 진단 외에 노트 수·BPM 범위·채보 길이(곡 필터 Length)와 패턴 파일의 SHA-256(컬렉션의 채보 식별, schema 8)을 보관합니다.

불일치 캐시는 migration 없이 재구축합니다. 원본 `Version:`은 별도 계약입니다.
수정 시각/크기가 바뀐 문서와 YMM/YME 의존성만 다시 확인하며, 플레이는 항상 원본으로
검증합니다. 수정 시각과 크기를 모두 강제로 보존한 외부 수정은 목록 갱신에서 누락될 수 있습니다.
포맷 수정에는 parser revision 증가와 캐시 재구축 회귀를 포함합니다.
곡 폴더 배치로 바꾸며(YMP의 `Music metadata` 제거) parser revision은 5, cache schema는 6입니다.
명시된 HP와 누락 시 기본 9.00도 보존하며 이전 캐시는 원본에서 재구축합니다.

로컬 기록 DB는 재생성 캐시가 아니므로 삭제/재구축하지 않습니다.
기록 스키마와 복구 정책은 [PlayOptions](Gameplay/PlayOptions.md#로컬-기록)가 기준입니다.

## 참고와 검사

목록 메타데이터 저장과 플레이 데이터 지연 로딩을 분리하는 접근은 osu!의
[stable DB 설명](https://github.com/ppy/osu/wiki/Legacy-database-file-structure#osudb),
lazer의 [BeatmapInfo](https://github.com/ppy/osu/blob/master/osu.Game/Beatmaps/BeatmapInfo.cs)와
[WorkingBeatmap](https://github.com/ppy/osu/blob/master/osu.Game/Beatmaps/WorkingBeatmap.cs)을 참고했습니다.
YOUMU는 자체 파생 캐시를 사용합니다. 최초 생성/파서 revision 변경에는 전체 검증 비용이 들고,
현재 오디오의 전체 PCM 준비·최초 GPU 등록/Canvas 조립 비용도 남습니다.

회귀는 캐시 재사용·원본/의존성 변경·삭제·버전/체크섬 손상·쓰기 불가,
선택 변경 중 세션 게시, 첫 화면의 자원 준비와 최초 Don/Kat 출력을 검사합니다.
실행기는 [변경 영향 지도](../Contributing/ChangeImpactMap.md)와 [Presentation tests](../../Tests/Presentation/README.md)가 기준입니다.
성능 수치는 데이터 규모·하드웨어·OS 파일 캐시 조건을 함께 기록하고 실행 시간 보장으로 사용하지 않습니다.
