# 2층 엘리베이터

Raspberry Pi 4B에 버튼 6개와 표시기 3쌍을 연결해 2층 엘리베이터를 구현했습니다. 내부 패널(IN)과 각 층의 호출 패널(OUT1, OUT2)에는 7세그먼트로 현재 층을, 도트 매트릭스로 이동 방향과 문 상태를 표시합니다. 층 이동과 문 개폐는 모터나 센서 없이 시간에 맞춰 화면으로 보여 줍니다.

## 모의 운행

Linux에서 GCC와 Make로 앱을 빌드하면 회로 없이도 운행 순서를 확인할 수 있습니다. 저장소 루트에서 실행하세요.

```sh
make -C application
printf '25\n' | ./application/elevator --mock
```

`2`는 내부의 2층 버튼, `5`는 1층 호출 버튼입니다. 1층에서 출발해 2층에서 문을 열고 닫은 다음 1층으로 돌아옵니다. 직접 버튼을 눌러 보려면 [응용 프로그램의 입력 번호](application/README.md#버튼-입력)를 참고하세요.

## 장치 구성

| 구성 | 장치 경로 | BCM GPIO | 문서 |
|---|---|---|---|
| Buzzer | `/dev/buzzer` | 22 | [Buzzer](buzzer/README.md) |
| Button | `/dev/button` | 5, 6, 12, 16, 13, 26 | [Button](button/README.md) |
| Dot-Matrix | `/dev/dot-matrix` | DS 23, SH 24, ST 25 | [Dot-Matrix](dot-matrix/README.md) |
| 7-Segment | `/dev/7-segment` | DS 17, SH 27, ST 18 | [7-Segment](7-segment/README.md) |
| Application | 위 네 장치 사용 | 직접 GPIO 접근 없음 | [Application](application/README.md) |

버튼과 부저, 두 종류의 표시기 모두 **3.3V**에 연결합니다. 5V 핀은 사용하지 않습니다. 74HC595는 7세그먼트에 3개, 도트 매트릭스에 6개를 사용합니다.

## GPIO 직접 제어

네 드라이버는 BCM2711의 GPIO 주소 `0xFE200000`을 기준으로 레지스터를 4바이트씩 `ioremap()`으로 매핑합니다. GPIO 주소가 다른 보드에서는 이 설정을 그대로 쓸 수 없습니다.

드라이버가 핀을 예약하지 않으므로 적재 전에 `pinctrl get`으로 핀 상태를 확인하세요. 입력 모드가 아닌 핀은 드라이버가 거부하지만 다른 장치가 입력으로 쓰는 핀은 구별하지 못합니다. 같은 핀을 쓰는 서비스나 오버레이는 먼저 끄세요.

여러 핀이 방향과 풀업 설정 레지스터를 공유합니다. 모듈은 하나씩 적재하거나 제거하고, 그동안 같은 레지스터의 다른 핀 설정도 바꾸지 마세요. 모듈 제거 후 핀이 출력으로 남으면 전원을 끄고 배선을 확인한 뒤 다시 부팅하세요.

## 빌드와 실행

### 빌드 PC에서

Pi에서 실행 중인 커널과 일치하는 빌드 디렉터리를 `KDIR`에 지정합니다. 크로스 컴파일할 때는 `ARCH`와 `CROSS_COMPILE`도 설정하세요. 스크립트는 `ENVSETUP`으로 지정한 파일(기본값 `~/linux/envsetup`)이 있으면 먼저 읽습니다.

아래 예시는 저장소 루트에서 빌드만 합니다. `/path/to/pi/kernel`을 실제 경로로 바꾸세요.

```sh
export KDIR=/path/to/pi/kernel
for module in buzzer button dot-matrix 7-segment application; do
    SKIP_SCP=1 bash "$module/scripts/${module}_build.sh" || break
done
```

Pi로 전송하려면 `SKIP_SCP=1`을 빼고 실행합니다. 기본 접속 대상은 `pi@192.168.200.100`입니다. 주소가 다르면 실행 전에 `export RASPBERRY_PI_IP=192.168.200.101`처럼 지정하세요.

| 파일 | Pi에서의 위치 |
| --- | --- |
| 커널 모듈 4개 | `/home/pi/driver/*.ko` |
| 응용 프로그램 | `/home/pi/application/elevator` |

실행 스크립트는 별도로 복사합니다.

```sh
scp application/scripts/application_check.sh "pi@${RASPBERRY_PI_IP:-192.168.200.100}:/home/pi/"
```

### Raspberry Pi에서

```sh
bash /home/pi/application_check.sh
```

스크립트는 부저, 버튼, 도트 매트릭스, 7세그먼트 순으로 모듈을 적재하고 앱을 실행합니다. 종료할 때는 직접 적재한 모듈만 역순으로 제거합니다.

각 장치는 한 번에 한 프로그램만 열 수 있습니다. 개별 드라이버를 점검하기 전에 앱을 종료하세요. 표시기와 부저는 해당 장치의 마지막 파일 참조가 닫힐 때 꺼집니다.
