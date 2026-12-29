# Visual2D·Sprite·위젯 사용 가이드

Client가 엔진 Visual2D(Canvas·Sprite·위젯·입력)를 쓰는 법이다. 구조와 내부 계약은 엔진
[Visual2D 구조](../../Dependencies/PhantomCore/Docs/Visual2DArchitecture.md)가 소유한다.

- `Visual2DNode`는 Sprite와 UI가 공유하는 구체 클래스다. 상속으로 종류를 늘리지 않고 시각·충돌·입력·동작 컴포넌트를 붙인다.
- 수학 값은 `Float2/3/4`, `Float4x4`를 쓴다([수학 계약](../../Dependencies/PhantomCore/Docs/Math.md)).
- Win32 키 상수·API를 쓰는 Client는 `Windows.h`를 직접 포함한다(Client PCH 소유, 엔진 헤더의 간접 include에 기대지 않음).
- Update 중 노드 추가·삭제의 방문 시점, 지연 파괴, 콜백 예외 전달은 엔진 문서를 따른다.

## 좌표계와 아홉 앵커

- 기본 Canvas는 `1280x720` 디자인 좌표에서 세로 720 고정이다. 배율은 `viewportHeight / 720`이고 화면비가 넓으면 논리 폭만 는다
  (1440p: `1280x720`, 배율 2. 2560x1080: 약 `1706.67x720`, 배율 1.5).
- 16:9보다 좁으면 16:9 배치 그대로 레터박스, 32:9보다 넓으면 좌우 띠다([공통 규칙](../Design/UI.md#공통-규칙)).
- 원점은 화면 정중앙, `+X` 오른쪽, `+Y` 위쪽이다(1280×720이면 X `[-640,640]`, Y `[-360,360]`).
  Win32 마우스와 `SubmitScreen`의 `screenOrigin`만 좌상단 원점 픽셀이며 엔진 경계에서 변환한다.

`SceneGameClient` 기반 화면은 Scene factory에 주입된 공통 관리자(`ScreenVisual2DManager`)에서 Canvas를 만들고 그림의
`ImageLease`를 받는다.

```cpp
canvasHandle_ = screenVisuals_.CreateOwnedCanvas();
canvas_ = canvasHandle_.Get();
// ImageLease 멤버, canvasHandle_보다 먼저 선언. 실패하면 이유(std::string)가 온다.
auto leased = screenVisuals_.TryLeaseImage(imagePath);
```

- Scene은 `BeginScene`/`EndScene`에서 Canvas 표시 상태를 바꾸고, `Shutdown`에서 InputRouter를 Reset한 뒤
  `canvasHandle_.Reset()`을 부른다. 이동 전용 handle이라 초기화 예외나 Scene 소멸 때도 등록이 풀린다.
- Canvas Update, 창 크기 반영(`SetViewportSize`), `SubmitScreen`은 `SceneGameClient`가 한다. Scene의 `Render`에서 부르지 않는다.
- 그림은 엔진의 이동 전용 `ImageLease`(참조 수를 세는 RAII image handle)로 소유한다. 같은 경로·읽기 크기(2의 거듭제곱
  단계)는 같은 handle이고 참조 수가 0이 되면 놓인다. 놓인 파일 그림의 텍스처는 엔진이 한도 안에서 보관했다가 다시 받을 때
  쓴다([엔진 이미지 캐시](../../Dependencies/PhantomCore/Docs/Visual2DRendererLifecycle.md#이미지-캐시)).
- sprite는 `Get()`의 handle 값만 가지므로, 그림을 그리는 클래스가 `ImageLease`를 값 멤버로 갖고 그 노드보다 오래 둔다.
  - Canvas handle을 가진 클래스: `ImageLease` 멤버를 Canvas handle보다 먼저 선언하고, `Shutdown`에서 Canvas를 놓은 뒤 끝낸다.
  - 소유자의 Canvas에 노드를 만드는 부품(곡 선택 `Parts`, `UiModal`, `OptionsPanel`): 자기 멤버로 갖는다. 소유자는 같은
    `Shutdown` 호출에서 부품을 끝내고 바로 Canvas를 놓는다(그 사이에 그리는 프레임이 없다).
  - 소유자가 Canvas보다 먼저 `Shutdown`하는 하위 view(플레이 화면의 view들, `TitlePlayerView`, `SongListView`): `Shutdown`에서
    끝내지 않고 다음 `Initialize`나 자기 소멸 때 끝낸다.
  - 노드를 지우고 다시 만드는 목록(곡 카드, 즐겨찾기 탭, 기록 줄): 옛 노드를 지운 뒤 다시 받는다. 같은 그림이면 새
    `ImageLease`를 받은 뒤 옛 것이 끝나므로 다시 읽지 않는다. 스킨 그림 하나를 줄마다 쓰면 `SkinImageCache`로 받는다:
    경로가 바뀔 때(스킨 변경)만 다시 받으므로, 스킨과 기본 스킨 모두에서 디코드되지 않는 그림을 줄마다 다시 읽고 로그에
    적지 않는다.
- 스킨 그림은 `LeaseSkinImage`([스킨 대체](Assets.md))로 받는다. 그 밖의 그림은 `TryLeaseImage`로 받는다.
  - 없거나 깨질 수 있는 파일(곡 배경·아트워크)은 돌아온 이유(`std::string`)로 대체 화면을 보이거나 자리를 비운다.
- `ImageLease`와 그림 크기(`GetImageSize`)는 바로 받는다. 픽셀은 엔진의 worker 스레드가 읽고, 그때까지 그 그림은 그려지지 않는다
  ([엔진: 파일 이미지 읽기](../../Dependencies/PhantomCore/Docs/Visual2DPerformanceAndOwnership.md#파일-이미지-읽기)).
  누가 쓰고 있거나 엔진이 보관한 그림은 첫 프레임부터 그려진다.
  - 대부분의 화면은 기다리지 않는다. 배치는 크기로 하고, 그림은 읽히는 대로 나타난다.
  - 그림이 다 있어야 넘어가는 화면(플레이 로딩)과 다음 그림이 읽힌 뒤에만 바꾸는 화면(곡 배경: `ScreenImageRead`)만
    `GetImageStatus`를 묻는다. 읽는 동안에는 `ImageLease`를 쥐고만 있고 sprite에 붙이지 않는다.
  - 읽기 전에 `ImageLease`를 끝내면 그 읽기는 취소된다. 따로 버릴 것은 없다.

Canvas는 렌더링되지 않는 앵커 노드 아홉 개를 소유한다(`Top|Middle|Bottom` × `Left|Center|Right`, 가운데는 `Center`).
앵커에 붙인 노드의 위치는 그 기준점에서 노드 pivot까지의 거리다. 창 크기가 바뀌면 앵커가 새 논리 크기를 따라간다.
예: `Anchor::TopRight`에 붙인 노드의 bounds `{-20, -20, 100, 50}`은 우측 상단에서 안쪽으로 20 띄운다.

전체 화면이 아닌 독립 패널은 최소 논리 크기의 `CanvasScaleMode::Fixed` Canvas로 만들고, `SubmitScreen`과 `MapScreenPointer`에
같은 원점(`Point`)을 준다. 패널 내부 좌표는 열림/닫힘 애니메이션과 무관하게 유지된다.

## Sprite와 동작 컴포넌트

```cpp
auto& sprite = PhantomCore::CreateSprite(
    canvas_->AnchorNode(PhantomCore::Anchor::Center), {-90.0F, -90.0F, 180.0F, 180.0F}, imageHandle, "Character");
// 클릭 가능하게: 상속하지 않고 컴포넌트를 더한다.
sprite.AddComponent<PhantomCore::RectangleCollider2DComponent>();
sprite.AddComponent<PhantomCore::PointerReceiverComponent>(
    [](PhantomCore::Visual2DNode& node, const PhantomCore::PointerEvent& event,
       std::vector<PhantomCore::Action>& actions)
    {
        if (event.Type() == PhantomCore::PointerEventType::Click)
            actions.push_back({node.Id(), PhantomCore::Action::Clicked{}, event.timestampTicks});
    });
```

| 영역 | 컴포넌트 |
| --- | --- |
| 표시 | `SpriteVisualComponent`, `TextVisualComponent` |
| 충돌 | `RectangleCollider2DComponent`, `CircleCollider2DComponent`, `CustomCollider2DComponent`(삼각형·알파 마스크 등 게임 전용 판정) |
| 입력 | `PointerReceiverComponent` |
| 동작 | `ButtonBehaviorComponent`, `ToggleBehaviorComponent` |
| 컨트롤(`Controls/`) | `DropdownComponent`, `PopupListComponent`, `ScrollViewComponent`, `ScrollbarComponent`, `TextFieldComponent` |
| 갱신 | `AnimatorComponent` |

- `AddComponent`/`GetComponent`/`RemoveComponent`로 실행 중에도 바꾼다.
- `TextVisualComponent::SetFont`는 `TextFont`(`TextFontSource::Default|System|File|Memory`)를 받는다. `Memory`의 bytes는
  renderer보다 오래 살아야 한다. 게임의 글꼴 선택은 [문구·언어·글꼴](TextManagement.md#언어와-글꼴-추가)에 있다.

## 위젯 팩토리

- Button·드롭다운도 Node 파생형이 아니다. `CreatePanel`·`CreateButton`·`CreateLabel`·`CreateDropdown` 같은 팩토리가
  컴포넌트 조합을 만들어 `Visual2DNode&`를 돌려준다.
- 노드는 부모가 `unique_ptr`로 소유한다. 오래 보관할 때는 참조 대신 `NodeId`를 두고 `canvas.FindNode(id)`로 다시 찾는다.
- 삭제 직전에 입력 라우터를 `Reset`한다(hover/capture가 사라진 노드를 가리키지 않게).
- 게임 화면은 엔진 드롭다운을 `UiKit`으로 만든다([드롭다운](TextManagement.md#드롭다운)).

## 화면 입력과 히트박스

- `MapScreenPointer(mousePosition, viewportSize, canvas)`로 좌상단 원점 화면 픽셀을 Canvas 논리 좌표로 바꾸고,
  `PointerInput`(위치, 왼쪽 버튼 상태, 휠)을 채워 `inputRouter_.Process(*canvas_, pointer)`에 준다.
- 기본 사각형 충돌체는 노드의 local bounds다. 회전·scale·부모 Transform이 표시와 판정에 똑같이 반영된다.
- 라우터는 포인터가 움직이거나 버튼·휠 입력이 있을 때만 아래의 노드를 찾는다. 멈춘 포인터 아래에서 노드가 움직이거나 바뀌면
  `InvalidateHitTest`로 다시 찾게 한다. 찾을 때마다 화면의 모든 노드를 보므로 Update마다 부르지 않는다.
- 포인터가 머문 시간은 라우터가 잰다. 툴팁이나 머묾 이벤트를 쓰는 화면은 `PointerInput::elapsedSeconds`에 그 Update의 시간을 준다.
  지금은 타이틀, 곡 선택, 결과, 리플레이 막대다. 주지 않는 화면(에디터, 일시정지, 경고 창)에는 툴팁도 머묾 이벤트도 오지 않는다.
- 항목에 머묾을 달려면 `PointerReceiverComponent::SetDwellSeconds(초)`를 부르고 처리기에서 `PointerEventType::Dwell`을 본다. 초는
  `UiTheme.h`의 `ui_dwell`에 이름 있는 상수로 둔다.
- 곡 선택의 창(Play options·난이도 상세·컬렉션·osu! 가져오기·기록 필터)은 컨트롤의 자리나 내용이 바뀔 때마다 자기 `Revision()`을 올린다.
  `MusicSelectView::FollowPanels`는 이 숫자가 달라졌거나(`Presentation/SeenRevisions`) 창이 열린 동안 키·버튼·휠 입력이 있었을 때만
  다시 찾는다. 컨트롤 중에는 자기 노드를 다음 Canvas Update에서 놓는 것이 있어 그다음 Update에도 한 번 더 찾는다.
  입력 말고 다른 까닭으로 창을 바꾸는 코드를 더하면 `Revision()`도 올리고 그 변화를 TestStillPointer(RunMusicSelectViewTests)에 넣는다.
  이 시험은 노드가 바뀌었는데 창이 알리지 않은 Update가 있으면 실패한다.
- 투명 PNG 여백도 히트박스에 든다. 보이는 영역과 클릭 영역이 달라야 하면 `RectangleCollider2DComponent(Rect)`나
  `CustomCollider2DComponent`를 쓴다.

## PNG와 상태별 디자인

이미지는 한 번 등록하고 handle을 시각 컴포넌트에 준다. 크기가 다른 PNG를 맞출 필요가 없다.
같은 texture table과 렌더 상태를 쓰는 Sprite·위젯은 함께 인스턴싱된다.
상태별 그림과 색은 `VisualStyle`(`normalImage`·`hoveredImage`·`pressedImage`·`disabledImage`와 같은 이름의 색)을
`SpriteVisualComponent::SetStyle`에 준다.

- 둥근 사각형: `SpriteVisualComponent::SetCornerRadius(12.0F)`(로컬 Canvas 단위). 단색 panel과 이미지 Sprite 모두 된다.
- 자식이 부모 밖으로 나가는 스크롤 목록은 부모에 `SetClipRect({0, 0, width, height})`를 둔다.
  그리기와 hit-test가 같은 중첩 clip을 상속하므로 밖의 항목은 보이지도 눌리지도 않는다.

## 트리 기반 Z-Order

- 각 부모가 stacking context다. 부모의 시각 요소를 먼저 그리고 자식을 `ZIndex` 오름차순·추가 순서로 그린다.
  hit-test는 그 반대 순서라 가장 앞의 대상이 먼저 받는다.
- 한 자식의 subtree 전체가 다음 형제의 앞이나 뒤에 놓인다. 자식 하나만 다른 부모의 context를 뚫고 나가지 않는다.
- 서로 다른 Canvas는 `SubmitScreen`의 `canvasZOrder` 오름차순(같으면 제출 순서)으로 합성한다.
  뒤쪽 Canvas의 높은 `ZIndex` 자식도 앞쪽 Canvas 위로 넘어오지 않는다.
- 반투명 덮개는 뒤쪽 배경과 글자에 함께 적용된다(paint order대로 기록).
- `SubmitScreen`은 프레임 데이터를 복사한다. 제출 뒤 node를 지워도 그 프레임의 표시는 유지된다.

## 평면과 곡면 표시

- 화면은 `SubmitScreen`, 월드 평면은 `SubmitPlane`이다. 곡면은 Canvas를 렌더 텍스처로 그린 뒤 mesh UV로 샘플링한다.
- 입력은 표현과 분리된다. `PlaneVisual2DSurface`나 `MeshUvVisual2DSurface`가 world ray 충돌점의 UV를 주고
  `WorldSpaceVisual2DCanvas::MapPointer`가 Canvas 좌표로 바꾼다. 같은 입력 라우터와 동작 컴포넌트를 쓴다.
- 가림·해상도·반투명·snapshot 수명은 엔진 문서를 따른다.

## 프레임 처리

관리자가 Canvas를 Update한 뒤 Scene이 입력 라우팅과 `TakeActions()`로 게임 상태를 갱신한다. 화면 Canvas 제출과 D3D12 명령
기록은 엔진이 한다. 월드·곡면·render texture Canvas는 화면 관리자 대상이 아니므로 그 Scene이 pass와 자원 수명을 유지한다.
실제 화면 구성은 `Client/Presentation/OptionsPanel.cpp`와 각 Scene의 View에서 본다.
