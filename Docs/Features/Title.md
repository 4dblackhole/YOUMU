# 첫 화면과 게임 표시 이름

첫 Scene은 `YOUMULogoScene`(타이틀)이다. 메뉴 네 개와 그 위 음악 플레이어가 있다.
설계: [UI-02](../Design/Decisions.md#ui-02-ui-리디자인)([UI 리디자인](../Design/UI.md#타이틀)).

- 제품 표시 이름은 [GameIdentity.h](../../Client/Texts/GameIdentity.h)의 `GameName`이다
  ([바꾸는 법](TextManagement.md#게임-이름과-버전-변경)).
- 주파수 시각화와 음량 조절은 없다. 옵션 패널의 Music volume이 플레이어에도 적용된다.

## 화면과 배치

- `Visual2DCanvas` 1280×720 `FixedHeight`, clear color AliceBlue(`#F0F8FF`). 배치 상수는 `LogoStyle.h`와
  `TitlePlayerView.cpp`가 원본이다.
- 16:9~32:9는 논리 폭만 늘고 메뉴와 플레이어는 가운데다. 16:9보다 좁으면 16:9 배치 전체를 같은 비율로 줄이고 위아래에
  `#04070D` 띠, 32:9보다 넓으면 좌우에 띠를 둔다.
- 배경은 스킨의 `[Logo] Background`(파일을 읽지 못하면 단색 하늘색)이고 그 위로 깃털(`Sky.Feather`)이 떨어진다.
- 메뉴 항목은 화면(보드) 가운데에 선다. 고른 항목은 거기서 12 오른쪽으로 밀리고, 코발트 막대(`Menu.ButtonSelected`)에
  깃털 커서(`SelectionCursor`)가 들어온다. 나머지는 `Menu.Button`.
  스킨 규칙은 [skin.ini](Assets.md#skinini와-씬별-이미지).

## 음악 플레이어

게임 곡 선택과 같은 곡 목록·선택 상태·미리듣기를 쓰고 타이틀의 현재 곡이 곧 곡 선택의 선택 곡이다
([곡 선택](SongSelect.md#미리듣기와-타이틀-플레이어)).

- 앨범 아트: 그 곡에서 선택된(없으면 첫) 패턴의 BG를 정사각으로 가운데 잘라 채운다. BG가 없거나 못 읽으면 빈 상자.
  상자가 덮는 화면 픽셀만큼 읽고, 창이 커져 더 큰 단계가 필요할 때만 다시 읽는다([그림을 읽는 크기](Assets.md#그림을-읽는-크기)).
- 아티스트와 곡명 한 줄씩(표기는 곡 선택과 같음).
- 지난 시간 · 진행 막대 · 길이(`m:ss`, 음원이 열리기 전 `-:--`). 막대를 누르면 끌기가 시작돼 표시만 따라가고
  (막대 밖으로 끌어도) 놓은 자리로 이동한다. 길이를 모르면 이동하지 않는다.
- 버튼: 재생/일시정지, 정지(멈추고 처음으로. 일시정지는 위치 유지), 다음 곡.
- 재생 목록은 게임 곡 선택의 현재 표시 목록(검색·필터·정렬·폴더 반영)이고 양 끝에서 반대쪽으로 이어진다.
- 게임을 켜고 타이틀에 처음 곡이 생기면 그 목록에서 임의의 곡을 골라 바로 재생한다. 곡이 끝나면 다음 곡으로 넘어간다.
- 배경소리가 없는 곡은 건너뛴다. 들을 곡이 하나도 없으면 곡을 바꾸지 않는다.
- 음원을 못 연 곡은 멈춘 채 두고 다음 곡으로 넘기지 않는다(재생 버튼이나 다음 곡으로 다시 시도).
- 표시 목록이 비면 아트는 빈 상자, 글자는 비우고 버튼·막대·플레이어 키를 끈다. 다른 곡으로 대신 채우지 않는다.

## 타이틀 메뉴 조작

| 메뉴·입력 | 동작 |
| --- | --- |
| `Game Start` | 게임 곡 선택으로 |
| `Editor` | [에디터 곡 선택](EditorSongSelect.md)으로 |
| `Option`, `Ctrl+O` | 왼쪽 옵션 패널 열고 닫기(0.2초 슬라이드, [옵션 패널](TextManagement.md#옵션-패널)) |
| `Exit` | 정상 종료(`SceneManager::Quit`) |
| 마우스 이동 | hover한 버튼이 고른 항목. 새 mouse event가 있을 때만 반영(멈춘 마우스가 키보드 선택을 빼앗지 않음) |
| 왼쪽 클릭, `Enter` | 버튼 실행(`Space`는 메뉴를 실행하지 않음) |
| `↑`/`↓`, `W`/`S` | 선택 이동 |
| `Space` | 재생/일시정지 |
| `→` | 다음 곡 |
| `←` | 3초 넘게 들었으면 그 곡을 처음부터, 아니면 이전 곡(버튼 없음) |
| `F7` | 모든 Scene 위 성능 띠 토글 |
| `F12` | 스크린샷([Screenshots](Screenshots.md), 모든 Scene) |

- 곡이 없으면 플레이어 키는 아무 일도 하지 않는다.
- 옵션 패널이 열려 있으면 메뉴와 플레이어의 키·클릭은 아무 일도 하지 않고, 패널 밖을 누르면 패널만 닫힌다
  ([열린 동안의 뒤 화면](TextManagement.md#열린-동안의-뒤-화면)).
- 플레이어 버튼의 툴팁은 이름과 단축키(재생/일시정지 `Space`, 다음 곡 `→`)다.
- 성능 띠: 화면 오른쪽 아래에 `FPS 144 | UPS 1000`. 첫 측정 전 숫자는 `—`. Debug 빌드만 1초 동안의 프레임당 평균·최대
  draw 수(`Draws 87 peak 120`)를 덧붙인다.

## 소스

- `Client/GameScene/YOUMULogoScene/Submodules`: `LogoView`, `LogoLayout`, `LogoInput`, 플레이어 `TitlePlayerView`.
  View는 메뉴 선택과 플레이어 의도(`TitlePlayerRequest`)를 돌려주고 Scene이 화면 전환과 `SongLibrary` 호출로 잇는다.
- 공유 곡 목록·재생: `Client/GameFlow/SongLibrary`, `MusicPlayerState`, `SongPreviewController`.
- 성능 띠: `Client/Presentation/PerformanceBand`.
- 검증: `RunTitlePlayerTests`, `RunSkinTests`.
