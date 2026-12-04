# 디자인 참조

화면 디자인 작업에만 읽는다. 시안에만 있는 항목은 기능 추가 지시가 아니다.

- 확정 시안: 저장소 밖 `rhythmgameUI/redesign`(`index.html`, 부품 상태표 `kit.html`). 지금 화면의 기준이다
  ([UI-02](Decisions.md#ui-02-ui-리디자인), [UI 리디자인](UI.md)).
- Penpot 시안(UI-02 이전, UI-02가 대체하지 않은 부분만 참고): 파일 `3be9e5e1-190f-8090-8008-7468d9cc1bc8`.

| Penpot 시안 | ID | 현재 계약 |
| --- | --- | --- |
| `Music Select · Sky` | 페이지 `3be9e5e1-190f-8090-8008-7468d9cc1bc9` | [곡 선택](UI.md#곡-선택) |
| 곡 상세(JudgeLevel·BPM 범위·길이) | 보드 `e6833909-d4a4-8067-8008-dc78ac88d495` | 〃 |
| Taiko 키 설정 | 보드 `e6833909-d4a4-8067-8008-dc77adeae44a` | [키 설정](../Features/TextManagement.md#키-설정) |
| `Gameplay · Sky` | 페이지 `618d0170-ff55-8025-8008-80646ceaa9d9` | [플레이 HUD](../Features/Gameplay/Presentation.md#콤보점수판정-누적-hud) |
| 기본 HP 게이지 | 보드 `e6833909-d4a4-8067-8008-dcc40a6d3d00`, 트랙 `0f40110e-65a3-80e0-8008-e3131e64b3e5`, 채움 `0f40110e-65a3-80e0-8008-e3131e7b09c2` | 게임은 [HP 게이지 표시](UI.md#hp-게이지-표시)를 쓴다 |
| 일시정지 | 보드 `b0134a97-87eb-801a-8008-cca341851088` | [일시정지 화면](../Features/Gameplay/Pause.md#일시정지-화면) |
| `Result · Sky` | 페이지 `3ef1606b-c70d-804e-8008-c87342f13d4e`, 보드 `3ef1606b-c70d-804e-8008-c87343546e9d` | [플레이 결과](../Features/Gameplay/Results.md) |
| `Special Note Focus · PNG Sources · Export Ready` | (ID 기록 없음) | 게임은 [플레이](UI.md#플레이) 시안 그림을 쓴다(`BalloonBurst` 없음) |
| `Editor UI` | 페이지 `85e98a9d-d3bd-80e7-8008-a3ca1370f7ea`; Time Signature `7e23fd69-9559-80e8-8008-aa6c679a0a94`, Metadata `7e23fd69-9559-80e8-8008-aa6c70ebd483`, Effects `7e23fd69-9559-80e8-8008-aa6c72475143` | [차트 에디터](UI.md#차트-에디터) |
