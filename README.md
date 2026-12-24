# Pico W Wi-Fi Examples

Raspberry Pi Pico WとPico SDKを使用して、Wi-Fi通信とlwIPの仕組みを段階的に学習するためのサンプル集です。

Step-by-step Pico W Wi-Fi and lwIP examples, with hardware test results and source code analysis for future TryKernel integration.

## 開発目的

Wi-Fi通信を利用するアプリケーションを実装するだけでなく、CYW43ドライバ、lwIPのRaw API、非同期処理、メモリ管理の基本的な仕組みを理解することを目的としています。

最終的には自作・学習用RTOSのTryKernelへWi-Fi通信機能を移植し、2WDロボットの無線操作やHeartbeatによる通信監視につなげる予定です。

## サンプル一覧

| STEP | サンプル | 学習内容 | 状況 |
| --- | --- | --- | --- |
| 01 | [01_wifi_init](./01_wifi_init/) | CYW43初期化・オンボードLED点滅 | 実機確認済み |
| 02 | [02_wifi_connect](./02_wifi_connect/) | Wi-Fi接続、DHCP、ping | 実機確認済み |
| 03 | [03_wifi_scan](./03_wifi_scan/) | アクセスポイント検索、SSID・BSSID・RSSI、コールバック | 実機確認済み |
| 04 | [04_udp_echo](./04_udp_echo/) | UDP Echo、Raw API、PCB・pbufの管理 | 実機確認済み |
| 05 | `05_tcp_echo` | TCP Echo、接続管理 | 開発予定 |
| 06 | `06_wifi_heartbeat` | 通信状態監視・切断検出 | 開発予定 |
| 07 | `07_http_server` | HTTPサーバ | 開発予定 |

各サンプルのREADMEに、実装方法、ビルド手順、実機動作確認結果、SDK内部のソースコード調査を記載しています。未実装のディレクトリはGitHub上に存在しない場合があります。

## 開発環境

| 項目 | 使用環境 |
| --- | --- |
| ボード | Raspberry Pi Pico W |
| MCU | RP2040（Cortex-M0+） |
| 無線チップ | CYW43439 |
| ホストOS | Linux Mint |
| SDK | Pico SDK 2.2.0 |
| 言語 | C |
| ビルド | CMake、arm-none-eabi-gcc |
| デバッガ | Raspberry Pi Debug Probe（CMSIS-DAP） |
| 書き込み | OpenOCD 0.12.0 |
| シリアル端末 | minicom |
| ネットワークスタック | lwIP（Raw API、NO_SYS=1） |
| Wi-Fi動作方式 | Poll方式 |

## ソフトウェア構成

```mermaid
flowchart TD
    A[Application] <--> L[lwIP Raw API]
    A <--> P[Pico SDK CYW43 Architecture]
    P --> C[async_context Poll]
    L <--> D[CYW43 Driver]
    C --> D
    D <--> H[CYW43439]
    H <-->|Wi-Fi| N[Network]
```

この図は主要なソフトウェア層の関係を示す概念図です。Poll方式を使用して非同期処理を進めます。最初は専用のWi-Fiタスクに処理を集約し、TryKernelとの共存方法を検討していく予定です。

## セットアップ

### 1. Pico SDKの準備

Pico SDK、ARMクロスコンパイラ、CMake、OpenOCDをセットアップしてください。Pico SDKをGitから取得した場合は、必要なサブモジュールを初期化します。

```bash
cd /path/to/pico-sdk
git submodule update --init --recursive
export PICO_SDK_PATH="$PWD"
```

この環境変数を設定した状態で、サンプルのディレクトリに移動します。

### 2. Wi-Fi接続情報の設定

Wi-Fi接続を必要とするサンプル（現在は `02_wifi_connect` と `04_udp_echo`）では、各ディレクトリのサンプルヘッダからローカル設定ファイルを作成します。

```bash
cp -n wifi_config.example.h wifi_config.h
```

`wifi_config.h` のSSIDとパスワードを利用環境に合わせて設定します。Pico Wでは2.4 GHz帯に対応したアクセスポイントを使用してください。

実際のSSID・パスワードを記載した `wifi_config.h` はGit管理対象外です。認証情報をソースコード、ビルド生成物、実機ログ、Git履歴などに公開しないよう注意してください。

### 3. ビルド

例えばUDP Echo Serverをビルドする場合は、リポジトリ直下から以下を実行します。

```bash
cd 04_udp_echo
cmake -S . -B build -DPICO_BOARD=pico_w
cmake --build build -j2
```

各サンプルは個別のCMakeプロジェクトです。

### 4. 書き込みと動作確認

```bash
openocd -f interface/cmsis-dap.cfg \
        -f target/rp2040.cfg \
        -c "adapter speed 1000" \
        -c "program build/udp_echo.elf verify reset exit"
```

minicomで起動ログを確認します。UDP試験には、Pico Wに表示されたIPアドレスを指定します。

```bash
nc -u 192.168.10.108 5000
```

上記IPアドレスは開発時の実例です。利用環境によって変わります。その他のサンプルのELFファイル名や試験方法は各READMEを参照してください。

## 実機確認結果

2026年12月24日時点で、以下の基本動作を確認済みです。

| サンプル | 確認結果 |
| --- | --- |
| Wi-Fi初期化 | CYW43初期化、LED点滅、シリアル出力 |
| Wi-Fi接続 | DHCPによるIPアドレス取得、ping 5/5応答（パケットロス0%） |
| Wi-Fiスキャン | 結果通知12件、固有BSSID 7種類 |
| UDP Echo | Wi-Fi接続、UDPポート5000で待受、PCからのデータを返信 |

これらは基本機能の試験結果です。長時間運転、通信遅延、スループット、異常時の動作などの定量評価は今後の課題です。

## ソースコード調査のテーマ

| 調査対象 | 主な学習内容 |
| --- | --- |
| `cyw43_arch` | Wi-Fi初期化、同期・非同期接続API |
| `async_context` | 関数ポインタによる抽象化、Poll方式、処理要求と待機 |
| CYW43スキャン | コールバック登録、ユーザーデータ、状態管理 |
| `udp_pcb` | 制御ブロック、連結リスト、ポートの割り当て |
| `pbuf` | パケットバッファ、チェーン、参照カウンタ、メモリ解放 |

## 今後の展開

1. TCP Echoによる接続型通信の理解
2. Heartbeatによる通信状態の監視
3. HTTPサーバによるWebインターフェースの実験
4. TryKernelへのWi-Fi通信処理の移植

TryKernelでは通信切断時の安全停止、タスク間通信、タイマー・割り込み・排他制御、実行コンテキストについて追加検証する予定です。

## 参考資料・関連プロジェクト

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [Raspberry Pi Pico Examples](https://github.com/raspberrypi/pico-examples)
- [CYW43 Driver](https://github.com/georgerobotics/cyw43-driver)
- [lwIP](https://github.com/lwip-tcpip/lwip)
- [TryKernel RP2040 Console](https://github.com/kazu025/trykernel-rp2040-console)
- [Pico Flash Diagnostics](https://github.com/kazu025/pico-flash-diagnostics)

本リポジトリは学習・実験用です。サンプルの実装と調査結果は使用したSDKのバージョンに依存します。

## License

This project is licensed under the MIT License.
See [LICENSE](./LICENSE) for details.