# 작업 방식

사람과 AI 세션이 같은 순서로 일하기 위한 절차다. 규칙은 [AGENTS.md](../../AGENTS.md), 검사 명령은
[빌드와 검증](Verification.md), 읽을 문서는 [문서 지도](../README.md)에 있다.

## 폴더 배치

세 저장소를 같은 상위 폴더에 나란히 둔다. YOUMU 솔루션이 변환기를 `../OsuTaikoConverter`로 참조한다.

| 폴더 | 내용 |
| --- | --- |
| `YOUMU` | 게임. 엔진은 서브모듈 `Dependencies/PhantomCore`, 난이도 측정은 서브모듈 `Dependencies/RhythmDifficulty`에 고정본으로 들어 있다 |
| `PhantomCore` | 엔진 독립 저장소. 엔진 변경은 여기서 한다 |
| `OsuTaikoConverter` | `.osu` 변환기 독립 저장소 |
| `w/<세션>/` | 세션별 워크트리 |
| `확인사항.md`, `보관/` | 저장소 밖 메모([세션 인계](#세션-인계)) |

주 체크아웃 세 개는 사용자와 지휘 세션의 자리다. 작업 세션은 읽기만 한다.

## 역할

- **사용자**: 요청을 내고 설계를 확정한다. 요청은 주 체크아웃의 `TODOLIST.txt`와 대화로 들어온다.
  끝난 항목은 옆의 `TODOLIST completed.txt`에 있다(둘 다 git 무시).
- **지휘 세션**: 한 번에 하나다. 요청을 직접 구현하거나 작업 세션에 맡긴다. 모든 PR을 전체 검증한 뒤 병합·push하고
  `TODOLIST.txt`와 `확인사항.md`를 갱신한다.
- **작업 세션**: 사용자가 요청했거나, 서로 다른 파일을 건드리는 일을 동시에 할 가치가 있을 때만 연다.
  같은 파일을 건드리는 일은 한 세션에 모은다. PR이 병합되면 워크트리를 지우고 세션을 보관한다.
- 사람 기여자도 같다. 브랜치에서 작업해 PR을 열고, 병합은 검증한 사람이 한다.

## 한 작업의 흐름

1. 최신 `origin/main`에서 작업 브랜치와 워크트리를 만든다.
2. 관련 결정 ID, 기능 문서, [변경 영향 지도](ChangeImpactMap.md)를 확인한다.
3. 구현하고 대상 검사를 돌린다(빌드, 관련 러너, 조건식, 스타일).
4. 커밋한다. 동작과 그 문서는 같은 PR에 넣는다.
5. 브랜치를 push하고 PR을 연다.
6. 지휘 세션에 병합 요청을 보낸다.
7. 지휘 세션이 전체 검증을 한다. 실패하면 내용을 작업 세션에 돌려준다. 통과하면 병합·push하고 원격 브랜치를 지운다.

### 워크트리와 브랜치

브랜치 이름은 `<세션>/<주제>`다.

```powershell
git -C YOUMU fetch origin
git -C YOUMU worktree add ..\w\o2\YOUMU -b o2/restart-fade origin/main
cd w\o2\YOUMU
# 엔진(Dependencies/PhantomCore)이 PhantomAudio를 서브모듈로 가지므로 --recursive로 받는다.
git -c protocol.file.allow=always submodule update --init --recursive
# 솔루션이 ../OsuTaikoConverter를 참조하므로 변환기도 형제 위치에 둔다(고치지 않으면 detached로 충분).
git -C ..\..\..\OsuTaikoConverter worktree add --detach ..\w\o2\OsuTaikoConverter origin/main
```

- 다음 일을 시작하기 전에 `Scripts/SyncWorkerCheckouts.ps1 [-Root w\<세션>]`으로 작업 폴더의 YOUMU·엔진·변환기 워크트리를
  origin/main에 detached로 맞추고 서브모듈(YOUMU의 난이도 모듈·엔진과 그 안의 PhantomAudio, 엔진 워크트리의 PhantomAudio)을 gitlink로 맞춘다.
  커밋하지 않은 변경(서브모듈 안 포함), origin/main에 없는 커밋, 주 체크아웃이 하나라도 있으면 아무것도 바꾸지 않고 이유를 적은 뒤
  실패한다. `submodule deinit`은 쓰지 않는다.
- 다른 세션의 폴더·브랜치·잠금 파일을 건드리지 않는다.
- git stash는 모든 워크트리가 함께 쓴다. 이름 없는 `git stash`/`git stash pop`을 쓰지 말고 임시 커밋으로 비켜 둔다.
- 병합되면 워크트리를 지운다(`git worktree remove`, 정션은 `cmd /c rmdir`). 지우기 전에 `git status`로 커밋하지 않은 변경이
  없는지, detached 워크트리라면 그 커밋이 어느 브랜치나 원격에 남아 있는지 확인한다.

### 커밋과 PR

- 기능 계약이 바뀌면 같은 PR에서 기능 문서와 결정을 함께 고친다.
- AI 세션의 커밋은 끝에 `Co-Authored-By:` 줄, PR 본문은 끝에 생성 도구 표시 줄을 둔다.
- PR 본문에 적는 것: 바꾼 책임, 돌린 검사와 결과, 돌리지 못한 검사, 사람이 볼 것(화면·실제 입력·청음),
  새 기능이면 검토한 설계안 2개와 trade-off.
- PR 본문 맨 끝(생성 도구 표시 줄 앞)에 세 줄: 왜 바꿨는지 / 무엇을 대안으로 버렸는지 / 남은 위험.
  문서에는 경위를 적지 않으므로 이 세 줄이 경위의 유일한 기록이다.
- 엔진이나 변환기를 함께 바꾸면 그 저장소 PR을 먼저 병합하고, YOUMU PR이 엔진 gitlink를 그 커밋으로 올린다.
- main에 직접 커밋·push하지 않는다. 작업 세션은 자기 PR을 병합하지 않는다.

### 병합 요청

PR을 열고 검사를 마치면 지휘 세션에 한 번 보낸다.

```text
병합 요청: YOUMU#82 재시작 페이드아웃 시간 조정
- 브랜치·커밋: o2/restart-fade (abc1234 동작, def5678 문서)
- 요청 요지: (사용자 요청을 한두 줄로)
- 검사: Debug/Release 빌드, RunGameplayPauseTests 통과, 조건식 0
- 못 한 검사·사람이 볼 것: 실제 화면에서 페이드 속도 확인
- 함께 병합할 PR: PhantomCore#22 먼저
```

### 지휘 세션의 병합

1. 원격을 받아 로컬 `main`에 병합한다. 여러 요청을 묶을 수 있다.
2. `Scripts/Verify/VerifyAll.ps1`을 모든 러너로 한 번 돌린다.
3. 통과하면 push한다. 실패하면 push하지 않고 작업 세션에 돌려준다.
4. PR이 MERGED로 바뀐 것을 확인한 뒤에 원격 작업 브랜치를 지운다. 먼저 지우면 PR이 CLOSED로 남고 다시 열 수 없다.
5. 완료된 `TODOLIST.txt` 항목을 문장 그대로 `TODOLIST completed.txt`의 끝으로 옮긴다.
   [진행 상황](../Status.md)은 상태가 실제로 바뀐 병합에서만 고친다.

## 세션 인계

인계 파일을 만들지 않는다. 새 세션의 첫 메시지 하나에 30줄 안쪽으로 적는다.

```text
너는 <이전 세션>의 일을 이어받는 <새 세션>이다.
[상태] YOUMU·엔진·변환기의 main 커밋, 열린 PR, 커밋하지 않은 변경, 데모 폴더에 들어 있는 빌드
[진행 중] 하던 일과 다음 한 걸음
[사용자 답 대기] 확인사항.md의 열린 번호
[규칙] AGENTS.md에 없는, 사용자가 이 세션에 따로 준 규칙만
```

- 지난 경위는 PR 본문과 Git 이력에 있으므로 옮겨 적지 않는다.
- 저장소 밖 메모는 상위 폴더의 `확인사항.md` 하나다. 사용자가 답하거나 직접 해 볼 것만 적고 끝난 항목은 지운다.
  사용자가 정한 설계는 [설계 결정](../Design/Decisions.md)에 하위 ID로 적고, 기능 문서는 그 ID를 인용한다.
- 끝난 세션의 메모는 상위 폴더의 `보관/`으로 옮긴다. 새 세션은 `보관/`을 읽지 않는다.
- 큰 조사 결과는 저장소에 넣지 않고 저장소 밖 공유 메모 폴더에 둔다.

## 검증과 공유 잠금

여러 세션이 동시에 빌드하거나 게임을 띄우면 서로 느려지고 시간 검사가 흔들린다. 그래서 `Scripts/Verify`의 스크립트는
모든 워크트리가 함께 쓰는 잠금을 잡고 차례로 실행한다. 스크립트와 잠금의 상세는 [빌드와 검증](Verification.md)이다.

- PR 전: 바꾼 범위의 대상 검사와 `check_style.py --changed`. 기능을 만들거나 바꿨으면 짧은 대상 스트레스.
- 병합 때: 전체 검사 한 번.
- 문서만 바꾸면 `python Scripts/Verify/check_links.py`와 `git diff --check`.

## 지켜야 할 것

- **사용자 데이터 보존**: 사용자 Songs·음원·스킨, `Option.ini`, 기록 DB를 지우거나 바꾸지 않는다.
  검사용 데이터·캡처·로그는 git이 무시하는 `build/`나 테스트 데이터 경로에 둔다. 목록 캐시는 다시 만들 수 있지만 기록 DB는 아니다.
- **확정된 설계**: 판정·정확도·점수·HP 규칙과 결정 ID가 있는 설계는 사용자 요청 없이 바꾸지 않는다.
- **보고**: 한국어로, 한 일(PR·커밋)을 먼저 적고 자동 검사와 사람이 확인할 것을 구분한다.
