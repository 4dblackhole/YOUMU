# 스크린샷

F12로 지금 화면을 PNG로 저장하고, 오른쪽 아래 알림(토스트)으로 결과를 알린다. 결정은
[UI-02](../Design/Decisions.md#ui-02-ui-리디자인)의 "F12 스크린샷"이다.

## 찍기

- 모든 화면(플레이 중 포함)에서 F12를 누르면 그다음에 그리는 프레임을 저장한다. 키 반복은 새로 찍지 않는다.
  그 프레임이 그려지기 전에 여러 번 누르면 한 장이다.
- 그 프레임은 화면 그대로다(F7 띠·볼륨 막대 포함). 스크린샷 토스트만 그 한 프레임 동안 숨긴다.
- 저장은 엔진 `RenderContext::SaveImageFile`이 한다. 렌더 루프는 복사 명령만 기록하고 PNG 인코딩은 엔진의 쓰기 스레드가 하므로
  플레이 중에 눌러도 입력 시각이 거의 밀리지 않는다(엔진 [ImageReadback](../../Dependencies/PhantomCore/Docs/ImageReadback.md)).
- 그리지 못한 프레임(창 크기 변경, 장치 손실)은 다음 프레임으로 한 번 더 찍는다. 두 번째도 못 그리면 실패 토스트다.

## 파일

| 항목 | 값 |
| --- | --- |
| 폴더 | `<게임>/Data/Screenshots`(`GameScreenshotDirectory`). 첫 저장 때 만든다 |
| 이름 | `YOUMU_YYYY-MM-DD_HH-MM-SS.png`(로컬 시각). 이름이 이미 있거나 저장 중이면 `_2`, `_3`, … |
| 형식 | PNG 24비트(알파 없음), 창의 백버퍼 크기 |
| 덮어쓰기 | 하지 않는다. 같은 폴더의 임시 파일에 다 쓴 뒤 이름을 바꾼다 |
| 동시에 저장 중 | 엔진 한도 `MaxPendingFrameImageFiles`([ImageReadback](../../Dependencies/PhantomCore/Docs/ImageReadback.md#프레임을-png-파일로-저장)). 넘게 누르면 찍지 않고 노란 토스트 |

- 게임은 저장한 스크린샷을 지우거나 개수를 제한하지 않는다(사용자 데이터). 숨은 시험 경로 `--stress-screenshots`만 그 실행이 저장한 파일을 지운다.
- 이름은 저장을 요청할 때 고른다. 그 뒤 쓰기가 끝나기 전에 다른 프로그램이 같은 이름의 파일을 만들면 덮어쓰지 않고 실패 토스트(코드 `0x800700B7`)를 띄운다. 다시 찍지는 않는다.
- 저장마다 게임 로그에 한 줄을 남긴다(저장한 이름, 실패한 단계와 HRESULT). 건너뜀은 남기지 않는다(토스트가 알림).

## 토스트

`Presentation/ToastStack`이 모든 화면 위 자기 Canvas(1280×720, 순서 1002)에 그린다.

| 항목 | 값 |
| --- | --- |
| 자리 | 오른쪽 16, 아래 40(F7 띠 위). 볼륨 막대가 보이는 동안은 막대 위로 올라간다 |
| 모양 | 320×64, 모서리 6. `NoticePlate` 판, 왼쪽 4 띠, 스킨 `Common` 아이콘, 제목 14(800), 본문 12(500, 두 줄까지) |
| 색 | 성공: `Brand` 띠·`Icons.check`. 건너뜀: `Sun` 띠·`Icons.alert`. 실패: `Danger` 띠·`Icons.alert` |
| 등장 | 0.35초 동안 오른쪽 밖에서 제자리로 미끄러지며 나타남(ease-out cubic) |
| 머묾 | 4초. 포인터가 위에 있는 동안 멈춤 |
| 퇴장 | 0.4초 동안 제자리에서 사라짐 |
| 쌓임 | 새 것이 맨 아래, 앞의 것은 한 칸(72) 위로. 자리를 옮길 때 0.25초에 약 95%(ease-out) |
| 개수 | 최대 5개(`MaxShown`). 넘으면 가장 오래된 것부터 퇴장. 퇴장 중인 것도 칸을 지키므로 칸은 6개(`MaxSlots`)까지이고, 넘으면 가장 오래된 퇴장 중 토스트를 바로 뺀다(볼륨 막대 위로 올라가도 720 화면 안) |

- 제목은 영어 캡션, 본문은 고른 언어의 설명 문구다(`[Screenshot]`). 성공 본문은 파일 이름, 쓰기 실패 본문은 HRESULT다.
- 실패 종류: 디스크 가득 참(`0x80070070`, `0x80070027`, `0x80030070`), 권한 없음(`0x80070005`), 화면을 읽지 못함(두 프레임 연속 취소),
  그 밖의 쓰기 오류(코드 표시).
- 클릭하면 `Data/Screenshots`를 탐색기로 열고 그 토스트를 퇴장시킨다. 실패·건너뜀 토스트도 같다. 폴더가 없으면 가장
  가까운 있는 상위 폴더를 연다. 탐색기는 별도 스레드에서 열고(`ExplorerFolderOpener`) 실패는 로그에만 남긴다.
- 포인터가 토스트 위에 있거나 토스트를 누른 채인 동안 그 밑 화면은 포인터를 받지 않는다(엔진
  `SceneGameClient::ClaimsPointer`). 캡처 때문에 숨긴 프레임에서도 같다. 화면에서 시작한 끌기는 토스트 위로 지나가도 화면의 것이다.

## 소스

- `Client/Screenshots`: `ScreenshotCapture`(요청·다시 찍기·결과), `ScreenshotNaming`(이름), `ScreenshotNotice`(결과 → 토스트 문구).
- `Client/Presentation`: `ToastStack`(토스트 화면), `ToastMotion`(시간 계산).
- `Client/App`: `FolderOpener`(`IFolderOpener`, `ExplorerFolderOpener`), `YOUMUGame`(F12, 포인터 선점, 렌더 훅).
- 검증: 로직 `TestScreenshotNames`·`TestScreenshotNotices`·`TestToastMotion`, `RunMusicSelectViewTests`의 `TestCornerToasts`,
  스트레스 `--stress=cycle --stress-screenshots`, 엔진 `--image-files`·`--pointer-claim`.
