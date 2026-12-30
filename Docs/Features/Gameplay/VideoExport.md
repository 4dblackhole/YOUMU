# MP4 내보내기

결과 화면의 `Export MP4`는 그 플레이의 리플레이를, Play options의 `Export Auto MP4`는 고른 채보의 오토플레이를 MP4로 만든다. 화면을 녹화하지 않고, 1/60초마다 그 시각의 화면을 새로 그리고
소리를 따로 섞는다. 결정: [DATA-01.17](../../Design/Decisions.md#data-01-결과와-기록).

## 쓰는 법

| | `Export MP4` | `Export Auto MP4` |
| --- | --- | --- |
| 자리 | 결과 화면, Replay 왼쪽 | [Play options](PlayOptions.md#플레이-옵션-패널)의 Auto 카드, 스위치 왼쪽 |
| 만드는 것 | 그 결과의 리플레이 | 고른 채보의 [오토플레이](AutoPlay.md). 패널에 지금 보이는 옵션으로 치고, Auto 스위치는 꺼져 있어도 된다 |
| 꺼지는 때 | 리플레이가 없는 결과, 오토플레이의 결과(Replay와 같은 조건) | 고른 채보가 없거나 그 모드가 스스로 칠 수 없을 때 |
| 묻는 때 | Back(Esc·Enter)·Retry·Replay | Back·GO·기록 열기·에디터(Edit, New difficulty) |

- 만드는 동안 버튼 자리에 진행률·막대·취소(✕)를 보인다. 화면은 그대로 쓸 수 있고 음악도 이어진다. 곡 선택에서는 패널을 닫거나 다른 곡을
  골라도 계속 만든다. 화면마다 한 번에 하나다.
- 만드는 중에 화면을 떠나려 하면 먼저 묻는다: Stay(Esc) / Leave(Enter). Leave는 만들던 파일을 지우고 고른 곳으로 간다.
  창을 닫으면 묻지 않고 취소한다.
- 끝나면 오른쪽 아래 토스트로 알린다. 누르면 폴더를 연다. 실패하면 이유를 보인다(디스크, 권한, 인코더 없음, 받지 않는 창 크기,
  [일치 검사](Replay.md#일치-검사)의 이유).
- 파일: `<게임>/Data/Videos/<곡명> - <난이도> YYYY-MM-DD_HH-MM-SS.mp4`(로컬 시각). 이름이 있으면 `_2`, `_3`, …. 파일 이름에 쓸 수 없는
  글자는 `_`로 바꾸고 곡명과 난이도는 각각 80자까지다. 게임은 만든 영상을 지우지 않는다.

## 영상

| 항목 | 값 |
| --- | --- |
| 순서 | 결과 화면 0.8초(48장) → 플레이로 겹침 0.1초(6장) → 플레이. 플레이의 시계는 겹침과 함께 시작한다. 실패한 플레이는 끝에 실패 연출 1.8초와 그 소리가 붙는다(FAIL-01.8) |
| 크기 | 버튼을 누른 순간의 게임 창 크기. 홀수 변은 1 작다 |
| 프레임 | 60fps |
| 형식 | H.264(1920×1080에서 16 Mbps, 픽셀 수에 비례, 최소 4 Mbps), AAC 스테레오 192 kbps, 48 kHz |

- 결과 화면은 아래 띠(버튼)를 뺀 모습이다(`ResultViewContext::showsActions`).
- 플레이는 [재생](Replay.md#재생)과 같은 단계·HP·오프셋으로 돈다. 되감아 취소한 연주와 멈춘 시간은 없다. 조작 막대와 `REPLAY` 표시 대신
  플레이의 진행바를 보인다.
- 오토플레이는 기록과 리플레이를 저장하지 않고 옵션도 바꾸지 않는다. 영상의 결과 화면에는 `AUTO PLAY`가 있다.
- Accelerate로 친 플레이는 그 속도로 나온다. 음높이 유지 옵션도 같다.
- 음악과 효과음의 비율은 지금 설정이고 Master는 100%다. Master는 스피커의 크기일 뿐이기 때문이다.
- 결과 화면만 보이는 동안은 소리가 없다. 히트사운드는 기록된 시각에 예약되어 샘플 단위로 맞는다.
- 음악 파일을 읽지 못하면 만들지 않는다(음악이 원래 없는 곡은 만든다).

## 구조

| 소유자 | 책임 |
| --- | --- |
| `ResultScene`, `MusicSelectScene` | 버튼·취소, 무엇을 만들지와 무엇이 화면을 떠나는지 |
| `VideoExport/ScreenExport` | 화면 하나의 내보내기 하나: 수명, 끝났을 때의 토스트, 나갈 때의 질문 |
| `VideoExport/ExportedPlay` | 영상의 플레이를 작업 스레드에서 연다: 기록된 플레이(`RecordedPlay`), 모드가 치는 플레이(`AutoPlayed`) |
| `Presentation/ExportProgressView` | 버튼 자리의 진행률·막대·✕ |
| `VideoExport/ReplayExport` | 플레이 열기 → 준비 → 프레임마다 그리기·섞기 → 파일 완료. `Update`마다 5 ms까지만 일한다 |
| `VideoExport/OffscreenReplay` | 창과 스피커에 나오지 않는 결과 화면과 플레이. 플레이 Scene과 같은 `GameplaySessionController`·`GameplayPresenter`를 자기 시계로 돌린다 |
| `VideoExport/ExportPlan`, `VideoNaming`, `ExportNotice` | 프레임 순서와 진행률, 파일 이름, 토스트 문구 |
| `RhythmTestScene/Submodules/PlayPresentation` | 플레이 화면을 준비하고 보이는 단계(플레이 Scene과 내보내기가 함께 씀) |
| 엔진 | 창 밖에 그리기, 소리를 파일용으로 섞기, MP4 쓰기([VideoExport](../../../Dependencies/PhantomCore/Docs/VideoExport.md)) |

- 시계는 섞은 소리의 길이다. 한 프레임의 소리를 10블록으로 섞고 블록마다 `Update`를 한 번 돌린다. PC가 느려도 영상은 같고 만드는 시간만 는다.
- 화면은 창의 것과 다른 `ScreenVisual2DManager`에 있고 이미지는 함께 쓴다.
- 그림은 엔진이 GPU에서 받아 온 버퍼를 그대로 읽는다(`FrameImage`). 파일에 쓴 그림을 놓으면 엔진이 그 버퍼를 다음 프레임에 다시 쓴다.
  파일 쓰기가 밀리면(`TakesFrame`이 false) 그리지 않고 기다리므로 버퍼 수는 늘지 않는다. 결과 화면의 그림만 끝까지 쥔다.
  끝나거나 취소하면 버퍼가 남지 않는다.
- 음악은 옵션과 상관없이 한꺼번에 푼다. 영상이 실제 시간보다 빨리 가서 더블 버퍼링이 따라오지 못할 수 있다.
- 파일은 임시 이름으로 쓰고 다 쓴 뒤 이름을 바꾼다. 취소·실패·종료하면 남지 않는다.

## 검증

- `TestVideoNames`, `TestExportPlan`.
- `RunVideoExportTests`: 실제 결과 화면에서 만든 파일을 다시 읽어 크기·프레임 수와 간격·정지한 결과·고른 겹침·히트사운드의 시각·소리 크기를
  확인한다. 나갈 때의 질문(Stay·Leave), 24번 시작·취소 뒤 남는 파일·Canvas·이미지·그림 버퍼 없음. 끝난 뒤에도 그림 버퍼가 남지 않는다.
  이어서 실제 곡 선택에서 `Export Auto MP4`로 만든 파일, 패널을 닫아도 계속됨, 12번 시작·취소, GO·Back의 질문.
  영상 하나에 Random 시드 하나를 뽑는지도 본다.
- `TestAutoExport`(MusicSelectViewTests): 버튼의 자리와 상태, 편집 중인 옵션, 진행 표시, 잘못된 Seed.
- 엔진 `--offscreen-frames`, `--offline-audio`, `--video-files`.
- 사람이 볼 것: 실제 곡의 리플레이와 오토플레이 영상을 재생해 화면과 소리가 플레이와 같은지.
