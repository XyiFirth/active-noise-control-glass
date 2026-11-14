# active-noise-control-glass

Visual noise cancelling for smart glasses. Keeps your hands and task sharp, blurs the rest or swaps it for a study space. Wearer's-eye web prototype.

데모 이름은 **Focus Glasses**입니다. 쓰는 순간 작업 대상과 손만 남기고, 나머지 시야를 블러하거나 학습 공간으로 바꾸는 **시각 노이즈 캔슬링** 프로토타입입니다. 착용자 시점(안경 너머로 보이는 화면)으로 보여줍니다.

빌드 과정 없는 정적 웹페이지라서, 아무 정적 서버로 바로 열립니다.

```bash
python3 -m http.server 8000
# http://localhost:8000          착용자 시점 데모 (index.html)
# http://localhost:8000/lab.html 기기별 디스플레이 비교 실험실
```

카메라 입력은 `localhost`나 HTTPS(예: GitHub Pages)에서만 켜집니다.

## 두 페이지

| 페이지 | 하는 일 |
|---|---|
| `index.html` | 실제 1인칭 책상 사진 위에서 안경을 쓰는 순간을 재현합니다. 블러 / 학습 공간(열람실·창가 스터디룸·밤 서재), 사물 탭으로 남김·지움, 알림 보류 HUD, 원본 비교. 내 영상·사진·카메라도 넣을 수 있습니다. |
| `lab.html` | 같은 처리를 패스스루 / 부분 디밍 / 애드티브 HUD / 디스플레이 없음 4가지 출력으로 비교합니다. 시각 노이즈 지표와 개입 기록이 있습니다. |

## 처리 순서

1. **유지 마스크**: 데모 사진은 사물 9개의 마스크를 미리 계산해 둡니다(손 랜드마크 + GrabCut). 내 영상·카메라에서는 MediaPipe 손 인식과 끌어서 지정한 작업 영역으로 실시간 생성합니다.
2. **머리 움직임 보정**: 키프레임 기반 SAD 매칭(서브픽셀 보정)으로 화면 전체의 움직임을 추정해, 작업 영역과 학습 공간을 세계에 고정합니다.
3. **배경 처리**
   - 블러: 노트북과 손을 지운 배경판에 렌즈(원형) 블러를 3단계로 미리 걸어 두고 강도에 따라 섞습니다. 남긴 물체 주변에 번짐이 생기지 않습니다.
   - 학습 공간: 사진과 같은 소실점으로 렌더링한 HDR 보케 배경판. 남긴 물체에는 접지 그림자와 공간 조명색을 입힙니다.
4. **안경 렌더링**: 프레임·렌즈 반사·코팅 틴트·HUD를 캔버스로 그립니다. 렌즈 밖은 원래 현실 그대로 남깁니다.

## 폴더

```
index.html            착용자 시점 데모
lab.html              기기별 비교 실험실
src/main.js           상태, 입력(데모/영상/카메라), 합성 파이프라인
src/glasses.js        프레임·렌즈·겹침 영역 렌더링
src/hud.js            HUD, 작업 대상 브래킷
src/tracking.js       머리 움직임 추정, 손 형상
src/util.js
assets/demo/          데모 사진, 블러 단계, 사물 마스크(objects.json)
assets/spaces/        학습 공간 배경판 3종
vendor/mediapipe/     MediaPipe Tasks Vision 번들, wasm, 손 랜드마크 모델(base64 JS)
tools/                에셋을 다시 만드는 스크립트
```

## 에셋 다시 만들기

```bash
pip install opencv-python-headless numpy
python3 tools/build_masks.py desk.png             # assets/demo/masks/*
python3 tools/build_blur.py desk.png assets/demo/masks assets/demo
python3 tools/render_spaces.py assets/spaces      # 학습 공간 3종
```

`desk.png`는 626×417 원본 사진입니다. 다른 사진을 쓰려면 `tools/build_masks.py`의 사물 다각형과 `tools/demo_hands.json`(손 랜드마크)을 새 사진에 맞게 바꿔야 합니다.

## 실제 기기에서 가능한 범위

이 화면처럼 배경을 지우는 건 카메라 영상을 다시 그리는 패스스루 기기에서만 됩니다.

| 기기 | 배경 지우기 | 메모 |
|---|---|---|
| Galaxy XR | 가능 | 카메라 권한으로 전면 카메라 접근. 이 파이프라인을 그대로 이식할 수 있음 |
| Vision Pro | 가능 | 일반 앱은 카메라 원본 접근이 제한됨 |
| Magic Leap 2 | 부분 | 저해상도 영역 디밍 + 덧그리기, 경계가 번짐 |
| Meta Ray-Ban Display | 불가 | 한쪽 눈 600×600 애드티브 HUD. 감지 + 알림까지 |
| Galaxy Glasses | 불가 | 디스플레이 없음. 소리로만 개입 |

## 라이선스와 주의

- 코드는 MIT 라이선스입니다(`LICENSE`). 아래 두 가지는 MIT 대상이 아닙니다.
- `assets/demo/desk.jpg`와 그로부터 만든 블러·마스크 이미지는 프로토타입용으로 받은 스톡 사진입니다. 레포를 공개하기 전에 사용 권한을 확인하세요.
- `vendor/mediapipe`는 Google MediaPipe(Apache 2.0)입니다. 손 랜드마크 모델은 아티팩트 호스팅에서 바이너리 확장자를 쓸 수 없어 base64 JS 모듈로 감쌌습니다.
- 휴대폰·메신저 알림은 데모 연출입니다.
