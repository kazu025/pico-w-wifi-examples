# 03_wifi_scan — Pico WによるWi-Fiアクセスポイント検索

## 1. 概要

Raspberry Pi Pico WとPico SDKを使用して、周辺のWi-Fiアクセスポイントを検索するサンプルプログラムです。

`02_wifi_connect` ではアクセスポイントへの接続、DHCPによるIPアドレスの取得、pingによる通信確認を行いました。本サンプルでは、アクセスポイントに接続せずにスキャンを実行し、検出したネットワークの情報をシリアル端末に出力します。

最終的な目的は、CYW43ドライバとlwIPの使い方を段階的に理解し、TryKernelへのWi-Fi機能の移植につなげることです。

## 2. 学習項目

- Wi-Fiアクセスポイントのスキャン
- SSID、BSSID、チャンネル、RSSIの取得
- 非同期APIとポーリング処理
- コールバック関数と関数ポインタ
- `void *` によるユーザーデータの受け渡し
- イベント通知による状態管理と完了判定

## 3. 開発環境

| 項目 | 内容 |
| --- | --- |
| マイコンボード | Raspberry Pi Pico W（RP2040、CYW43439） |
| OS | Linux Mint |
| SDK | Pico SDK 2.2.0（前段階からの使用環境） |
| 言語 | C |
| ビルド | CMake、arm-none-eabi-gcc |
| デバッグ・書き込み | Raspberry Pi Debug Probe（CMSIS-DAP）、OpenOCD 0.12.0 |
| シリアル端末 | minicom |
| Wi-Fiアーキテクチャ | Poll方式（`pico_cyw43_arch_lwip_poll`） |

Pico WのWi-Fiは2.4 GHz帯に対応しています。本サンプルではSSIDやパスワードの設定は不要です。

## 4. ディレクトリ構成

```text
027-WifiSdk/
├── 01_wifi_init/
├── 02_wifi_connect/
├── 03_wifi_scan/
│   ├── CMakeLists.txt
│   ├── lwipopts.h
│   └── main.c
├── 04_udp_echo/
├── 05_tcp_echo/
├── 06_wifi_heartbeat/
└── 07_http_server/
```

本サンプルは `01_wifi_init` をベースとし、ビルドターゲットを `wifi_scan` に変更しています。`build/` は生成物のためGitの管理対象から除外することを推奨します。

## 5. ビルド・実機実行

### 5.1 ビルド

Pico SDKをセットアップし、`PICO_SDK_PATH` が設定されていることを確認します。

```bash
echo "$PICO_SDK_PATH"
cd 03_wifi_scan
cmake -S . -B build -DPICO_BOARD=pico_w
cmake --build build -j2
```

### 5.2 OpenOCDによる書き込み

`03_wifi_scan` ディレクトリで、以下のコマンドを実行します。

```bash
openocd -f interface/cmsis-dap.cfg \
        -f target/rp2040.cfg \
        -c "adapter speed 1000" \
        -c "program build/wifi_scan.elf verify reset exit"
```

### 5.3 ログの確認

minicomを起動し、使用しているシリアルポートへ接続します。スキャンは起動時に1回実行するため、ログを取り逃した場合は端末を開いた状態でPico Wをリセットします。

## 6. プログラムの構成

### 6.1 使用する主なAPI

| API | 役割 |
| --- | --- |
| `cyw43_arch_init()` | CYW43ドライバと実行環境の初期化 |
| `cyw43_arch_enable_sta_mode()` | ステーションモードの有効化 |
| `cyw43_wifi_scan()` | コールバックの登録と非同期スキャン開始 |
| `cyw43_wifi_scan_active()` | スキャン実行状態の確認 |
| `cyw43_arch_poll()` | 保留中の非同期処理の実行 |
| `cyw43_arch_deinit()` | CYW43実行環境の終了処理 |

### 6.2 スキャンの開始

```c
unsigned int count = 0;
cyw43_wifi_scan_options_t options = {0};

int ret = cyw43_wifi_scan(
    &cyw43_state,
    &options,
    &count,
    scan_callback
);
```

| 引数 | 内容 |
| --- | --- |
| `&cyw43_state` | CYW43ドライバ管理構造体のアドレス |
| `&options` | ゼロ初期化したスキャン条件 |
| `&count` | コールバックへ渡すユーザーデータ |
| `scan_callback` | スキャン結果を通知する関数のアドレス |

戻り値が0であっても、スキャンが完了したわけではありません。スキャン開始要求が正常に処理されたことを示します。

### 6.3 コールバック関数

```c
static int scan_callback(void *env,
                         const cyw43_ev_scan_result_t *result)
{
    unsigned int *count = env;

    if (result == NULL) {
        return 0;
    }

    (*count)++;

    printf("SSID: %-32.*s ",
           (int)result->ssid_len,
           (const char *)result->ssid);

    printf("CH: %2u  RSSI: %4d dBm  ",
           (unsigned int)result->channel,
           (int)result->rssi);

    printf("BSSID:");
    for (int i = 0; i < 6; i++) {
        printf("%s%02X", i == 0 ? " " : ":",
               (unsigned int)result->bssid[i]);
    }
    printf("\n");

    return 0;
}
```

`env` にはスキャン開始時に渡した `&count` が設定されます。コールバックで `(*count)++` を実行するたびに、呼び出し元の変数が更新されます。

SSIDは文字列の終端が保証されない場合に備えて、`ssid_len` を使用して出力長を制限しています。

コールバックへ渡すユーザーデータは、スキャン終了まで有効なメモリを指している必要があります。また、結果構造体のポインタを後で利用する場合は、必要な情報を自身のバッファにコピーします。

### 6.4 スキャン実行中のポーリング

```c
while (cyw43_wifi_scan_active(&cyw43_state)) {
    cyw43_arch_poll();
    sleep_ms(10);
}
```

Poll方式では、アプリケーションが `cyw43_arch_poll()` を繰り返し呼び出すことで非同期処理を進めます。スキャン完了後にループを抜け、検出結果の通知件数を表示します。

10 msは今回の学習用の待機時間であり、処理周期や応答時間を厳密に保証する値ではありません。

### 6.5 処理フロー

```mermaid
flowchart TD
    A[CYW43初期化・STAモード有効化] --> B[非同期スキャン開始]
    B --> C{開始成功?}
    C -- No --> E[エラー処理・終了]
    C -- Yes --> D{スキャン実行中?}
    D -- Yes --> F[cyw43_arch_poll]
    F --> G[結果イベントがあればコールバック実行]
    G --> H[10 ms待機]
    H --> D
    D -- No --> I[通知件数表示・終了処理]
```

## 7. Pico SDK内部のソースコード調査

### 7.1 スキャン開始とコールバック登録

調査対象：`$PICO_SDK_PATH/lib/cyw43-driver/src/cyw43_ctrl.c`

`cyw43_wifi_scan()` ではインターフェースと無線チップの動作状態を確認した後、以下の処理を行います（調査時の597～603行付近）。

```c
self->wifi_scan_state = 1;
self->wifi_scan_env = env;
self->wifi_scan_cb = result_cb;

ret = cyw43_ll_wifi_scan(&self->cyw43_ll, opts);
```

`cyw43_t` 構造体にスキャン状態、ユーザーデータのポインタ、コールバックの関数ポインタを保存し、低レベルドライバにスキャンを要求します。

```text
cyw43_state (cyw43_t)
  wifi_scan_state = 1
  wifi_scan_env   ───→ main()内のcount
  wifi_scan_cb    ───→ scan_callback()
```

### 7.2 スキャン結果イベントの処理

同じ `cyw43_ctrl.c` のイベント処理部分（調査時の340～351行付近）では、`CYW43_EV_ESCAN_RESULT` イベントを判定し、スキャン実行中に次の処理を行います。

| イベント内のstatus | 処理内容 |
| ---: | --- |
| 8 | 途中結果。登録されたコールバックを呼び出す |
| 0 | 完了通知。`wifi_scan_state` を2に変更する |

途中結果の通知時に実行される関数ポインタ呼び出しは以下です。

```c
int ret = self->wifi_scan_cb(
    self->wifi_scan_env,
    &ev->u.scan_result
);
```

本サンプルでは実質的に `scan_callback(&count, &ev->u.scan_result)` が呼び出されます。調査したSDKソースでは、コールバックが非ゼロを返した場合のスキャン中断処理はTODOとなっています。

### 7.3 スキャン完了の確認

調査対象：`$PICO_SDK_PATH/lib/cyw43-driver/src/cyw43.h`（調査時の328行付近）

```c
static inline bool cyw43_wifi_scan_active(cyw43_t *self) {
    return self->wifi_scan_state == 1;
}
```

| `wifi_scan_state` | 本サンプルで確認した意味 |
| ---: | --- |
| 1 | スキャン実行中 |
| 2 | 完了イベント受信後 |

完了イベントで状態が2になると、`cyw43_wifi_scan_active()` がfalseを返し、main()のwhileループを終了します。なお、非実行状態一般を返すAPIであり、falseだけで異常のない完了を保証するものではありません。

### 7.4 非同期処理の関係

```mermaid
sequenceDiagram
    participant M as main.c
    participant D as CYW43 Driver
    participant W as CYW43439
    M->>D: cyw43_wifi_scan()
    Note over D: 状態=1、コールバック・env登録
    D->>W: スキャン要求
    D-->>M: 開始要求の結果
    loop スキャン実行中
        M->>D: cyw43_arch_poll()
        W-->>D: 途中結果イベント（status=8）
        D->>M: scan_callback(env, result)
        Note over M: 結果表示、count++
    end
    M->>D: cyw43_arch_poll()
    W-->>D: 完了イベント（status=0）
    Note over D: 状態=2
    M->>D: cyw43_wifi_scan_active()
    D-->>M: false
```

この図は調査結果に基づく概念図です。無線チップからドライバへの詳細なイベント受信経路やポーリング内部のワーカー処理は、今回の調査対象外としました。

## 8. Wi-Fiスキャン結果の各項目

| 項目 | 意味 |
| --- | --- |
| SSID | Wi-Fiネットワーク名（最大32バイト） |
| BSSID | 個々の無線ネットワークを識別する48ビットの識別子 |
| CH | Wi-Fiチャンネル番号 |
| RSSI | 受信信号強度。本サンプルではdBmで表示 |

同じSSIDでもBSSIDが異なる場合があります。また、RSSIはdBmの値が大きい（負の値が0に近い）ほど強い受信信号を示します。ただし、RSSIだけで通信品質を判断することはできません。

今回検出したチャンネルは1、6、11で、対応する中心周波数は2412、2437、2462 MHzです。

## 9. 実機動作確認

### 9.1 minicomによる確認結果

実機でスキャンを実行し、12件の結果通知と7種類のBSSIDを確認しました。以下は公開用にSSIDとBSSIDを置き換えた結果の集計です。チャンネル、RSSI、通知回数は実測値です。

| SSID（匿名化） | CH | RSSI (dBm) | 結果通知件数 |
| --- | ---: | --- | ---: |
| AP-A | 1 | -60 ～ -58 | 3 |
| AP-B | 1 | -86 | 1 |
| AP-C（検証用ルーター） | 6 | -48 ～ -47 | 3 |
| AP-D | 6 | -79 | 1 |
| （空欄） | 6 | -78 | 1 |
| AP-E | 6 | -90 | 1 |
| AP-F | 11 | -89 ～ -88 | 2 |
| 合計（7種類のBSSID） | | | 12 |

スキャン終了時の実機出力：

```text
Scan completed
Scan results: 12
```

同一BSSIDを複数回検出しているため、通知件数12と固有BSSID数7は異なります。本プログラムは重複排除を行わず、通知された結果をそのまま表示します。SSIDが空欄の結果も1種類検出しましたが、その原因までは調査していません。

### 9.2 Linux Mintとの比較

Linux Mintで以下のコマンドを実行することで、同じ環境のアクセスポイント情報を確認できます。

```bash
nmcli -f IN-USE,SSID,BSSID,CHAN,FREQ,SIGNAL dev wifi list
```

前段階でLinux Mintから確認した検証用ルーターの2.4 GHz側（CH 6）のBSSIDと、今回Pico Wが検出したBSSIDが一致しました。5 GHz側（CH 36）はPico Wのスキャン結果には現れませんでした。

`nmcli` のSIGNAL（0～100）とPico WのRSSI（dBm）は指標が異なるため、数値を直接比較しません。

### 9.3 テスト結果

| 確認項目 | 結果 |
| --- | --- |
| ビルド | PASS |
| CYW43初期化 | PASS |
| スキャン開始 | PASS |
| コールバックによる結果通知 | PASS |
| SSID・BSSID・CH・RSSIの表示 | PASS |
| スキャン完了とループ終了 | PASS |
| Linux Mintで確認した検証用APとのBSSID一致 | PASS |

基本動作の確認結果であり、異常系、長時間連続動作、スキャン時間の計測は未実施です。

## 10. TryKernelへの移植に向けた考察

CYW43ドライバは、処理開始要求と結果通知を分離した非同期APIを提供しています。ドライバはアプリケーションの処理の詳細を知らず、関数ポインタを介して結果を通知します。

TryKernelに移植する場合は、Wi-Fi関連APIとポーリング処理を専用タスクに集約する方法を候補とします。

```text
TryKernel
  ├── UARTタスク
  ├── モータ制御タスク
  ├── 障害物検出タスク
  └── Wi-Fiタスク
       ├── CYW43への処理要求
       ├── cyw43_arch_poll()
       ├── コールバック処理
       └── 状態管理・結果通知
```

コールバック内の処理は短時間にし、必要に応じて他タスクとの通信にキューやイベントフラグを使用する構成が考えられます。Poll方式の排他制御は実質的なロックを行わないため、複数タスクから無秩序にドライバへアクセスしない設計が必要です。SDKのタイマー・割り込み・待機処理とTryKernelの共存方法は今後検討します。

## 11. 今後の改善項目

- BSSIDによる重複排除とRSSIの集計
- スキャンのタイムアウト・異常終了検出
- 周期的なスキャンと結果の保存
- TryKernelとの統合時の実行コンテキスト・排他制御の検証

本サンプルは基本動作を理解するための学習用プログラムであり、継続運用向けの異常処理は実装していません。

## 12. 開発ロードマップ

| ディレクトリ | テーマ | 状況 |
| --- | --- | --- |
| `01_wifi_init` | Wi-Fi初期化・LED点滅 | 完了 |
| `02_wifi_connect` | Wi-Fi接続・IPアドレス取得・ping | 完了 |
| `03_wifi_scan` | Wi-Fiスキャン | 完了（基本動作） |
| `04_udp_echo` | UDP Echo通信 | 次回 |
| `05_tcp_echo` | TCP Echo通信 | 予定 |
| `06_wifi_heartbeat` | 通信状態監視 | 予定 |
| `07_http_server` | HTTPサーバ | 予定 |

## 13. 参考資料

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [Raspberry Pi Pico Examples — Wi-Fi Scan](https://github.com/raspberrypi/pico-examples/tree/master/pico_w/wifi/wifi_scan)
- [CYW43 Driver](https://github.com/georgerobotics/cyw43-driver)
- [01_wifi_init](../01_wifi_init/)
- [02_wifi_connect](../02_wifi_connect/)

SDKのソースコード抜粋は調査時のローカル環境に基づきます。SDKやサブモジュールのバージョンによって関数の実装や行番号が異なる場合があります。
