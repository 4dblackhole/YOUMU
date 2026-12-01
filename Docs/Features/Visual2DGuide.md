# Visual2D·Sprite·위젯 사용 가이드

`Visual2DNode`는 Sprite와 UI가 공유하는 구체 클래스다. 상속으로 Button 종류를
늘리지 않고, 필요한 시각·충돌·입력·동작 컴포넌트를 붙여 기능을 구성한다.
클라이언트는 엔진 공개 헤더 `PhantomCore.h`만 포함한다. 엔진 타입은 `PhantomCore`에
있으므로 헤더에서 `PhantomCore::`를 명시한다. 구현 파일은 include 뒤에
`using namespace PhantomCore;`를 둘 수 있다.
수학 값과 행렬은 `Float2/3/4`, `Float4x4`를 사용한다. 좌표·행렬 연산은
엔진 [수학 계약](../../Dependencies/PhantomCore/Docs/Math.md)을 따른다.
Win32 키 상수·API를 쓰는 Client는 `Windows.h`를 직접 포함한다. Client PCH가 이 의존을 소유하며
엔진 공개 헤더의 간접 include에 기대지 않는다.

Update 중 추가·삭제의 방문 시점과 지연 파괴, 사용자 충돌 콜백의 예외 전달은
엔진 [Visual2D 트리 계약](../../Dependencies/PhantomCore/Docs/Visual2DArchitecture.md#update-중-트리-변경과-콜백-오류)을 따릅니다.

## 좌표계와 아홉 앵커

기본 Canvas는 `1280x720` 디자인 좌표에서 세로 720을 고정한다. 실제 픽셀 배율은
`viewportHeight / 720`이며, 화면비가 넓어지면 논리 폭만 늘어난다. 따라서 1440p
화면의 논리 크기는 `1280x720`, 배율은 2이고, 2560x1080 화면의 논리 크기는
약 `1706.67x720`, 배율은 1.5다.
확정 리디자인([UI-02](../Design/Decisions.md#ui-02-ui-리디자인))은 16:9보다 좁은 화면을 16:9 배치 그대로 레터박스로, 32:9보다 넓은
화면을 좌우 띠로 표시한다([공통 규칙](../Design/UI.md#공통-규칙)). 현재 결과 화면만 이렇게 동작한다.

Canvas 논리 원점은 화면 정중앙이며 `+X`는 오른쪽, `+Y`는 위쪽이다. 따라서
1280×720 Canvas의 범위는 X `[-640,640]`, Y `[-360,360]`이다. Win32 마우스와
`SubmitScreen`의 `screenOrigin`만 좌상단 원점 픽셀을 사용하고 엔진 경계에서
Canvas 좌표로 변환한다.

`SceneGameClient` 기반 화면에서는 Client의 공통 관리자를 Scene factory에 주입하고
Canvas와 이미지를 그 관리자에 등록한다.

```cpp
canvasHandle_ = screenVisuals_.CreateOwnedCanvas();
canvas_ = canvasHandle_.Get();
const auto image = screenVisuals_.RegisterImage(imagePath);
```

Scene은 `BeginScene`/`EndScene`에서 Canvas 표시 상태를 바꾸고 `Shutdown`에서
InputRouter를 Reset한 뒤 `canvasHandle_.Reset()`을 호출한다. 초기화 예외나 Scene
소멸 시에도 이동 전용 handle이 Canvas 등록을 자동 해제한다. Canvas Update, 창 크기 반영,
`SubmitScreen`은 `SceneGameClient`가 자동으로 수행하므로 Scene의 `Render`에서는
호출하지 않는다. 이미지 경로는 정규화 후 대소문자 구분 없이 Client 수명 동안 한 번 등록되며 실제 GPU 자원은
엔진 Visual2D backend 캐시가 소유한다. 내장 스킨처럼 반드시 있는 파일은 `RegisterImage`(실패하면 예외), 곡 배경·
아트워크처럼 없거나 깨질 수 있는 파일은 `TryRegisterImage`를 쓰고 돌아온 이유(`std::string`)에 따라 대체 화면을 보인다.

Canvas는 렌더링되지 않는 앵커 노드 아홉 개를 항상 소유한다.

```text
TopLeft       TopCenter       TopRight
MiddleLeft    Center          MiddleRight
BottomLeft    BottomCenter    BottomRight
```

앵커에 연결한 노드의 `SetPosition`은 해당 기준점에서 노드의 pivot까지의 거리다.
예를 들어 중앙에 `100x60` Sprite를 배치하면 `(0,0)`이 Sprite 중앙을 화면 중앙에
맞춘다. 우측 상단에서 안쪽으로 20만큼 띄우려면 다음과 같이 만든다.

```cpp
auto& badge = canvas_->CreateNode(
    PhantomCore::Anchor::TopRight,
    "Badge");
badge.SetBounds({-20.0F, -20.0F, 100.0F, 50.0F});
badge.AddComponent<PhantomCore::SpriteVisualComponent>();
```

창 크기가 바뀔 때마다 `SetViewportSize`를 호출한다. 앵커 Transform이 새 논리 폭과
높이에 맞춰 갱신되므로 각 모서리·변 중앙·화면 중앙 기준 배치가 유지된다.

Canvas가 반드시 전체 화면일 필요는 없다. 독립 패널은 필요한 최소 논리 크기로
`Fixed` Canvas를 만들고, 화면 배치는 `SubmitScreen`과 `MapScreenPointer`에 같은
원점을 전달한다. 이 경우 패널 내부 노드 좌표는 열림/닫힘 애니메이션과 무관하게
유지된다.

```cpp
PhantomCore::Visual2DCanvas panelCanvas(
    {480.0F, 340.0F},
    PhantomCore::CanvasScaleMode::Fixed);
PhantomCore::Point panelOrigin{panelX, panelY};

context.visual2DRendering->SubmitScreen(
    panelCanvas, context, panelOrigin, 1);
const auto localPointer = PhantomCore::MapScreenPointer(
    mousePosition, viewportSize, panelCanvas, panelOrigin);
```

## Sprite와 동작 컴포넌트

아무 동작이 없는 Sprite는 시각 컴포넌트 하나만 가진다.

```cpp
auto& sprite = PhantomCore::CreateSprite(
    canvas_->AnchorNode(PhantomCore::Anchor::Center),
    {-90.0F, -90.0F, 180.0F, 180.0F},
    imageHandle,
    "Character");

sprite.Transform().SetRotationRollPitchYaw(0.1F, 0.25F, 0.0F);
sprite.Transform().SetScale(1.0F, 1.0F, 1.0F);
```

같은 Sprite를 클릭 가능하게 만들려면 상속하지 않고 컴포넌트를 추가한다.

```cpp
sprite.AddComponent<PhantomCore::RectangleCollider2DComponent>();
sprite.AddComponent<PhantomCore::PointerReceiverComponent>(
    [](PhantomCore::Visual2DNode& node,
       const PhantomCore::PointerEvent& event,
       std::vector<PhantomCore::Action>& actions)
    {
        if (event.Type() == PhantomCore::PointerEventType::Click)
        {
            actions.push_back({node.Id(), PhantomCore::Action::Clicked{}, event.timestampTicks});
        }
    });
```

제공 컴포넌트는 다음과 같다.

| 영역 | 컴포넌트 |
| --- | --- |
| 표시 | `SpriteVisualComponent`, `TextVisualComponent` |
| 충돌 | `RectangleCollider2DComponent`, `CircleCollider2DComponent`, `CustomCollider2DComponent` |
| 입력 | `PointerReceiverComponent` |
| 동작 | `ButtonBehaviorComponent`, `ToggleBehaviorComponent`, `SliderBehaviorComponent`, `CycleSelectorBehaviorComponent`, `ComboBoxBehaviorComponent` |
| 갱신 | `AnimatorComponent` |

컴포넌트는 `AddComponent`, `GetComponent`, `RemoveComponent`로 실행 중에도 교체할
수 있다. `CustomCollider2DComponent`에는 삼각형, 알파 마스크 같은 게임 전용
판정 전략을 전달할 수 있다.

`TextVisualComponent::SetFont`와 `ComboBoxBehaviorComponent::SetFont`에는
backend-neutral `TextFont`를 전달합니다. `Default`는 renderer 기본 글꼴,
`System`은 설치된 글꼴 family, `File`은 실행 파일 기준 글꼴 경로, `Memory`는 빌린 글꼴 파일 bytes(`bytes`,
renderer보다 오래 살아야 함)를 뜻합니다.
게임의 언어별 선택은 `Client/Texts/TextCatalog.*`에서 관리합니다.

```cpp
text.SetFont({PhantomCore::TextFontSource::System, L"Segoe UI"});
combo.SetFont({PhantomCore::TextFontSource::File,
               L"assets/fonts/MyFont-Regular.ttf"});
```

## 위젯 팩토리

Button이나 ComboBox도 별도 Node 파생형이 아니다. 팩토리는 자주 쓰는 컴포넌트
조합을 만든 뒤 일반 `Visual2DNode&`를 반환한다.

```cpp
auto& panel = PhantomCore::CreatePanel(
    canvas_->AnchorNode(PhantomCore::Anchor::MiddleLeft),
    {0.0F, -170.0F, 480.0F, 340.0F});

auto& apply = PhantomCore::CreateButton(
    panel,
    {16.0F, 236.0F, 200.0F, 40.0F},
    L"APPLY");
const PhantomCore::NodeId applyId = apply.Id();

auto& device = PhantomCore::CreateComboBox(
    panel,
    {16.0F, 170.0F, 448.0F, 38.0F},
    {L"Driver 0", L"Driver 1"});
auto* combo = device.GetComponent<
    PhantomCore::ComboBoxBehaviorComponent>();
combo->SetItemHeight(36.0F);
combo->SetMaxVisibleItems(4);
```

노드는 부모가 `unique_ptr`로 소유한다. 장기간 보관할 때는 참조 대신 `NodeId`를
보관하고 `canvas.FindNode(id)`로 다시 찾는다. 삭제 직전에는 입력 라우터를
`Reset`하여 hover/capture 대상이 소멸한 노드를 가리키지 않도록 한다.

## 화면 입력과 히트박스

좌상단 원점 화면 픽셀을 중앙 원점 Y-up Canvas 논리 좌표로 바꾼 후 입력
라우터에 전달한다.

```cpp
const auto point = PhantomCore::MapScreenPointer(
    mousePosition,
    viewportSize,
    *canvas_);

PhantomCore::PointerInput pointer{};
pointer.available = point.has_value();
pointer.position = point.value_or(PhantomCore::Point{});
pointer.leftButtonDown = input.IsMouseButtonDown(
    PhantomCore::MouseButton::Left);
pointer.leftButtonPressed = input.WasMouseButtonPressed(
    PhantomCore::MouseButton::Left);
pointer.leftButtonReleased = input.WasMouseButtonReleased(
    PhantomCore::MouseButton::Left);
pointer.wheelDelta = input.MouseWheelDelta();
inputRouter_.Process(*canvas_, pointer);
```

기본 사각형 충돌체는 노드의 local bounds를 사용한다. 라우터는 Canvas ray를
노드의 역 World Transform으로 변환하므로 XYZ 회전, scale, 부모 Transform이
표시와 판정에 똑같이 반영된다. ComboBox popup은 포커스가 다른 곳으로 이동해도
자동으로 닫히지 않으며, 다시 field를 누르거나 항목을 선택할 때 닫힌다.
게임 화면은 이 엔진 ComboBox 대신 Client의 공용 드롭다운(`UiDropdown`, [드롭다운](TextManagement.md#드롭다운))을 쓴다.

## PNG와 상태별 디자인

이미지는 렌더러에서 한 번 로드하고 opaque handle을 시각 컴포넌트에 지정한다.
서로 크기가 다른 PNG도 각각 독립 `Texture2D`로 올라가며, 같은 SRV descriptor
table에서 texture index로 선택되므로 크기를 강제로 맞출 필요가 없다.

```cpp
const auto normal = services.visual2DRendering.LoadImageFile(
    RuntimeAssetPath(L"Images\\ButtonNormal.png"));
const auto hover = services.visual2DRendering.LoadImageFile(
    RuntimeAssetPath(L"Images\\ButtonHover.png"));

PhantomCore::VisualStyle style{};
style.normalImage = normal;
style.hoveredImage = hover;
style.pressedImage = hover;
style.disabledImage = normal;
style.normal = style.hovered = style.pressed =
    {1.0F, 1.0F, 1.0F, 1.0F};

apply.GetComponent<PhantomCore::SpriteVisualComponent>()->SetStyle(style);
```

같은 texture table과 렌더 상태를 쓰는 Sprite/위젯은 함께 인스턴싱된다. 투명 PNG
여백은 히트박스에 포함되므로, 보이는 영역과 클릭 영역이 달라야 할 때는
`RectangleCollider2DComponent(Rect)`로 별도 local bounds를 지정하거나
`CustomCollider2DComponent`를 사용한다.

둥근 사각형은 Sprite component에 로컬 Canvas 단위 반지름을 지정한다. 단색 panel과
이미지 Sprite가 같은 API를 사용하며 Transform, Z-order와 인스턴싱은 유지된다.

```cpp
auto& visual = *panel.GetComponent<
    PhantomCore::SpriteVisualComponent>();
visual.SetCornerRadius(12.0F);
```

스크롤 목록처럼 자식이 부모 밖으로 나가면 부모 node에 로컬 clip rect를 둔다.
그리기 packet과 hit-test가 같은 중첩 clip을 상속하므로 화면 밖 항목은 보이지도,
클릭되지도 않는다.

```cpp
viewport.SetClipRect({
    0.0F, 0.0F,
    viewport.NodeSize().width,
    viewport.NodeSize().height});
```

## 트리 기반 Z-Order

각 부모가 stacking context다. 부모의 시각 요소를 먼저 그리고, 자식을
`ZIndex` 오름차순·추가 순서대로 재귀 렌더링한다. hit-test는 이 순서를 뒤집어
실행하므로 가장 앞에 보이는 대상이 먼저 클릭된다. 한 자식의 전체 subtree가
그 다음 형제보다 앞이나 뒤에 놓이며, 자식 하나만 다른 부모의 stacking
context를 뚫고 나가지 않는다.

서로 다른 Canvas는 `SubmitScreen`의 `canvasZOrder` 오름차순으로 합성하며
같은 Z에서는 제출 순서를 유지한다. 각 트리의 사각형·이미지·글자는 paint order대로
기록하므로 반투명 덮개가 뒤쪽 배경과 글자에 함께 적용된다. 연속된 같은 종류만
배치하며 이미지 페이지가 바뀌면 배치를 닫는다.

EndFrame은 월드, 화면 Canvas, 직접 제출한 Text 순서로 기록한다. 화면 요소는
기존 depth band로 월드 깊이를 검사하고 깊이 쓰기를 끈다. 월드 검사에 쓰는 Z만
최대 31로 제한한다. 따라서 뒤쪽 Canvas의 높은 `ZIndex` 자식도 앞쪽 Canvas 위로
넘어오지 않는다. `SubmitScreen`이 복사한 프레임 데이터는 제출 뒤 node를 제거해도
그 프레임의 표시를 유지한다.

```cpp
context.visual2DRendering->SubmitScreen(optionsCanvas, context, {}, 0);
context.visual2DRendering->SubmitScreen(audioCanvas, context, {}, 1); // 전체가 더 앞
```

## 평면과 곡면 표시

화면은 `SubmitScreen`, 평면은 `SubmitPlane`을 쓴다. 평면은 Canvas 논리 크기의 내부
타깃에 사각형·이미지·글자를 트리 순서로 합성하고 한 장의 패널로 제출한다.
자식 Z를 외부 가림 층으로 사용하지 않고 3D 물체는 패널 평면 기준으로 가린다.
해상도·반투명·snapshot 수명은 엔진 [월드 평면 계약](../../Dependencies/PhantomCore/Docs/Visual2DArchitecture.md#월드-평면-canvas)을 따른다.
곡면에서는 Canvas를 RGBA8
렌더 텍스처로 먼저 그린 뒤 그 텍스처를 mesh UV로 샘플링한다. Sprite, 사각형,
회전 Transform, 글자가 모두 같은 off-screen 결과에 포함된다.

입력은 표현 방식과 분리되어 있다. `PlaneVisual2DSurface` 또는
`MeshUvVisual2DSurface`가 world ray 충돌점의 UV를 반환하고,
`WorldSpaceVisual2DCanvas::MapPointer`가 이를 Canvas 좌표로 바꾼다. 따라서
회전된 평면과 UV가 있는 곡면에서도 같은 입력 라우터와 동작 컴포넌트를 쓴다.
메시 Surface는 생성 시 로컬 공간 BVH를 한 번 만들며, 포인터 ray마다 모든
삼각형을 선형 검사하지 않는다. BVH는 임의의 곡면 삼각형 메시를 다루므로 평면에
한정되는 QuadTree보다 이 경로에 적합하고, Raycast 중 추가 할당도 하지 않는다.

## 프레임 처리

관리자가 Canvas를 Update한 뒤 Scene은 입력 라우팅과 `TakeActions()`로 게임 상태를
갱신한다. 화면 Canvas 제출과 실제 D3D12 명령 기록은 엔진이 수행한다.
월드·곡면·render texture Canvas는 화면 관리자 대상이 아니므로 해당 Scene이
명시적인 pass와 자원 수명을 유지한다.

실제 화면 구성은 `Client/Presentation/OptionsPanel.cpp`와 각 게임 Scene의 View에서 확인한다.
