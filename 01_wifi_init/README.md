# 01_wifi_init - Pico W の Wi-Fi ドライバ初期化

Raspberry Pi Pico W の CYW43 ドライバと lwIP を、Pico C/C++ SDK のポーリング方式で初期化するサンプルです。

Wi-Fi チップ経由でオンボード LED を点滅させ、USB CDC または UART でログを確認します。本サンプルは、将来 TryKernel に Wi-Fi 機能を組み込むための最初のステップです。

## 学習目的

- CYW43 ドライバと lwIP の初期化方法を理解する。
- Pico W のオンボード LED を Wi-Fi チップ経由で制御する。
- ポーリング方式の非同期処理を理解する。
- Pico SDK におけるドライバ、lwIP、async_context の関係を確認する。

**この段階ではアクセスポイントへの接続や TCP/IP 通信は行いません。**

## 開発環境

| 項目 | 内容 |
| --- | --- |
| 開発環境 | Linux Mint |
| ターゲット | Raspberry Pi Pico W |
| MCU | RP2040（Cortex-M0+） |
| Wi-Fi チップ | CYW43439 |
| SDK | Pico C/C++ SDK 2.2.0 |
| ビルド | CMake、GNU Make、arm-none-eabi-gcc |
| ロード | picotool、BOOTSEL |
| デバッグ | OpenOCD、CMSIS-DAP、GDB |
| ログ確認 | minicom |

## ファイル構成

```text
01_wifi_init/
├── CMakeLists.txt
├── main.c
├── lwipopts.h
└── README.md
```

ビルド生成物は build/ 以下に生成されます。Git の管理対象から除外してください。

## ビルド

Pico SDK と必要なサブモジュール、クロスコンパイラ、CMake を事前に準備してください。

```bash
export PICO_SDK_PATH="$HOME/Public/pico/pico-sdk"

cmake -S . -B build -DPICO_BOARD=pico_w
cmake --build build -j2
```

SDK のインストール先は環境に合わせて変更します。

生成ファイルの確認：

```bash
ls build/wifi_init.*
```

## プログラムのロード

Pico W を BOOTSEL モードで USB 接続し、生成された wifi_init.uf2 を RPI-RP2 ドライブへコピーするか、picotool を使用します。

```bash
picotool load -v -x build/wifi_init.uf2
```

Linux で USB のアクセス権限が不足する場合は、適切な udev 設定を行うか、診断目的で絶対パスを指定して sudo で実行します。

```bash
sudo "$(which picotool)" load -v -x build/wifi_init.uf2
```

CMSIS-DAP と OpenOCD を使用する場合：

```bash
openocd -f interface/cmsis-dap.cfg \
        -f target/rp2040.cfg \
        -c "adapter speed 1000" \
        -c "program build/wifi_init.elf verify reset exit"
```

## 動作確認

USB CDC のデバイスを確認して、minicom を起動します。

```bash
ls /dev/ttyACM*
minicom -D /dev/ttyACM0 -b 115200
```

デバイス名は接続環境に合わせて変更してください。

期待ログ：

```text
Pico W Wi-Fi Driver Test
CYW43 initialized successfully
LED: ON
LED: OFF
LED: ON
LED: OFF
```

Pico W のオンボード LED が約500 msごとに ON/OFF します。

## システム構成

```text
Application (main.c)
        │
pico_cyw43_arch
        ├── pico_async_context（実行方式）
        ├── pico_lwip（TCP/IP スタック）
        └── pico_cyw43_driver
                  │
             CYW43 Driver
                  │
             CYW43439 Wi-Fi Chip
```

## 実装のポイント

### 1. ポーリング方式を選択する

CMakeLists.txt では、次のライブラリをリンクします。

```cmake
target_link_libraries(wifi_init
    pico_stdlib
    pico_cyw43_arch_lwip_poll
)
```

Pico SDK には、主に次の実行方式があります。

| ライブラリ | 動作方式 |
| --- | --- |
| pico_cyw43_arch_lwip_poll | ポーリング |
| pico_cyw43_arch_lwip_threadsafe_background | バックグラウンド割り込み |
| pico_cyw43_arch_lwip_sys_freertos | FreeRTOS による処理 |

今回は RTOS を利用せず、アプリケーションから明示的に処理を呼び出すポーリング方式を選びました。

### 2. lwIP の設定

lwipopts.h では、OS を使用しない構成を指定します。

```c
#define NO_SYS       1
#define LWIP_NETCONN 0
#define LWIP_SOCKET  0
```

この構成では、lwIP の RAW API を使用することを前提とします。IPv4、ARP、ICMP、DHCP、TCP、UDP などの設定も行っていますが、今回のサンプルではネットワーク通信そのものはまだ検証していません。

### 3. CYW43 初期化

```c
int ret = cyw43_arch_init();
```

初期化に成功すると 0 が返ります。ポーリング方式で lwIP が有効な場合、非同期処理コンテキスト、CYW43 ドライバ、lwIP の初期化が行われます。

アクセスポイントへの接続は別途必要です。

### 4. Wi-Fi チップ経由の LED 制御

```c
cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_on);
```

通常の Pico と Pico W では、オンボード LED の接続先が異なります。

```text
Pico   : RP2040 GPIO25 ── LED
Pico W : RP2040 ── CYW43439 ── LED
```

Pico W の LED が点滅することで、Wi-Fi チップとの基本的な通信が成立していることを確認できます。

### 5. ポーリング処理

```c
for (int i = 0; i < 50; i++) {
    cyw43_arch_poll();
    sleep_ms(10);
}
```

Wi-Fi ドライバや lwIP の処理を約10 ms間隔で実行する構成です。約500 msごとに LED の状態を反転します。

10 ms は今回の簡易サンプルで採用した値であり、SDK が必須とする固定周期ではありません。処理時間もあるため、厳密な周期保証はありません。

## Pico SDK 内部実装の調査

Pico SDK 2.2.0 の以下のソースを確認しました。

- src/rp2_common/pico_cyw43_arch/cyw43_arch_poll.c
- src/rp2_common/pico_async_context/include/pico/async_context.h
- src/rp2_common/pico_async_context/include/pico/async_context_poll.h
- src/rp2_common/pico_async_context/async_context_poll.c

### 初期化処理

```text
cyw43_arch_init()
    ├── cyw43_arch_async_context()
    ├── cyw43_arch_init_default_async_context()
    ├── cyw43_arch_set_async_context()
    ├── cyw43_driver_init()
    └── lwip_nosys_init()
```

既存の非同期処理コンテキストがなければ、ポーリング用のデフォルトコンテキストが初期化・登録されます。

CYW43 ドライバと lwIP は共通のコンテキストを利用します。

### async_context

調査した構造体の主な管理項目：

| メンバ | 役割 |
| --- | --- |
| type | 実行方式ごとの関数テーブル |
| when_pending_list | 処理要求が発生したときのワーカーリスト |
| at_time_list | 指定時刻に実行するワーカーリスト |
| next_time | 次回処理予定時刻 |
| flags | 動作属性 |
| core_num | CPU コア番号 |

ポーリング方式の構造体は、共通コンテキストと通知待ち用のセマフォを保持しています。

```text
async_context_poll_t
    ├── core : async_context_t
    └── sem  : semaphore_t
```

実行方式固有の関数テーブルによって、共通 API から対応する処理を呼び出す設計です。

処理要求の通知ではワーカーの work_pending を設定し、セマフォを解放します。

```text
cyw43_arch_poll()
    └── async_context_poll()
          └── ポーリング方式の実装
                └── async_context_base_execute_once()
```

ワーカーの登録や実行順序の詳細、および実機 GDB での初期化関数の追跡については、今後の調査対象です。

## 実機検証結果

検証日：2026-12-17

| 確認項目 | 結果 |
| --- | --- |
| Pico W 向けビルド | PASS |
| UF2 のロード・検証（正常な予備ボード） | PASS |
| CYW43 ドライバ / lwIP 初期化 | PASS |
| オンボード LED 点滅 | PASS |
| minicom によるシリアルログ確認 | PASS |
| ポーリング方式での継続動作 | PASS |
| アクセスポイント接続・DHCP・ping | 未実施 |

初回のボードでは OpenOCD と picotool の書き込み検証が失敗し、GDB で main() に到達しないことを確認しました。同じ UF2 を予備の Pico W にロードしたところ書き込み検証に成功し、LED 点滅と minicom のログ出力を確認できました。

故障疑いのボードの追加調査は、別プロジェクト [Pico Flash Diagnostics](https://github.com/kazu025/pico-flash-diagnostics) にまとめています。ボードの物理的な故障箇所は特定していません。

## TryKernel への応用

今回の SDK のポーリング方式は、スレッドセーフではありません。TryKernel へ移植する場合は、Wi-Fi 専用タスクに処理を集約する構成を候補として検討します。

```text
TryKernel
    ├── モータ制御タスク
    ├── UART / USB 通信タスク
    └── Wi-Fi 処理タスク
          └── CYW43 / lwIP の処理
```

この構成は設計案であり、TryKernel における SDK のタイマー、同期機構、割り込み処理などの依存関係の確認と実機検証が必要です。

## 次のステップ

02_wifi_connect では、Station モードを有効にしてアクセスポイントに接続し、DHCP による IP アドレス取得と ping による疎通確認を行います。

## 参考資料

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [Pico SDK Networking Libraries](https://www.raspberrypi.com/documentation/pico-sdk/networking.html)
- [Raspberry Pi Pico Examples](https://github.com/raspberrypi/pico-examples)
- [lwIP](https://savannah.nongnu.org/projects/lwip/)
