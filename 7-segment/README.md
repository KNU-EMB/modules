# 7-Segment

Raspberry Pi 4B(BCM2711)용 2층 엘리베이터 7-Segment 드라이버입니다. 수업 10주차 `7segment.c`와 같은 방식으로 `GPIO_BASE_ADDR`(0xFE200000)의 GPFSEL, GPSET0, GPCLR0 레지스터를 `ioremap`해 직접 씁니다. 적재 전 핀 충돌 확인과 순차 적재는 [루트 README](../README.md#gpio-직접-제어)를 참고하세요.

| 신호 | BCM GPIO | 물리 핀 |
|---|---:|---:|
| DS | 17 | 11 |
| SH_CP | 27 | 13 |
| ST_CP | 18 | 12 |

74HC595 3개(U1 → U2 → U3)로 IN·OUT1·OUT2의 공통 캐소드 7-segment를 제어합니다. Q0~Q6은 a~g, COM은 GND에 연결합니다. 칩 사이 연결은 Q7′(직렬 출력, 9번 핀) → 다음 DS이며 SH_CP와 ST_CP를 공유합니다.

## 동작 방식

- 같은 층 패턴을 세 번, 총 24비트 전송한 뒤 한 번 래치합니다.
- write와 ioctl의 전체 전송을 mutex로 보호합니다.
- 적재 시 세 표시기는 1층이며, 마지막 파일 참조가 닫히거나 모듈이 제거되면 모두 꺼집니다. SIGKILL 종료도 fd 정리 후 소등됩니다.
- 중복 열기는 `EBUSY`로 거부합니다. 표시하는 동안 같은 fd를 유지하세요.
- 현재 층을 변경하는 시점은 앱에서 결정합니다.

## 인터페이스

장치 경로는 `/dev/7-segment`입니다.

`write(fd, &floor, 1)`에 바이너리 정수 1 또는 2를 전달합니다. ASCII `echo 1`은 사용할 수 없습니다.

`driver/7-segment.c`의 `SSEG_SET_ALL`과 `SSEG_CLEAR_ALL`로 전체를 켜거나 끕니다. 잘못된 길이·층은 `EINVAL`, 알 수 없는 ioctl은 `ENOTTY`, 사용자 메모리 오류는 `EFAULT`입니다.

소스 파일은 `7-segment.c`, 빌드 결과는 `7-segment.ko`입니다. 커널 내부 모듈 이름은 하이픈이 밑줄로 변환된 `7_segment`이므로 `lsmod`와 `rmmod`에서는 이 이름을 사용합니다.

## 빌드 및 확인

`scripts/7-segment_build.sh`는 빌드 PC에서, `scripts/7-segment_check.sh`는 Raspberry Pi에서 실행합니다. 셸 함수를 사용하지 않습니다.

스크립트 위치에서 저장소 루트를 계산하므로 현재 작업 디렉터리와 관계없이 실행할 수 있습니다.

- 빌드 환경: `ENVSETUP` 또는 `~/linux/envsetup` (파일이 있을 때만 적용)
- 드라이버: `<저장소>/7-segment/driver`
- Pi 전송 위치: `/home/pi/driver/7-segment.ko`
- 기본 Pi 주소: `192.168.200.100`, 사용자: `pi`

소스를 별도 디렉터리로 복사할 필요가 없으며, 전송 전 Pi의 `/home/pi/driver` 디렉터리를 생성합니다. 실행 중인 Pi 커널과 일치하는 빌드 트리를 사용합니다.

```sh
# 저장소의 7-segment 디렉터리에서 실행: 드라이버 빌드 및 전송
bash scripts/7-segment_build.sh

# 주소 또는 프로젝트 경로 변경 예시
RASPBERRY_PI_IP=192.168.200.101 PROJECT_ROOT=/path/to/Modules bash scripts/7-segment_build.sh

# check 스크립트도 Pi에 복사
scp scripts/7-segment_check.sh pi@192.168.200.100:/home/pi/

# Raspberry Pi에서 실행
bash /home/pi/7-segment_check.sh
```

`KDIR`은 대상 커널 빌드 디렉터리이며 기본값은 `/lib/modules/$(uname -r)/build`입니다. 크로스 빌드에서는 `KDIR`, `ARCH`, `CROSS_COMPILE`을 대상 Pi에 맞게 설정하세요. `SKIP_SCP=1`이면 빌드만 수행합니다.
Pi에서 저장소를 직접 빌드하려면 모듈 디렉터리에서 `make -C driver KDIR="/lib/modules/$(uname -r)/build"`를 실행한 뒤 생성된 `7-segment.ko`를 `/home/pi/driver/`로 복사합니다.

check 스크립트는 모듈 적재, `lsmod`, 장치 파일, 커널 로그 확인 후 직접 입출력을 수행합니다. 종료 시 모듈을 제거합니다. 이미 적재된 모듈은 자동으로 제거하지 않고 `insmod` 단계에서 중단합니다.

세 표시기가 동시에 1층 → 2층 → 1층으로 바뀌는지 확인합니다. 종료 시 모듈을 제거하여 모두 끕니다.

별도의 `test/` 폴더나 테스트 실행 파일은 사용하지 않습니다. 스크립트 성공만으로 실제 배선·점등·소리가 검증되지는 않으므로 회로를 연결해 확인하세요.
드라이버가 GPIO를 커널에 예약하지 않습니다. 같은 핀을 쓰는 다른 장치나 프로그램과 함께 사용하지 마세요.
