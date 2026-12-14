# 2층 엘리베이터 모듈

Raspberry Pi 4B(BCM2711), 버튼 6개, 능동 부저·NPN, 74HC595 9개, 7-Segment 3개, 788BS 3개를 사용하는 교육용 프로젝트입니다. 이동과 문 개폐는 센서·모터 없이 시간과 표시로 표현합니다.

| 구성 | 장치 경로 | BCM GPIO | 문서 |
|---|---|---|---|
| Buzzer | `/dev/buzzer` | 22 | [Buzzer](buzzer/README.md) |
| Button | `/dev/button` | 5, 6, 12, 16, 13, 26 | [Button](button/README.md) |
| Dot-Matrix | `/dev/dot-matrix` | DS 23, SH 24, ST 25 | [Dot-Matrix](dot-matrix/README.md) |
| 7-Segment | `/dev/7-segment` | DS 17, SH 27, ST 18 | [7-Segment](7-segment/README.md) |
| Application | 네 장치 연결 | 직접 GPIO 접근 없음 | [Application](application/README.md) |

## 회로도와 배선

[회로도 및 브레드보드 배치도 v2](docs/circuit/README.md)를 따릅니다. 이 도면의 버튼, 부저, 7세그, 도트 표시부는 모두 **3.3V**를 사용합니다. 5V 핀은 연결하지 않습니다.

## GPIO 직접 제어

네 모듈은 수업 10주차 `7segment.c`처럼 GPIO 레지스터를 `ioremap`해 직접 읽고 씁니다. 부저, 버튼, 7세그는 수업 코드와 같이 Pi 4B 주소 `GPIO_BASE_ADDR`(0xFE200000)을 쓰고, 도트매트릭스는 Device Tree에서 같은 주소를 가져옵니다. 네 모듈 모두 Pi 4B(BCM2711)가 아니면 적재를 거부합니다. 출력 방향은 `GPFSEL`, HIGH/LOW는 `GPSET0`/`GPCLR0`로 설정합니다. 버튼은 `GPIO_PUP_PDN_CNTRL_REG0/1`에서 풀업을 켜고 `GPLEV0`에서 입력을 읽습니다. 가상 버튼 모드(`test_mode=1`)는 하드웨어에 접근하지 않습니다.

GPIO 핀을 커널에 예약하지 않습니다. 적재 전에 `pinctrl get`으로 핀 모드를 확인하고 같은 핀을 쓰는 오버레이, 서비스 또는 장치를 끄세요. 입력 모드가 아닌 핀은 모듈이 거부하지만, 입력 모드인 핀의 다른 사용자는 감지할 수 없습니다. 공용 `GPFSEL` 및 풀업 레지스터를 읽고 수정하므로 제공된 스크립트처럼 모듈을 하나씩 적재하고 제거하세요. 커널 pinctrl과 잠금을 공유하지 않으므로, 적재 또는 제거 중에 같은 레지스터의 다른 핀 설정을 동시에 바꿔도 경합이 생길 수 있습니다. 이전 드라이버를 제거했는데도 핀이 출력으로 남았다면 전원을 끈 상태에서 배선을 확인한 뒤 Pi를 다시 부팅하세요.

## 빌드와 실행

저장소 구조를 유지한 채 Linux에서 빌드합니다. 드라이버 스크립트는 자신의 위치로부터 저장소 루트를 계산합니다. `ENVSETUP` 또는 `~/linux/envsetup` 파일이 있으면 적용하며, `KDIR`은 Pi의 커널 빌드 디렉터리를 지정합니다. 크로스 빌드는 `ARCH`와 `CROSS_COMPILE`도 대상에 맞춰 설정합니다.

```sh
SKIP_SCP=1 KDIR=/path/to/pi/kernel bash buzzer/scripts/buzzer_build.sh
SKIP_SCP=1 KDIR=/path/to/pi/kernel bash button/scripts/button_build.sh
SKIP_SCP=1 KDIR=/path/to/pi/kernel bash dot-matrix/scripts/dot-matrix_build.sh
SKIP_SCP=1 KDIR=/path/to/pi/kernel bash 7-segment/scripts/7-segment_build.sh
SKIP_SCP=1 bash application/scripts/application_build.sh
```

전송하려면 `SKIP_SCP=1`을 제거하고 `RASPBERRY_PI_IP`를 지정합니다. 기본 주소는 `192.168.200.100`, 계정은 `pi`입니다. 각 build 스크립트가 원격 대상 디렉터리를 만듭니다. 커널 모듈 파일은 `/home/pi/driver/`, 앱은 `/home/pi/application/elevator`에 전송됩니다.

Pi에서 `bash application/scripts/application_check.sh`를 실행합니다. 적재 순서는 Buzzer → Button → Dot-Matrix → 7-Segment입니다. `dot-matrix.ko`, `7-segment.ko`의 커널 내부 이름은 `dot_matrix`, `7_segment`입니다.

## 입력과 출력

Button 이벤트 1~6은 내부 1층·2층·열림·닫힘, 외부 1층 상행·2층 하행입니다. 이동은 3초, 문 개폐는 각 1초, 열림 유지는 3초, 도착 부저는 0.5초입니다. IN은 현재 상태, OUT1·OUT2는 해당 층의 문 상태를 표시하고 이동 중에는 방향을 표시합니다.

각 장치는 단독 열기만 허용합니다. 앱과 개별 check 스크립트를 동시에 실행하지 마세요. Dot-Matrix·7-Segment·Buzzer는 마지막 fd가 닫힐 때 소등·정지하며, 다른 프로세스가 복제 fd를 보유하면 마지막 참조가 닫힐 때까지 유지됩니다.

## 검증 범위

호스트에서는 커널 헤더 기반 빌드, Bash 문법, Application 모의 운행을 확인합니다. Pi에서는 `sudo bash application/scripts/application_integration_check.sh`로 실제 모듈의 독점 열기·FIFO·poll·출력 ABI를 검사합니다. 이 검사는 Button을 가상 입력 모드로 적재하므로 이후 일반 모드의 물리 버튼 확인이 별도로 필요합니다.

실제 회로에서 핀 점유 충돌, 6개 버튼, IN·OUT1·OUT2 화면, 부저, SIGKILL 종료 후 소등을 확인해야 합니다. 현재 개발 환경의 호스트 검증만으로 하드웨어 통과를 주장하지 않습니다. Buzzer의 E/B/C 배열과 능동 부저 여부는 부품 데이터시트와 배선으로 확인하세요.

## 협업

변경은 `fix/buzzer`, `fix/button`, `fix/dot-matrix`, `fix/7-segment`, `fix/application`에서 관리합니다. 커밋·PR 제목은 `fix: ...` 형식, PR 본문은 Summary·Changes·Test Plan·Notes를 사용합니다. 실제 수행하지 않은 검증 항목은 체크하지 않습니다.
