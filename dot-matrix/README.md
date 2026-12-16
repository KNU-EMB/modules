# Dot-Matrix

8×8 도트 매트릭스(788BS) 3개에 방향 화살표와 문 애니메이션을 표시합니다. `/dev/dot-matrix`에 쓰는 데이터 길이에 따라 세 화면에 같은 그림을 표시하거나 화면마다 다른 그림을 표시합니다.

## 배선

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
- `write()`는 화면 버퍼만 바꿉니다. 앱이 다음 입력을 기다리는 동안에도 화면은 유지됩니다.
- 마지막 파일 참조가 닫히면 타이머를 멈추고 버퍼와 출력을 지운 뒤 빈 화면으로 스캔을 재개합니다.
- 모듈 제거 시 타이머를 취소하고 화면을 끕니다.

## 인터페이스

소스와 빌드 파일은 `dot-matrix.c`, `dot-matrix.ko`이며, 커널 내부 모듈 이름(`lsmod`, `rmmod`)은 `dot_matrix`입니다.

| 명령 | 의미 |
|---|---|
| write 8바이트 | 세 화면에 같은 그림 |
| write 24바이트 | IN·OUT1·OUT2 순서의 개별 그림 |
| DOT_MATRIX_CLEAR | 전체 끄기 |
| DOT_MATRIX_FILL | 전체 켜기 |

한 바이트는 한 행이며 bit7이 왼쪽 점입니다. ioctl 상수는 `driver/dot-matrix.c` 안에 정의되어 있습니다. 잘못된 길이는 `EINVAL`, 알 수 없는 ioctl은 `ENOTTY`, 사용자 메모리 오류는 `EFAULT`입니다.

## 단독 실행

[GPIO 설정](../README.md#gpio-직접-제어)과 [빌드 환경](../README.md#빌드와-실행)을 확인하고 엘리베이터 앱을 종료하세요. 빌드 PC의 `dot-matrix` 디렉터리에서 드라이버와 점검 스크립트를 Pi로 보냅니다.

```sh
bash scripts/dot-matrix_build.sh
scp scripts/dot-matrix_check.sh "pi@${RASPBERRY_PI_IP:-192.168.200.100}:/home/pi/"
```

Pi에서 `bash /home/pi/dot-matrix_check.sh`를 실행합니다. 세 화면에 상행과 하행 화살표가 차례로 2초씩 나타납니다. 이어서 내부에는 상행, 1층에는 하행, 2층에는 테두리가 2초간 표시된 뒤 모두 꺼집니다.
