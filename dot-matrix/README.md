# Dot-Matrix

Raspberry Pi 4B(BCM2711)용 2층 엘리베이터 Dot-Matrix 드라이버입니다. 10주차 `7segment.c`의 문자 장치 구조와 시프트 방식을 바탕으로, `dot-matrix.c` 안에서 GPIO 레지스터를 직접 제어합니다. 수업용 Pi 4B의 GPIO 시작 주소 `0xFE200000`을 기준으로 레지스터 3개를 `ioremap()`으로 각각 4바이트씩 매핑하고 `volatile uint32_t *` 포인터로 읽고 씁니다. `gpfsel2`(+0x08)는 GPIO 23~25의 출력 설정, `gpset0`(+0x1C)과 `gpclr0`(+0x28)은 HIGH와 LOW 출력에 사용합니다. 적재 전 핀 충돌 확인과 순차 적재는 [루트 README](../README.md#gpio-직접-제어)를 참고하세요.

| 신호 | BCM GPIO | 물리 핀 |
|---|---:|---:|
| DS | 23 | 16 |
| SH_CP | 24 | 18 |
| ST_CP | 25 | 22 |

74HC595 6개를 U4(IN 행) → U5(IN 열) → U6(OUT1 행) → U7(OUT1 열) → U8(OUT2 행) → U9(OUT2 열) 순서로 연결합니다. 행 칩 Q0~Q7은 R1~R8, 열 칩 Q0~Q7은 1kΩ 저항을 거쳐 C1~C8에 연결합니다. 788BS는 행 HIGH·열 LOW인 점이 켜집니다.

788BS 핀 번호는 행이 9, 14, 8, 12, 1, 7, 2, 5이고 열이 13, 3, 4, 10, 6, 11, 15, 16입니다. 실제 부품의 극성과 핀 배치를 확인하세요.

## 동작 방식

- hrtimer가 약 1ms마다 다음 행을 표시합니다.
- 세 화면의 행·열 데이터 48비트를 보낸 뒤 한 번 래치합니다.
- write는 화면 버퍼만 바꾸므로 앱이 대기하는 동안에도 표시가 유지됩니다.
- 마지막 파일 참조가 닫힐 때 타이머를 동기 취소하고 버퍼와 출력을 지운 뒤 스캔을 재개합니다. SIGKILL로 앱이 종료되어도 커널이 fd를 닫으면 소등됩니다.
- 모듈 제거 시 타이머를 취소하고 화면을 끕니다.

## 인터페이스

장치 경로는 `/dev/dot-matrix`입니다. 소스와 빌드 파일은 `dot-matrix.c`, `dot-matrix.ko`이며, 커널 내부 모듈 이름(`lsmod`, `rmmod`)은 `dot_matrix`입니다.

| 명령 | 의미 |
|---|---|
| write 8바이트 | 세 화면에 같은 그림 |
| write 24바이트 | IN·OUT1·OUT2 순서의 개별 그림 |
| DOT_MATRIX_CLEAR | 전체 끄기 |
| DOT_MATRIX_FILL | 전체 켜기 |

한 바이트는 한 행이며 bit7이 왼쪽 점입니다. ioctl 상수는 `driver/dot-matrix.c` 안에 정의되어 있습니다. 잘못된 길이는 `EINVAL`, 알 수 없는 ioctl은 `ENOTTY`, 사용자 메모리 오류는 `EFAULT`입니다.

## 빌드 및 확인

`scripts/dot-matrix_build.sh`는 빌드 PC에서, `scripts/dot-matrix_check.sh`는 Raspberry Pi에서 실행합니다. 셸 함수를 사용하지 않습니다.

스크립트 위치에서 저장소 루트를 계산하므로 현재 작업 디렉터리와 관계없이 실행할 수 있습니다.

- 빌드 환경: `ENVSETUP` 또는 `~/linux/envsetup` (파일이 있을 때만 적용)
- 드라이버: `<저장소>/dot-matrix/driver`
- Pi 전송 위치: `/home/pi/driver/dot-matrix.ko`
- 기본 Pi 주소: `192.168.200.100`, 사용자: `pi`

소스를 별도 디렉터리로 복사할 필요가 없으며, 전송 전 Pi의 `/home/pi/driver` 디렉터리를 생성합니다. 실행 중인 Pi 커널과 일치하는 빌드 트리를 사용합니다.

```sh
# 저장소의 dot-matrix 디렉터리에서 실행: 드라이버 빌드 및 전송
bash scripts/dot-matrix_build.sh

# 주소 또는 프로젝트 경로 변경 예시
RASPBERRY_PI_IP=192.168.200.101 PROJECT_ROOT=/path/to/Modules bash scripts/dot-matrix_build.sh

# check 스크립트도 Pi에 복사
scp scripts/dot-matrix_check.sh pi@192.168.200.100:/home/pi/

# Raspberry Pi에서 실행
bash /home/pi/dot-matrix_check.sh
```

`KDIR`은 대상 커널 빌드 디렉터리이며 기본값은 `/lib/modules/$(uname -r)/build`입니다. 크로스 빌드에서는 `KDIR`, `ARCH`, `CROSS_COMPILE`을 대상 Pi에 맞게 설정하세요. `SKIP_SCP=1`이면 빌드만 수행합니다.
Pi에서 저장소를 직접 빌드하려면 모듈 디렉터리에서 `make -C driver KDIR="/lib/modules/$(uname -r)/build"`를 실행한 뒤 생성된 `dot-matrix.ko`를 `/home/pi/driver/`로 복사합니다.

check 스크립트는 모듈 적재, `lsmod`, 장치 파일, 커널 로그 확인 후 직접 입출력을 수행합니다. 종료 시 모듈을 제거합니다. 이미 적재된 모듈은 자동으로 제거하지 않고 `insmod` 단계에서 중단합니다.

세 화면에 같은 상승 화살표와 하강 화살표가 2초씩 표시된 뒤, IN은 상승, OUT1은 하강, OUT2는 테두리 패턴이 2초간 표시되고 종료 시 모두 꺼지는지 확인합니다.

별도의 `test/` 폴더나 테스트 실행 파일은 사용하지 않습니다. 스크립트 성공만으로 실제 배선·점등·소리가 검증되지는 않으므로 회로를 연결해 확인하세요.
드라이버가 GPIO를 커널에 예약하지 않습니다. 같은 핀을 쓰는 다른 장치나 프로그램과 함께 사용하지 마세요.
