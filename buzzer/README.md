# Buzzer

Raspberry Pi 4B(BCM2711)용 2층 엘리베이터 Buzzer 드라이버입니다. 수업 10주차 `7segment.c`와 같은 방식으로 `GPIO_BASE_ADDR`(0xFE200000)의 GPFSEL, GPSET0, GPCLR0 레지스터를 `ioremap`해 직접 씁니다. 적재 전 핀 충돌 확인과 순차 적재는 [루트 README](../README.md#gpio-직접-제어)를 참고하세요.

| 신호 | BCM GPIO | 물리 핀 |
|---|---:|---:|
| Active Buzzer ON/OFF | 22 | 15 |

GPIO22 → 베이스 저항 → NPN → Active Buzzer 구성으로 도착 알림을 출력합니다.

## 동작 방식

- 바이너리 1로 켜고 0으로 끕니다.
- 적재 시 OFF이며, 파일의 마지막 참조가 닫히거나 모듈이 제거되면 OFF입니다.
- 중복 열기는 `EBUSY`로 거부합니다.
- 울림 시간은 앱이 ON → 대기 → OFF 순서로 제어합니다.

## 인터페이스

장치 경로는 `/dev/buzzer`입니다.

`write(fd, &value, 1)`에 바이너리 정수 0 또는 1을 전달합니다. ASCII `echo 1`은 사용할 수 없습니다. 길이·값 오류는 `EINVAL`, 사용자 메모리 오류는 `EFAULT`입니다.

켜둔 동안 같은 파일을 열어 두어야 합니다. check 스크립트도 하나의 파일 디스크립터를 유지하며 0.5초간 울립니다.

## 빌드 및 확인

`scripts/buzzer_build.sh`는 빌드 PC에서, `scripts/buzzer_check.sh`는 Raspberry Pi에서 실행합니다. 셸 함수를 사용하지 않습니다.

스크립트 위치에서 저장소 루트를 계산하므로 현재 작업 디렉터리와 관계없이 실행할 수 있습니다.

- 빌드 환경: `ENVSETUP` 또는 `~/linux/envsetup` (파일이 있을 때만 적용)
- 드라이버: `<저장소>/buzzer/driver`
- Pi 전송 위치: `/home/pi/driver/buzzer.ko`
- 기본 Pi 주소: `192.168.200.100`, 사용자: `pi`

소스를 별도 디렉터리로 복사할 필요가 없으며, 전송 전 Pi의 `/home/pi/driver` 디렉터리를 생성합니다. 실행 중인 Pi 커널과 일치하는 빌드 트리를 사용합니다.

```sh
# 저장소의 buzzer 디렉터리에서 실행: 드라이버 빌드 및 전송
bash scripts/buzzer_build.sh

# 주소 또는 프로젝트 경로 변경 예시
RASPBERRY_PI_IP=192.168.200.101 PROJECT_ROOT=/path/to/Modules bash scripts/buzzer_build.sh

# check 스크립트도 Pi에 복사
scp scripts/buzzer_check.sh pi@192.168.200.100:/home/pi/

# Raspberry Pi에서 실행
bash /home/pi/buzzer_check.sh
```

`KDIR`은 대상 커널 빌드 디렉터리이며 기본값은 `/lib/modules/$(uname -r)/build`입니다. 크로스 빌드에서는 `KDIR`, `ARCH`, `CROSS_COMPILE`을 대상 Pi에 맞게 설정하세요. `SKIP_SCP=1`이면 빌드만 수행합니다.
Pi에서 저장소를 직접 빌드하려면 모듈 디렉터리에서 `make -C driver KDIR="/lib/modules/$(uname -r)/build"`를 실행한 뒤 생성된 `buzzer.ko`를 `/home/pi/driver/`로 복사합니다.

check 스크립트는 모듈 적재, `lsmod`, 장치 파일, 커널 로그 확인 후 직접 입출력을 수행합니다. 종료 시 모듈을 제거합니다. 이미 적재된 모듈은 자동으로 제거하지 않고 `insmod` 단계에서 중단합니다.

부저가 약 0.5초 울린 뒤 꺼지는지 확인합니다.

별도의 `test/` 폴더나 테스트 실행 파일은 사용하지 않습니다. 스크립트 성공만으로 실제 배선·점등·소리가 검증되지는 않으므로 회로를 연결해 확인하세요.
드라이버가 GPIO를 커널에 예약하지 않습니다. 같은 핀을 쓰는 다른 장치나 프로그램과 함께 사용하지 마세요.

## 회로 확인

현재 코드는 능동 부저와 NPN 로우사이드 스위치를 전제로 합니다. GPIO22 HIGH가 베이스 저항을 통해 트랜지스터를 켜며 LOW가 끕니다. 이미지만으로 실제 부품의 E/B/C 배열, 부저 종류, 정격을 확정할 수 없습니다.

전원을 끈 상태에서 부품 데이터시트와 대조해 emitter→GND, collector→부저 음극, 부저 양극→정격 전원, GPIO22→저항→base와 공통 GND를 확인하세요. 전원을 인가한 뒤 OFF에서 무음, ON에서 발음, 앱 종료에서 무음을 확인합니다. 수동 부저라면 DC ON/OFF 대신 주파수 출력 구현이 필요합니다. 2026.12.13 실제 회로에서 앱의 도착 부저가 울리는 것을 확인했습니다.
