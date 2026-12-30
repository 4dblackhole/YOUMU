# 진행 상황

"지금 어디까지 왔나"만 적는다. 구현된 것·미구현·알려진 문제가 바뀐 병합에서만 고친다. 완료 기록은 Git 이력이다.

## 지금 커밋과 열린 PR

```powershell
git -C YOUMU log -1 --oneline origin/main
git -C YOUMU ls-files -s Dependencies/PhantomCore   # 엔진 gitlink. PhantomCore의 origin/main과 같아야 함
git -C PhantomCore log -1 --oneline origin/main
git -C OsuTaikoConverter log -1 --oneline origin/main
gh pr list -R 4dblackhole/YOUMU
gh pr list -R 4dblackhole/PhantomCore
```

## 한눈에

- 태고형 리듬 게임(Taiko 모드 하나)과 차트 에디터가 동작한다. 채보 형식은 YMM(음악)·YMP(패턴)·YME(효과)다.
- [UI-02](Design/Decisions.md#ui-02-ui-리디자인)의 화면을 모두 구현했다: 타이틀, 곡 선택, 로딩, 플레이, 일시정지, 결과,
  옵션, 플레이 옵션, 차트 에디터.
- osu!taiko `.osu` 가져오기가 동작한다([OsuImport](Features/OsuImport.md)). Songs 폴더에 `.osu`가 있으면
  가져오지 않고도 태고 채보를 곡 선택에서 바로 플레이한다([읽는 규칙](Features/ResourceLoading.md#osu-채보의-곡)).

## 구현된 것

| 영역 | 문서 |
| --- | --- |
| 판정·정확도·노트 규칙(MAX~BAD, POOR, 롤·풍선·뎅뎅·Buzz 틱) | [Rules](Features/Gameplay/Rules.md) |
| 플레이 화면(기어·노트·판정 글자·타이밍 인디케이터·HUD·Highlight) | [Presentation](Features/Gameplay/Presentation.md) |
| 일시정지·되감기·Retry·Retire·재시작 키 | [Pause](Features/Gameplay/Pause.md) |
| 플레이 옵션·로컬 기록 | [PlayOptions](Features/Gameplay/PlayOptions.md) |
| 결과 화면·통계·그래프·기록 DB | [Results](Features/Gameplay/Results.md) |
| 리플레이 저장·일치 검사, 결과 화면에서 재생(이동·속도·제어 표시) | [Replay](Features/Gameplay/Replay.md) |
| 오토플레이(Play options의 Auto, 재생, 결과의 `AUTO PLAY`) | [AutoPlay](Features/Gameplay/AutoPlay.md) |
| 결과 화면에서 리플레이를, Play options에서 오토플레이를 MP4로 만들기(취소, 나갈 때 확인, 알림) | [VideoExport](Features/Gameplay/VideoExport.md) |
| HP 게이지 네 가지(Easy·Normal·Hard·Lunatic)와 Floating | [YMP의 HP](Formats/Ymp.md#hp-게이지) |
| 실패 연출(Failing 상태, 화면 베기, 실패 소리) | [Presentation](Features/Gameplay/Presentation.md#실패-연출) |
| 곡 선택(검색·필터·정렬·컬렉션·미리듣기) | [SongSelect](Features/SongSelect.md) |
| 채보 난이도(곡 선택에 있는 동안 재어 저장, 단위·기준·기준 타법 고르기, 타법별 상세 패널) | [Difficulty](Features/Difficulty.md) |
| 차트 에디터, 새 난이도, osu! 가져오기 | [ChartEditor](Features/ChartEditor.md), [EditorSongSelect](Features/EditorSongSelect.md) |
| 옵션·언어·글꼴·키 설정 | [TextManagement](Features/TextManagement.md) |
| 글자 입력칸(엔진이 그림, 한글·일본어 IME, 키보드 포커스) | [TextManagement](Features/TextManagement.md#언어와-글꼴-추가), 엔진 `Visual2DArchitecture.md` |
| 엔진 공용 컨트롤(스크롤, 드롭다운, 버튼·스위치·탭·슬라이더, 툴팁, 팝업 메뉴, 대화상자)과 Client 스타일 한 곳(`UiTheme`·`UiKit`) | 엔진 `Visual2DArchitecture.md`, [TextManagement](Features/TextManagement.md) |
| 플레이 오디오, 소리 라이브러리 고르기(`Option.ini`, FMOD·PhantomAudio), 어긋남 로그 | [Audio](Features/Gameplay/Audio.md) |
| 스킨·내장 자산·배포 | [Assets](Features/Assets.md) |
| 그림 밉맵, 채보 BG를 그릴 크기로 읽기, 놓인 그림 보관 | [Assets](Features/Assets.md#그림을-읽는-크기) |
| 로그·덤프·장치 끊김 기록 | [CrashDiagnostics](Features/CrashDiagnostics.md) |
| F12 스크린샷과 오른쪽 아래 토스트 | [Screenshots](Features/Screenshots.md) |

## 미구현·보류

기준은 [PLAN-01](Design/Decisions.md#plan-01-제안과-미구현-범위)이다. 작업 지시가 아니다.

- 리플레이 데이터 파일 내보내기([Replay](Features/Gameplay/Replay.md)). 저장 기능이 생기기 전의 플레이는 리플레이가 없다.
- 예전 배치 Songs의 이전 도구.
- 음원·채보 해시 검증.
- PhantomAudio의 ASIO 출력
  ([AUDIO-02](Design/Decisions.md#audio-02-소리-라이브러리와-어긋남-로그)).
- [랭크 콘텐츠 제안](Design/Proposals/RankedContent.md).
- UI의 작은 남은 항목: [UI 리디자인](Design/UI.md)과 [SongSelect](Features/SongSelect.md)의 "미구현" 표시.
- 에디터의 Curves·Find 창은 아직 빌드마다 다시 그리는 방식이다.
- 사용자가 뒤로 미룬 것:
  - 작은 멈칫 줄이기: 결과 화면을 나갈 때의 기록 쓰기 대기(최대 2초), Ctrl+O 옵션 창 여닫기(약 110 ms).

## 알려진 문제

- GTX 1060(Pascal)에서 렌더 속도 x2로 이미지와 글자가 번갈아 나오는 화면을 그리면 GPU가 멈췄다(device hung).
  원인 후보(descriptor heap 전환, 같은 상태의 반복 bind)는 엔진에서 없앴지만 그 GPU에서는 아직 확인하지 않았다.
- 검증 잠금은 주 체크아웃에 옛 폴더 `build/ui02/locks`가 있으면 그쪽을 쓴다([Verification](Contributing/Verification.md)).

## 요청이 들어오는 곳

사용자 요청은 `TODOLIST.txt`(git 무시)와 대화로 들어온다. 사용자가 답하거나 직접 해 볼 것은 저장소 밖의
`확인사항.md` 하나에 모은다([작업 방식](Contributing/Workflow.md#세션-인계)).
