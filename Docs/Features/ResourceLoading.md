# 목록·패턴·자원 로딩

곡 목록용 메타데이터와 플레이 세션을 따로 읽는다. 목록은 worker가 점진적으로 채우고 디스크 캐시를 다시 쓰며,
플레이 직전에는 선택한 원본을 다시 검증한다.
설계: [LOAD-01](../Design/Decisions.md#load-01-로딩과-캐시), [FMT-01](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본),
[DATA-01](../Design/Decisions.md#data-01-결과와-기록).

- 목록은 노트를 상주시키지 않는다. 화면 인근 카드만 만들고 선택한 패턴만 플레이 세션으로 만든다.
- 노트 수: 주입한 모드 계산기가 YMP와 YME로 실제 세션을 만들어 논리 노트 수를 얻고 수치만 캐시한다(Chart는 Modes를 참조하지
  않음). YME가 바뀌어도 그 YMP의 집계를 무효화한다. 계산기를 주지 않은 전체 문서 API의 노트 수는 미상이다.

## 소유권과 스레드

| 소유자 | 책임 |
| --- | --- |
| `ChartLoadWorkers` | worker 스레드 둘과 작업 큐. `YOUMUGame`의 값 멤버, 목록·플레이·Retry·에디터 문서 로드에 빌려줌 |
| `ChartLoadJob` | 작업 하나의 결과 Poll과 협력 취소. Scene에서 join하지 않음 |
| `SongCatalogLoader` | 탐색 작업, 최신 루트의 부분/최종 결과만 게시 |
| `SongCatalog::MetadataIndex` | 목록용 메타데이터·노트 수·유효 BPM 범위·진단 |
| `SongCatalogIndex` | 버전·루트·체크섬을 검증하는 재생성 가능한 디스크 캐시 |
| `PlaySessionLoader` | 선택 YMP/YME 파싱·검증·모드 세션 생성 |
| `MusicSelectScene` | 오래된 진입 결과를 버리고 성공한 세션을 launch store로 넘김 |
| `GameplaySessionController` | 검증된 세션 재사용, 직접 진입·Retry의 비동기 로딩, 자원 준비 뒤 clock 시작 |
| `RhythmTestScene` | 오디오·이미지 준비를 병행, 실제 Gameplay 전에는 플레이 Canvas를 보이지 않음 |

`BuiltInAssets`와 `UiFonts`는 [Assets](Assets.md#소유권)가 원본이다.

- worker는 복사한 경로와 데이터만 갖고 Scene·노드·엔진 observer를 참조하지 않는다.
- GPU 등록과 Canvas 조립은 Scene 스레드에서 한다. 메인 Update는 파일 읽기를 기다리지 않는다.
- 프로세스 종료는 worker에 취소를 전달하고 join한다. 실행 중인 OS 파일 I/O를 강제로 끊지는 않는다.
- 플레이 화면은 샘플·음악·이미지가 준비되고 공통 QPC/DSP 시작 시점에 도달한 뒤에 보인다(첫 입력음이 버려지지 않게).
  오디오 준비 실패는 오류/Pause/Retry 경로로 간다([오디오 계약](Gameplay/Audio.md)).

취소: 화면·선택·루트가 바뀌면 이전 작업에 취소를 요청하고 결과를 버린다. 예외를 쓰지 않고 단계 사이에서
`ChartLoadStopped`로 확인한다(`YOUMU.Chart/Parsing/LoadCancellation.h`).

| 작업 | 확인 지점 |
| --- | --- |
| 카탈로그 | 색인 읽기 뒤, 곡 폴더마다, 곡(YMM)마다, 패턴마다, 색인 쓰기 전 |
| 플레이 로드 | 파일마다, 세션 구성의 단계마다(타임라인·노트 컴파일 뒤, 노트 구성 뒤, 마무리 전) |

- 멈춘 로드는 `cancelled` 결과(`ModeLoadResult::Cancelled()`, `SongCatalogLoadResult::cancelled`)를 돌려주고 로더가 버린다.
- 한 파일의 해석과 타임라인 계산·정렬은 중간에 끊지 않는다. 노트 세기도 차트마다 끝까지 센다(세다 만 값이 캐시에 안 남음).
- 완료된 세션·타임라인에는 취소 토큰을 두지 않는다. 취소를 차트 오류 진단으로 캐시하지 않는다.
- 열 수 없는 차트 파일은 예외 없이 그 파일의 진단이 된다.

## 점진 목록과 조기 진입

- 유효한 YMM 메타데이터를 먼저 게시하고, 음원·YMP/YME 검증과 노트 수 계산을 시도한 패턴을 하나씩 추가한다.
  부분 결과는 경로로 합쳐 같은 항목을 중복 생성하지 않는다. 전용 로딩 문구는 없다.
- 탐색은 타이틀과 게임 곡 선택이 함께 쓰는 `SongLibrary`가 처음 초기화될 때(보통 타이틀 첫 진입) 시작한다.
  에디터 곡 선택의 `SongLibrary`는 그 화면에 처음 들어올 때 따로 탐색한다.
- 읽힌 패턴은 탐색 중에도 선택해 플레이·에디터에 진입할 수 있다.
- 탐색은 Scene을 떠나도 계속되고, 같은 루트의 진행 중 탐색은 재진입 때문에 초기화하지 않는다.
- 같은 루트를 다시 훑으면 지금 목록과 선택을 둔 채 새 항목으로 갈아 끼운다(재생 중인 곡이 안 끊김).
  최종 정렬 뒤에도 선택 경로를 복원하고 검색·필터를 유지한다.
- 루트가 바뀌면 이전 세대를 취소하고 빈 목록에서 다시 시작한다.
- 다시 탐색하는 때(`SongLibrary::RefreshCatalogIfChanged`): 타이틀·곡 선택에 들어올 때(첫 진입은 Initialize가 탐색을 시작)와
  게임 창이 다른 프로그램 뒤에서 다시 앞으로 왔을 때(엔진 `UpdateContext::cameToFront`). 그때 Songs 폴더를
  `SongsFolderStamp`로 훑어 지난 탐색이 시작할 때와 같으면 아무것도 하지 않는다.
  - 훑는 것(파일을 열지 않음): 곡 폴더와 그 바로 아래 항목, `Music`의 파일, `Chart/<차트 세트>`의 파일. 파일은 이름·쓰기
    시각·크기, 폴더는 이름만(상위 목록이 보이는 폴더 시각은 NTFS가 늦게 고친다).
  - 그래서 곡·차트 세트·파일을 더하거나 지우거나 이름을 바꾸거나 다시 쓰면(탐색기, 메모장, 에디터 저장) 다시 탐색한다.
  - 게임 창이 앞에 있는 동안 다른 프로그램이 바꾸면 다음 진입이나 창 복귀까지 모른다.
  - 가져오기·곡 삭제·새 난이도처럼 게임이 바꾸면 그 자리에서 바로 다시 탐색한다(`RefreshCatalog`).
- 다시 탐색한 뒤 미리듣기·타이틀이 듣던 곡의 음원이 목록에 없으면(곡을 지움) 그 소리를 멈춘다.
  곡 선택은 새로 포커스된 곡을 듣고, 타이틀은 다른 곡을 고른다.
- 원본을 바꾸는 새 난이도 생성·가져오기는 탐색이 끝난 뒤에만 허용한다.

## 캐시와 포맷 변경

캐시 파일: `%LOCALAPPDATA%/YOUMU/SongCatalog/<곡 루트 해시>.bin`. 원본 YMM/YMP/YME와 독립이다.

- 손상·쓰기 불가·버전 불일치는 migration 없이 원본에서 다시 만든다.
- 항목: 문서와 진단, 노트 수, BPM 범위, 채보 길이, HP(누락 시 9.00), 패턴 파일의 SHA-256(컬렉션의 채보 식별).
- 크기·수정 시각이 바뀐 문서만 다시 읽는다. 추가·삭제된 파일과 음원·YME 의존성은 매 갱신에서 확인한다.
- 크기와 수정 시각을 모두 보존한 외부 수정은 목록 갱신에서 빠질 수 있다. 플레이는 항상 원본으로 검증한다.
- 원본의 `Version:`은 캐시 버전과 별개다.

버전은 `YOUMU.Chart/Catalog/SongCatalogCacheVersion.h`의 두 값이다.

| 값 | 올리는 때 |
| --- | --- |
| `SongCatalogParserRevision` | 문법·기본값·진단·노트 수·목록 해석이 바뀔 때. 허용 문법을 늘릴 때도(이전 실패 진단이 캐시에 남음) |
| `SongCatalogCacheSchema` | 캐시 필드나 바이너리 배치가 바뀔 때 |

포맷을 고치는 변경에는 parser revision 증가와 캐시 재구축 회귀를 함께 넣는다.
로컬 기록 DB는 재생성 캐시가 아니므로 지우거나 다시 만들지 않는다([PlayOptions](Gameplay/PlayOptions.md#로컬-기록)).

## 참고와 검사

- 남는 비용: 캐시 최초 생성·parser revision 변경 때의 전체 검증, 오디오의 전체 PCM 준비, 최초 GPU 등록·Canvas 조립.
- 회귀가 보는 것: 캐시 재사용, 원본·의존성 변경, 삭제, 버전·체크섬 손상, 쓰기 불가, 선택 변경 중 세션 게시,
  첫 화면의 자원 준비와 최초 Don/Kat 출력. 러너는 [변경 영향 지도](../Contributing/ChangeImpactMap.md)와
  [Presentation tests](../../Tests/Presentation/README.md).
- 성능 수치는 실행 시간 보장으로 쓰지 않는다.
