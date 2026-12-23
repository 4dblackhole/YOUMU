# YME 이펙트·히트사운드

스크롤 속도·히트사운드·볼륨·싱코페이션·Highlight를 시각에 따라 바꾼다.

- YMP `[Metadata]`의 `Effect file`이 YME를 가리킨다. 같은 이름의 YME를 자동으로 찾지 않는다.
- **YME 경로는 YMP 폴더 기준, 히트사운드 경로는 YME 폴더 기준**이다.
- 첫 섹션 앞의 `Version`은 [형식 버전](README.md#형식-버전)이다. 1만 허용한다(생략하면 1).

## 섹션

| 섹션 | 내용 |
| --- | --- |
| `[Interpolation]` | 사용자 보간식 `이름: 식` |
| `[HitSounds]` | 히트사운드 표 `인덱스: 경로` |
| `[Speed]` | `#ScrollSpeed`, `#NoteSpeed`, `#OverallSpeed` |
| `[Sounds]` | `#HitSound`, `#Volume`, `#ReverbSend`, `#LowPassCutoff`, `#HighPassCutoff` |
| `[Zone]` | `#Syncopation`, `#Highlight`, `#MeasureLineVisible` |

다른 섹션과 섹션에 맞지 않는 명령은 오류다. 정의와 사용의 순서는 자유다. 명령·대상·옵션 이름은 대소문자를 구분한다.

## 지점과 구간

| 형태 | 문법 |
| --- | --- |
| 지점 | `마디, N/D, #명령 대상, Value=값` |
| 구간 | `시작마디, N/D, Area, 끝마디, N/D, #명령 대상, From=값, To=값, Curve=이름` |

```text
[Speed]
2, 0/4, #ScrollSpeed, Value=2
3, 0/4, Area, 5, 0/4, #ScrollSpeed, From=2, To=1, Curve=Linear
```

- 마디는 1부터 센다. `N/D`는 그 마디 안의 **온음표 기준 위치**다(에디터 디바이더의 4분음표 기준 분수와 다름).
- 위치는 마디 길이 안, 구간 끝은 시작보다 뒤여야 한다. 표의 옵션은 모두 필수이고 값은 유한해야 한다.
- 시각은 BPM·delay·`Pattern Offset`을 반영한 정수 µs다. 음수 delay는 [Timing](Timing.md#delay와-잘린-시간-구간)을 따른다.
- `u`는 구간의 실제 경과 시간 비율(0~1)이다. 끝에 닿으면 `To`를 유지한다.
- 같은 종류·대상의 다음 지시가 앞 구간을 덮어쓴다. 같은 위치에서는 파일의 마지막 지시가 이긴다.

## 속도

세 속도 명령은 대상이 없고 모두 지점(`Value`)과 구간(`From`·`To`·`Curve`)을 쓴다.

| 명령 | 방식 | 동작 |
| --- | --- | --- |
| `#ScrollSpeed` | BMS식 | 현재 시각의 레인 공통 속도 배율. 속도를 적분한 누적 거리로 그리므로 효과가 바뀌어도 노트가 튀지 않는다 |
| `#NoteSpeed` | 태고식 | 노트의 판정 시각의 배율을 노트마다 고정한다. 롱노트는 head의 배율을 전체에 쓴다. 마디선도 자기 시각의 배율을 쓴다 |
| `#OverallSpeed` | 펌프잇업(PIU)식 | 현재 시각의 배율로 화면의 모든 거리(노트·롱노트·마디선 간격)를 함께 늘이고 줄인다. 순간 변경이면 한 번에 바뀐다 |

```text
판정선에서의 거리 = ScrollSpeed 누적 거리(노트 시각 − 지금) × NoteSpeed(노트) × 플레이 옵션 Overall Speed × OverallSpeed(지금)
```

- 세 배율과 플레이 옵션 Overall Speed(x든 BPM이든)를 곱하며 값은 0보다 커야 한다. 기본은 1, 기본 속도는 Base BPM이다.
- BPM·delay 변경은 노트의 실제 시간 간격에 반영되고 delay에서 스크롤이 멈추지 않는다.
- 판정에는 영향이 없다. 노트 시각과 판정 폭은 그대로이고 그리는 거리만 바뀐다.
- 플레이 옵션 NSV는 세 명령을 모두 무시한다.
- 위치는 로드 때 정수 µs로 컴파일한다. `#OverallSpeed`는 프레임마다 지금 시각의 값을 읽기만 하고 적분하지 않는다.
- 노트를 미리 준비하는 범위는 채보의 가장 작은 `#OverallSpeed`(검사가 표본으로 보는 지점에서)로 잡는다.
- 옛 이름 `#ScrollSpeed Whole`·`#ScrollSpeed Separate`는 읽지 않는다. 대상을 붙인 속도 명령은 그 줄이 오류다.
- 플레이와 에디터 Preview는 같은 계산을 쓴다.

## 보간

`A=From`, `B=To`.

| 이름 | 값 | 조건 |
| --- | --- | --- |
| `Linear` | `A + (B-A) * u` | |
| `Exponential` | `A^(1-u) * B^u` | 양 끝값이 양수 |
| `Harmonic` | `A*B / ((1-u)*B + u*A)` | 양 끝값이 양수 |

```text
[Interpolation]
Soft: From + (To - From) * Bezier(u, 0.25, 0.10, 0.25, 1.00)
```

- 사용자 식의 변수는 `u`, `From`, `To`, 연산자는 `+ - * / ^`·괄호·단항 부호다. 함수는 `Bezier`뿐이다.
- `Bezier(u,x1,y1,x2,y2)`는 양 끝이 `(0,0)`, `(1,1)`인 3차 베지어에서 X가 `u`인 점의 Y다. `x1`, `x2`는 0~1.
- 이름은 겹칠 수 없고 기본 세 이름은 다시 정의할 수 없다.
- 잘못된 식, 정의하지 않은 이름, 유한하지 않은 값, 음수 볼륨, 0 이하 속도는 오류다(구간은 표본 지점에서 검증).
- 표본이 놓친 값이 플레이 중에 나오면 그 종류·대상의 트랙만 마지막 정상값(없으면 `From`)을 유지하고 HUD에 YME 경로·행과
  오류를 보인다. 다른 트랙과 판정은 계속된다. 에디터도 같은 값을 그리고 첫 오류를 상태 줄에 보인다.
- `#ScrollSpeed` 거리 표나 `#NoteSpeed` 배율을 로드 때 만들지 못하면 세션 로드·편집 변경을 거부한다.

## 히트사운드와 볼륨

```text
[HitSounds]
1: Sounds/don.wav
[Sounds]
2, 0/4, #HitSound Don 1
3, 0/4, Area, 4, 0/4, #Volume TickSound, From=1, To=0.5, Curve=Harmonic
```

- 표의 인덱스는 숫자나 문자열이며 겹칠 수 없다.
- `#HitSound Don|Kat 인덱스`는 지점형만 있다. 그 위치부터 다음 변경까지 동·캇의 기본 소리를 바꾼다(빈 입력·큰 노트·
  보라·연타·Buzz 포함). 표에 없는 인덱스는 오류다. 풍선 파열음은 스킨 cue다.
- YMP 노트의 HitSound 칸도 이 표를 가리키며 `#HitSound` 기본값보다 우선한다.
- **`#Volume`은 음악이 아니라 히트사운드 볼륨**이다. 1은 원래 크기, 0은 무음, 음수는 오류다. 음악 볼륨 명령은 없다.

| 명령 | 대상 |
| --- | --- |
| `#Volume` | `HitSound`(판정 입력음), `TickSound`(롱노트·연타 틱음), `UserInputFeedback`(빈 입력음) |
| `#ReverbSend`, `#LowPassCutoff`, `#HighPassCutoff` | 위 셋과 `Music`, `UI` |

## 싱코페이션과 Highlight

```text
[Zone]
3, 0/4, #Syncopation ON, Exclude=1|2|4
5, 0/4, #Syncopation OFF
7, 0/4, #MeasureLineVisible, Value=0
```

- `#Syncopation`, `#Highlight`는 지점형 `ON`/`OFF`만 있다. ON 위치부터 OFF 위치 직전까지 켜진다.
- 싱코페이션 구간의 노트는 **모든 판정 등급의 좌우 폭이 10ms씩** 넓다(JudgeLevel과 무관). 롱노트는 head 위치로 정한다.
- `Exclude`(선택, ON에만)는 4분음표를 나누는 정수 분모(1~1024)를 `|`로 잇는다. 1·2·4는 4분·8분·16분음표 격자다.
  마디 시작 기준으로 그 격자에 정확히 놓인 노트는 넓히지 않는다.
- Highlight는 판정·점수·소리를 바꾸지 않고 판정원 연출만 켠다. 예전 이름 `#Kiai`도 읽고 저장은 `#Highlight`로 쓴다.
- `#MeasureLineVisible, Value=0|1`은 대상 없이 마디선을 숨기거나 보인다.

## 소유 코드와 검증

- `YOUMU.Chart/Parsing/Submodules/EffectParser.cpp`, `Model/Submodules/EffectDocument.h`, `Automation/`(명령별 규칙
  `EffectCommandKinds`, 검증 `EffectValidation`, 보간 `InterpolationExpression`, 스크롤 `ScrollAutomation`).
- 검증: `Tests/Rhythm/Submodules/YmeEffectsTests.cpp`, [Presentation 테스트](../../Tests/Presentation/README.md)의 `-Effects`
  (내장 AngelDream의 `YME Effects Verification` 채보).
