# YMM 음악 정보

곡 하나의 정보다. 섹션 없이 `이름: 값` 줄로 쓴다. [곡 폴더](../Features/Assets.md#곡-폴더-배치)의 `Music`에 하나만
두고 그 곡 폴더의 모든 YMP가 여기에 속한다. 파일 이름은 `<첫 아티스트> - <첫 곡명>.ymm`이 관례다. 곡 ID·해시는 없다.

```text
Version: 1
File: angel dream hand shaking.mp3
Music Name 1: Angel Dream Handshaking
Romanized Music Name:
Artist Composer: Takahashi yoko
Romanized Artist:
Tags: taiko no tatsujin,test
```

| 필드 | 의미 |
| --- | --- |
| `Version` | [형식 버전](README.md#형식-버전). 1만 허용한다(생략하면 1) |
| `File` | [배경소리](#배경소리) 음원 경로. YMM 폴더 기준. 생략·빈 값 가능 |
| `Romanized Music Name`, `Romanized Artist` | 그 묶음의 로마자 표기 한 줄. 묶음의 첫 원어 줄 바로 아래에 두며 비울 수 있다. 읽을 때는 자리와 무관하다 |
| `Music Name ...` | `Music Name`으로 시작하는 줄마다 표시 곡명 하나 |
| `Artist ...` | `Artist`로 시작하는 줄(`Artist Vocal:` 등)마다 표시 아티스트 하나. 키의 나머지 낱말은 역할이다(`Vocal`). 숫자만 있으면 역할이 없다 |
| `Tags` | 쉼표로 구분한 태그 |

`Music Name Count`·`Artist Count`는 읽지 않는다. 그 밖의 항목은 Warning이다.

## 로마자 줄과 표시

보이는 표기는 옵션 `Song text`(Option.ini `[Display] Notation=first|romanized`)가 정한다.

| 표시 | 보이는 글 |
| --- | --- |
| `First notation` | 묶음의 첫 번째 비어 있지 않은 표기 |
| `Romanized` | 로마자 줄. 비어 있으면 묶음에서 이미 로마자인 첫 표기, 그것도 없으면 첫 표기 |

- "이미 로마자"는 모든 글자가 U+0280 미만인 글이다.
- 로마자 줄은 어느 표시에서나 검색 대상이다. 정렬은 표시 중인 표기를 따른다.
- 소유: `Model/Submodules/NotationText.h`. YMP의 난이도명·제작자도 같은 규칙이다.

## 배경소리

음원은 선택 항목이다([FMT-01.14](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본)). 없으면 노트 소리만으로 플레이·편집한다.

- `File`이 없거나 비어 있으면 경고 없이 배경소리 없는 곡이다.
- 가리키는 파일이 없거나 폴더이면 경고를 남기고 배경소리 없는 곡으로 둔다. 파일을 넣으면 다음 목록 읽기에서 붙는다.
- timer 0에서 재생하는 긴 히트사운드로 다루되, 일시정지하면 재생 위치를 기억하고 그 자리에서 잇는다.

## 에디터가 쓰는 YMM

에디터의 Song 칸([차트 에디터](../Features/ChartEditor.md#audiometadata))이 YMM을 고치면 Save가 파일 전체를 이 순서로 다시 쓴다.
값이 파일과 같으면 쓰지 않는다.

```text
Version: 1
File: audio.mp3
Music Name 1: 水玉
Romanized Music Name: Mizutama
Music Name 2: Mizutama
Artist Vocal: Nanahira
Romanized Artist:
Artist 2: Camellia
Tags: a,b
```

- 곡명은 `Music Name <번호>`, 아티스트는 역할이 있으면 `Artist <역할>`, 없으면 `Artist <번호>`다(번호는 1부터 순서).
- 로마자 줄은 묶음의 첫 원어 줄 바로 아래이고 비어도 쓴다. 원어가 없으면 로마자 줄만 쓴다.
- 태그가 없으면 `Tags` 줄을 쓰지 않는다(빈 `Tags:`는 빈 태그 하나로 읽힌다).
- 읽을 때 무시하던 줄(`Music Name Count`·`Artist Count`, 모르는 항목, 주석)은 남지 않는다.
- 곡 폴더와 YMM 파일 이름은 그대로다([FMT-01.19](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본)).

## 오류

손상된 YMM, `Music`에 YMM이 없거나 둘 이상인 곡 폴더는 오류와 함께 그 곡만 catalog에서 빠진다.

코드: `YOUMU.Chart/Parsing/Submodules/MusicParser.cpp`, `Model/Submodules/MusicDocument.h`.
검증: `Tests/Rhythm/Submodules/SongCatalogTests.cpp`.
