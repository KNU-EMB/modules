# 7-Segment

`/dev/7-segment`에 층 번호 하나를 쓰면 내부와 1층, 2층의 표시기 세 개가 동시에 바뀝니다. 이동 중에는 앱이 출발 층을 유지하고 도착할 때 새 층 번호를 씁니다.

## 배선

| 신호 | BCM GPIO | 물리 핀 |
|---|---:|---:|
| DS | 17 | 11 |
| SH_CP | 27 | 13 |
| ST_CP | 18 | 12 |

74HC595 3개(U1 → U2 → U3)로 IN·OUT1·OUT2의 공통 캐소드 7-segment를 제어합니다. Q0~Q6은 a~g, COM은 GND에 연결합니다. 칩 사이 연결은 Q7′(직렬 출력, 9번 핀) → 다음 DS이며 SH_CP와 ST_CP를 공유합니다.

## 동작 방식

- 같은 층 패턴을 세 번, 총 24비트 전송한 뒤 한 번 래치합니다.
- `write()`와 `ioctl()`이 동시에 데이터를 보내지 않도록 뮤텍스로 전송 구간을 보호합니다.
- 모듈을 적재하면 세 표시기에 1층이 표시됩니다. 마지막 파일 참조가 닫히거나 모듈이 제거되면 모두 꺼집니다.
- 중복 열기는 `EBUSY`로 거부합니다. 표시하는 동안 같은 fd를 유지하세요.

## 인터페이스

`write(fd, &floor, 1)`에 바이너리 정수 1 또는 2를 전달합니다. ASCII `echo 1`은 사용할 수 없습니다.

`driver/7-segment.c`의 `SSEG_SET_ALL`과 `SSEG_CLEAR_ALL`로 전체를 켜거나 끕니다. 잘못된 길이·층은 `EINVAL`, 알 수 없는 ioctl은 `ENOTTY`, 사용자 메모리 오류는 `EFAULT`입니다.

소스 파일은 `7-segment.c`, 빌드 결과는 `7-segment.ko`입니다. 커널 내부 모듈 이름은 하이픈이 밑줄로 변환된 `7_segment`이므로 `lsmod`와 `rmmod`에서는 이 이름을 사용합니다.

## 단독 실행

[GPIO 설정](../README.md#gpio-직접-제어)과 [빌드 환경](../README.md#빌드와-실행)을 확인하고 엘리베이터 앱을 종료하세요. 빌드 PC의 `7-segment` 디렉터리에서 드라이버와 점검 스크립트를 Pi로 보냅니다.

```sh
bash scripts/7-segment_build.sh
scp scripts/7-segment_check.sh "pi@${RASPBERRY_PI_IP:-192.168.200.100}:/home/pi/"
```

Pi에서 `bash /home/pi/7-segment_check.sh`를 실행합니다. 세 표시기가 동시에 1층 → 2층 → 1층 순서로 바뀌고 모듈을 제거하면 모두 꺼집니다.
