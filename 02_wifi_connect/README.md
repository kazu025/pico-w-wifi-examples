# 02_wifi_connect — Pico WのWi-Fi接続とIPアドレス取得

## 1. 概要

Raspberry Pi Pico WとPico SDKを使用し、Wi-Fiアクセスポイントへの接続とDHCPによるIPv4アドレスの取得を確認するサンプルプログラムです。

前段階の `01_wifi_init` ではCYW43ドライバの初期化とLED点滅を確認しました。本サンプルではSTAモードを有効化し、WPA2でアクセスポイントに接続します。接続成功後はオンボードLEDを点灯し、取得したIPアドレスを定期的に表示します。

Linux Mintからのpingによって、Wi-Fi接続だけでなく、lwIPによるIP通信が可能になっていることを確認します。

最終的な目的は、Wi-Fi通信の仕組みとPico SDKの内部構造を段階的に理解し、TryKernelへの移植につなげることです。

## 2. 学習項目

- STA（Station）モードによるアクセスポイントへの接続
- Wi-Fi接続状態とDHCPによるIPアドレス取得
- lwIPのネットワークインターフェース（`struct netif`）
- 同期型APIと非同期型APIの関係
- ポーリング、タイムアウト管理と処理要求待ち
- `async_context` による実行方式の抽象化
- pingによるICMP通信の確認

## 3. 開発環境

| 項目 | 内容 |
| --- | --- |
| ボード | Raspberry Pi Pico W（RP2040、CYW43439） |
| OS | Linux Mint |
| SDK | Pico SDK 2.2.0 |
| 言語 | C |
| ビルド | CMake、arm-none-eabi-gcc |
| 書き込み・デバッグ | Raspberry Pi Debug Probe（CMSIS-DAP）、OpenOCD 0.12.0 |
| シリアル端末 | minicom |
| ネットワークスタック | lwIP |
| Wi-Fi動作方式 | Poll方式（`pico_cyw43_arch_lwip_poll`、`NO_SYS=1`） |
| 無線認証 | WPA2-AES-PSK |

## 4. ファイル構成

```text
02_wifi_connect/
├── CMakeLists.txt
├── lwipopts.h
├── main.c
├── wifi_config.h      # ローカルの接続情報（Git管理対象外）
└── README.md
```

`main.c` は `wifi_config.h` をインクルードします。CMakeとlwIP設定は前段階のPoll方式の構成を利用します。

## 5. Wi-Fi接続情報の設定

`02_wifi_connect/wifi_config.h` を作成し、利用する2.4 GHz対応アクセスポイントの情報を設定します。

```c
#ifndef WIFI_CONFIG_H
#define WIFI_CONFIG_H

#define WIFI_SSID     "YOUR_WIFI_SSID"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

#endif
```

上記の値は例です。実際のSSIDとパスワードに変更してください。

**Wi-FiのパスワードをGitHubへ公開しないこと。** リポジトリ直下の `.gitignore` に、少なくとも次の設定を追加することを推奨します。

```gitignore
build/
wifi_config.h
```

公開前に以下で追跡状況を確認します。

```bash
git status --short --untracked-files=all
git check-ignore -v 02_wifi_connect/wifi_config.h
git ls-files -- '*wifi_config.h'
```

これらはリポジトリ直下で実行します。最後のコマンドでファイルが表示された場合は、既にGitの追跡対象になっています。`.gitignore` の追加だけでは既に追跡されたファイルや履歴は削除されません。認証情報を一度でも公開した場合は、パスワードの変更も必要です。

## 6. ビルドと実行

### 6.1 ビルド

```bash
echo "$PICO_SDK_PATH"
cd 02_wifi_connect
cmake -S . -B build -DPICO_BOARD=pico_w
cmake --build build -j2
```

### 6.2 Pico Wへの書き込み

`02_wifi_connect` ディレクトリで実行します。

```bash
openocd -f interface/cmsis-dap.cfg \
        -f target/rp2040.cfg \
        -c "adapter speed 1000" \
        -c "program build/wifi_connect.elf verify reset exit"
```

`build/` 内から実行する場合は、ELFのパスを `wifi_connect.elf` に変更します。

### 6.3 シリアル端末

minicomでログを確認します。起動後にWi-Fi接続を開始し、成功するとIPアドレスを定期的に表示します。

## 7. プログラムの処理内容

### 7.1 CYW43初期化

```c
int ret = cyw43_arch_init_with_country(
    CYW43_COUNTRY_JAPAN
);
```

使用する国・地域を日本に設定して、CYW43ドライバとWi-Fiの実行環境を初期化します。初期化に失敗した場合はエラーを表示して終了します。

### 7.2 STAモードの有効化

```c
cyw43_arch_enable_sta_mode();
```

Pico Wを既存のWi-Fiアクセスポイントに接続するクライアントとして動作させます。この時点ではアクセスポイントへの接続はまだ行われていません。

### 7.3 アクセスポイントへの接続

```c
ret = cyw43_arch_wifi_connect_timeout_ms(
    WIFI_SSID,
    WIFI_PASSWORD,
    CYW43_AUTH_WPA2_AES_PSK,
    30000
);
```

| 引数 | 内容 |
| --- | --- |
| `WIFI_SSID` | 接続先ネットワーク名 |
| `WIFI_PASSWORD` | 接続先のパスワード |
| `CYW43_AUTH_WPA2_AES_PSK` | WPA2-AES-PSK認証 |
| `30000` | 接続のタイムアウト期限（30秒） |

同期型APIのため、接続とIPアドレス取得の成功、エラー、またはタイムアウトまで復帰しません。接続に失敗した場合は `cyw43_arch_deinit()` を実行し、異常終了します。

### 7.4 IPアドレスの取得とLED点灯

```c
struct netif *sta = &cyw43_state.netif[CYW43_ITF_STA];

cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
```

`struct netif` はlwIPのネットワークインターフェース管理構造体です。STA側のインターフェースからIPv4アドレスを取得します。

接続成功時にはPico WのオンボードLEDを点灯するようにしています。

### 7.5 IPアドレス表示とポーリング

```c
while (true) {
    printf("IP address: %s\n",
        ip4addr_ntoa(netif_ip4_addr(sta)));

    for (int i = 0; i < 100; i++) {
        cyw43_arch_poll();
        sleep_ms(10);
    }
}
```

| 関数 | 役割 |
| --- | --- |
| `netif_ip4_addr()` | ネットワークインターフェースのIPv4アドレスを参照する |
| `ip4addr_ntoa()` | IPv4アドレスをドット区切りの文字列に変換する |
| `cyw43_arch_poll()` | 保留中の非同期処理を実行する |
| `sleep_ms(10)` | 次のポーリングまで待機する |

100回の10 ms待機で、おおむね1秒ごとにIPアドレスを表示します。実際の表示周期にはポーリングと出力処理の実行時間も加わります。

## 8. 処理フロー

```mermaid
flowchart TD
    A[stdio初期化・起動メッセージ] --> B[CYW43初期化・国設定]
    B --> C{成功?}
    C -- No --> X[エラー終了]
    C -- Yes --> D[STAモード有効化]
    D --> E[Wi-Fi接続・DHCPによるIP取得を待つ]
    E --> F{成功?}
    F -- No --> Y[CYW43終了処理]
    Y --> X
    F -- Yes --> G[STAインターフェース取得・LED点灯]
    G --> H[IPアドレス表示]
    H --> I[Poll処理と10 ms待機を100回]
    I --> H
```

## 9. Pico SDK内部のソースコード調査

### 9.1 STAモード有効化

調査対象：`$PICO_SDK_PATH/src/rp2_common/pico_cyw43_arch/cyw43_arch.c`

`cyw43_arch_enable_sta_mode()` は、ドライバの初期化状態を確認し、`cyw43_wifi_set_up()` をSTAインターフェースに対して呼び出します。

### 9.2 同期型接続APIの呼び出し階層

```text
cyw43_arch_wifi_connect_timeout_ms()
  ├── make_timeout_time_ms()
  └── cyw43_arch_wifi_connect_until()
       └── cyw43_arch_wifi_connect_bssid_until()
            ├── cyw43_arch_wifi_connect_bssid_async()
            │    └── cyw43_wifi_join()
            │         └── cyw43_ll_wifi_join()
            ├── cyw43_tcpip_link_status()
            ├── time_reached()
            ├── cyw43_arch_poll()
            └── cyw43_arch_wait_for_work_until()
```

`cyw43_arch_wifi_connect_timeout_ms()` は相対時間のタイムアウト値を絶対期限に変換します。BSSIDを指定しないAPIではBSSIDに `NULL` を渡します。

内部の `cyw43_arch_wifi_connect_bssid_until()` は、非同期接続を開始し、状態監視、必要な処理の実行、処理要求待ち、タイムアウト判定を繰り返します。

| API内部で確認する状態 | 意味 |
| --- | --- |
| `CYW43_LINK_JOIN` | 接続処理中 |
| `CYW43_LINK_NOIP` | 無線リンクは確立しているがIP未取得 |
| `CYW43_LINK_UP` | IP通信可能な状態 |
| `CYW43_LINK_NONET` | ネットワークが見つからない状態（期限内で再試行） |
| `CYW43_LINK_BADAUTH` | 認証失敗 |
| `CYW43_LINK_FAIL` | 接続失敗 |

### 9.3 非同期接続とドライバの状態管理

調査対象：`$PICO_SDK_PATH/lib/cyw43-driver/src/cyw43_ctrl.c`

`cyw43_wifi_join()` は、STAインターフェースの有効状態と無線チップの準備状態を確認し、低レベルドライバの `cyw43_ll_wifi_join()` を呼び出します。接続要求の発行に成功すると、`wifi_join_state` を `WIFI_JOIN_STATE_ACTIVE` に設定します。

この時点で接続が完了しているとは限りません。ソース中のコメントには、認証、リンク、SSID設定、PSK認証等のイベント通知を待つことが示されています。

### 9.4 async_contextによる実行方式の抽象化

CYW43ドライバは、プラットフォーム依存の排他制御を `CYW43_THREAD_ENTER` と `CYW43_THREAD_EXIT` によって抽象化しています。

```text
CYW43_THREAD_ENTER
  └── cyw43_thread_enter()
       └── async_context_acquire_lock_blocking()
            └── context->type->acquire_lock_blocking(context)
```

`async_context_type_t` は各処理の関数ポインタを保持し、Poll方式、Threadsafe Background方式、FreeRTOS方式に応じて実装を切り替えます。

調査した `async_context_poll.c` ではロックの取得・解放に `noop()` が設定されており、実際の排他制御は行われません。単一コア・単一実行コンテキストからの利用が前提となります。

### 9.5 ポーリングとセマフォ

Poll方式では以下の処理によって、非同期処理の要求と実行を管理しています。

| 関数 | 役割 |
| --- | --- |
| `async_context_poll_requires_update()` | ワーカーの処理要求フラグを設定する |
| `async_context_poll_wake_up()` | セマフォを解放して待機処理に通知する |
| `async_context_poll_poll()` | `async_context_base_execute_once()` を呼び出す |
| `async_context_poll_wait_for_work_until()` | 処理要求または期限までセマフォを待つ |

最後の関数は、次回の時刻指定処理予定時刻と呼び出し側の期限のうち、早い方を待機期限に使用します。

ワーカーは独立したRTOSタスクではなく、実行条件とコールバック関数を管理する処理単位です。ワーカー実行本体、無線イベントの詳細やRTOSへの具体的な統合については今回の調査対象外です。

## 10. SSID・BSSID・周波数帯

| 項目 | 内容 |
| --- | --- |
| SSID | Wi-Fiネットワーク名 |
| BSSID | 個々の無線ネットワークを識別する48ビットの識別子 |
| CHAN | 無線チャンネル番号 |
| FREQ | 中心周波数 |

Linux Mintでアクセスポイント情報を確認できます。

```bash
nmcli -f IN-USE,SSID,BSSID,CHAN,FREQ,SIGNAL dev wifi list
```

実機調査では同一SSIDに対して2.4 GHz（CH 6）と5 GHz（CH 36）の異なるBSSIDが確認されました。Pico Wは2.4 GHz帯に対応しているため、今回の構成では2.4 GHz側への接続が想定されます。Linux Mintは5 GHz側に接続した状態で、Pico Wとのping通信に成功しました。

## 11. 実機動作確認

### 11.1 Wi-Fi接続ログ

2026年12月19日にminicomで確認した出力です（ファームウェア詳細とMACアドレスの表示は省略）。

```text
Pico W Wi-Fi Connection Test
Connecting to Wi-Fi...
connect status: joining
connect status: no ip
connect status: link up
Wi-Fi connected
IP address: 192.168.10.108
IP address: 192.168.10.108
IP address: 192.168.10.108
```

```mermaid
stateDiagram-v2
    [*] --> JOIN: 接続開始
    JOIN --> NOIP: 無線リンク確立
    NOIP --> UP: IPアドレス取得
```

上図は今回観測した正常系の状態遷移です。すべての接続で必ず同一の途中状態を観測できるとは限りません。

### 11.2 pingによるIP通信確認

Linux Mintのターミナルから実行します。

```bash
ping -c 5 192.168.10.108
```

実行時はPico Wに表示されたIPアドレスを指定してください。

実機結果：

```text
5 packets transmitted, 5 received, 0% packet loss, time 4006ms
rtt min/avg/max/mdev = 39.203/81.259/117.291/25.919 ms
```

| 確認項目 | 結果 |
| --- | ---: |
| 送信パケット数 | 5 |
| 受信パケット数 | 5 |
| パケットロス | 0% |
| 最小RTT | 39.203 ms |
| 平均RTT | 81.259 ms |
| 最大RTT | 117.291 ms |

アプリケーションにping応答処理を記述していなくても、lwIPがICMP Echo Requestを処理してEcho Replyを返します。今回のpingは少数パケットによる基本疎通試験であり、通信品質やリアルタイム性を保証するものではありません。

### 11.3 テスト結果

| 確認項目 | 判定 |
| --- | --- |
| ビルド・実機起動 | PASS |
| Wi-Fiドライバ初期化 | PASS |
| アクセスポイント接続 | PASS |
| DHCPによるIPv4アドレス取得 | PASS |
| IPアドレスの繰り返し表示 | PASS |
| ICMP Echoによる疎通 | PASS |

不正なパスワード、アクセスポイント不在、切断後の再接続、長時間連続通信は未確認です。

## 12. TryKernelへの移植に向けた考察

最初はWi-Fi関連APIと `cyw43_arch_poll()` を専用のWi-Fiタスクに集約し、既存のPoll方式を再利用する構成を候補とします。

```text
TryKernel
  ├── UARTタスク
  ├── モータ制御タスク
  ├── 障害物検出タスク
  └── Wi-Fiタスク
       ├── Wi-Fi初期化・接続
       ├── CYW43・lwIPポーリング
       └── 通信状態管理
```

Poll方式はRTOSのタスク間排他を提供しないため、複数タスクから自由にアクセスしない設計が必要です。また、Pico SDKの待機処理、タイマー、割り込み、ポーリング実行時間とTryKernelのタスクスケジューリングが共存できるかを検証する必要があります。

今回の同期接続APIはタイムアウトまで呼び出し元を待たせる構造です。将来は非同期接続APIとRTOSの状態管理を組み合わせ、接続中でも他の処理に影響を与えにくい構成を検討します。

## 13. 開発ロードマップ

| ディレクトリ | テーマ |
| --- | --- |
| `01_wifi_init` | Wi-Fi初期化・LED点滅 |
| `02_wifi_connect` | Wi-Fi接続・IPアドレス取得・ping（本サンプル） |
| `03_wifi_scan` | アクセスポイント検索 |
| `04_udp_echo` | UDP Echo通信 |
| `05_tcp_echo` | TCP Echo通信 |
| `06_wifi_heartbeat` | 通信状態監視 |
| `07_http_server` | HTTPサーバ |

## 14. 参考資料

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [Raspberry Pi Pico Examples](https://github.com/raspberrypi/pico-examples)
- [CYW43 Driver](https://github.com/georgerobotics/cyw43-driver)
- [lwIP](https://savannah.nongnu.org/projects/lwip/)
- [01_wifi_init](../01_wifi_init/)
- [03_wifi_scan](../03_wifi_scan/)

本資料はサンプルの `main.c`、実機ログ、および調査時のSDKソースコードに基づきます。SDKの細部はバージョンによって異なる場合があります。
