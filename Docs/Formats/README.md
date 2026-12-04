# 채보 형식

결정: [FMT-01](../Design/Decisions.md#fmt-01-파일-형식과-편집-원본). 고칠 형식의 문서만 읽는다.

| 내용 | 문서 | 파서(`YOUMU.Chart/Parsing/Submodules`) |
| --- | --- | --- |
| 곡명·아티스트·음원 경로 | [YMM](Ymm.md) | `MusicParser.cpp` |
| 패턴 메타데이터·HP·노트 | [YMP](Ymp.md) | `PatternParser.cpp` |
| 위치 분수·BPM·마디 길이·delay | [Timing](Timing.md) | `PatternTiming.h`, `MusicalPositionParser.cpp` |
| 스크롤·보간·히트사운드·볼륨·싱코페이션·Highlight | [YME](Yme.md) | `EffectParser.cpp`, `Automation/` |

외부 osu!taiko 채보는 [변환기](../Features/OsuImport.md)로 가져온다.

## 공통 규칙

- UTF-8 텍스트, BOM 허용. 빈 줄과 `//`로 시작하는 줄은 무시한다. 경로 구분자는 `\`와 `/`다.
- YMP는 YMM을 가리키지 않는다(곡 폴더로 정해짐). YMP가 `Effect file`로 YME를 가리키고 YME가 히트사운드 표를 소유한다.
- YMM·YMP의 알 수 없는 메타데이터 항목은 행 번호가 있는 Warning이다.
- 실수는 필드 끝까지 숫자여야 한다(부호·지수·16진 표기 허용). 저장·변환은 반올림 없이 "다시 읽으면 같은 double이 되는
  가장 짧은 고정 소수 표기"로 쓴다(`0.9`).
- 파일을 읽지 못하면 그 경로의 Error 진단을 돌려준다(예외 아님).

## 문법을 바꿀 때

- 문법·기본값·진단·검증 규칙을 바꾸면 `Catalog/SongCatalogCacheVersion.h`의 `SongCatalogParserRevision`을, 캐시 저장
  배치를 바꾸면 `SongCatalogCacheSchema`를 올린다. 파일의 `Version:`과 무관하다([캐시 규칙](../Features/ResourceLoading.md)).
- 저장(`Editing/ChartEditor.cpp`) 문법을 바꾸면 왕복 테스트(`ChartEditorTests.cpp`)를 함께 확인한다.
