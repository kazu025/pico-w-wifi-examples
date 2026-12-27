# 05_tcp_echo — Pico WによるTCP Echo Server

## 1. 概要

Raspberry Pi Pico WとPico SDKを使用し、lwIPのRaw APIによるTCP Echo Serverを実装します。Linux PCからTCP接続を確立し、受信したデータを変更せずに返信します。

前段階の `04_udp_echo` ではUDPによる双方向通信を確認しました。今回はTCPの接続管理、送受信、フロー制御、メモリ管理を学習します。

最終的には、TryKernel 2WDへのWi-Fi機能の組み込みやHeartbeatによる通信状態監視につなげるための基礎実験です。

## 2. 学習項目

- TCPサーバの起動、3-way handshake、データ受信とEcho返信
- 接続待ち用PCBと通信用PCBの違い
- lwIP Raw APIとコールバック関数
- pbufチェーン、TCPセグメント、固定メモリプール
- 受信ウィンドウと送信バッファの管理
- 未処理データの保留と再処理
- 正常切断と強制切断

まずは基本APIの役割と実機動作を理解することを目標とします。後半の内部実装調査は、必要になったときに読み返すための資料です。

## 3. 開発環境・通信仕様

| 項目 | 内容 |
| --- | --- |
| ボード | Raspberry Pi Pico W（RP2040、CYW43439） |
| ホスト | Linux Mint（yellmint） |
| SDK | Pico SDK 2.2.0（前段階から継続使用した環境） |
| 言語 | C |
| ビルド | CMake、arm-none-eabi-gcc |
| 書き込み | CMSIS-DAP、OpenOCD |
| ログ確認 | minicom |
| 通信試験 | netcat（nc） |
| ネットワークスタック | lwIP Raw API |
| OS | NO_SYS=1（OSなし） |
| CYW43動作方式 | Poll方式 |
| プロトコル | TCP/IPv4 |
| サーバポート | 5000 |
| IPアドレス | DHCPによる取得 |

本サンプルはローカルネットワーク内での学習用です。認証機能や暗号化通信（TLS）は実装していません。インターネットへ直接公開しないでください。

## 4. ファイル構成

```text
05_tcp_echo/
├── CMakeLists.txt
├── lwipopts.h
├── main.c
├── wifi_config.example.h
├── wifi_config.h          # ローカル設定、Git管理対象外
└── README.md
```

`04_udp_echo` のCMake設定とWi-Fi設定を流用し、ビルドターゲットを `tcp_echo` に変更します。

Wi-Fi接続情報が未設定の場合は、以下で設定ファイルを作成します。

```bash
cp -n wifi_config.example.h wifi_config.h
```

`wifi_config.h` の `WIFI_SSID` と `WIFI_PASSWORD` を実際の接続先に合わせて編集します。

実際のSSID、パスワードを含む `wifi_config.h` やビルド成果物はGitに登録しません。公開用の `wifi_config.example.h` にはプレースホルダだけを記載します。

## 5. ビルド・書き込み

`05_tcp_echo` ディレクトリで以下を実行します。

```bash
echo "$PICO_SDK_PATH"
cmake -S . -B build -DPICO_BOARD=pico_w
cmake --build build -j2
```

OpenOCDを用いてPico Wに書き込みます。

```bash
openocd -f interface/cmsis-dap.cfg \
        -f target/rp2040.cfg \
        -c "adapter speed 1000" \
        -c "program build/tcp_echo.elf verify reset exit"
```

minicomで起動ログとIPアドレスを確認します。通信試験では、その時点で取得したIPアドレスを使用してください。

## 6. lwIPの主要設定

前段階のUDPサンプルから引き継いだ設定と、今回追加したTCP設定です。

| 設定 | 値 | 意味 |
| --- | ---: | --- |
| NO_SYS | 1 | OSなし |
| LWIP_NETCONN | 0 | Netconn APIを無効化 |
| LWIP_SOCKET | 0 | Socket APIを無効化 |
| MEM_ALIGNMENT | 4 | メモリアラインメント |
| MEM_SIZE | 8192 | lwIP内部ヒープサイズ（バイト） |
| LWIP_IPV4 | 1 | IPv4を有効化 |
| LWIP_ETHERNET / LWIP_ARP | 1 | Ethernet・ARP処理 |
| LWIP_ICMP | 1 | pingなどのICMP通信 |
| LWIP_UDP / LWIP_TCP | 1 | UDP・TCP通信 |
| LWIP_DHCP / LWIP_DNS | 1 | DHCP・DNS |
| LWIP_NETIF_TX_SINGLE_PBUF | 1 | 単一pbufでの送信を要求する設定 |
| TCP_MSS | 1460 | TCP最大セグメントサイズの設定 |
| TCP_WND | 2920 | 受信ウィンドウ |
| TCP_SND_BUF | 2920 | 送信バッファ容量 |

今回追加したTCP設定：

```c
#define TCP_MSS      1460
#define TCP_WND      (2 * TCP_MSS)
#define TCP_SND_BUF  TCP_WND
```

通常のEthernet MTU 1500バイトからIPv4基本ヘッダ20バイトとTCP基本ヘッダ20バイトを引くと、1460バイトになります。実際の送信MSSは接続相手との交渉や経路、TCPオプションなどにより変わります。

今回は受信データをまとめて送信キューに登録する学習用構成です。TCP設定値は性能を最適化した値ではありません。

## 7. プログラムの基本構造

### 7.1 Wi-Fi初期化

```text
stdio_init_all()
    ↓
cyw43_arch_init()
    ↓
cyw43_arch_enable_sta_mode()
    ↓
cyw43_arch_wifi_connect_timeout_ms()
    ↓
IPアドレス表示
    ↓
tcp_server_init()
    ↓
cyw43_arch_poll() を繰り返す
```

Wi-Fi接続にはWPA2-AES-PSK認証を使用し、タイムアウトを30秒とします。CYW43とlwIPを初期化してからSTAモードを有効にし、アクセスポイントへ接続します。

メインループでは以下のようにポーリングを継続します。

```c
while (true) {
    cyw43_arch_poll();
    sleep_ms(1);
}
```

Poll方式ではネットワークイベントやタイマ処理を進めるために、この呼び出しを継続することが重要です。

### 7.2 サーバ起動

```mermaid
flowchart TD
    A["tcp_new(): PCB確保"] --> B["tcp_bind(): ポート5000を設定"]
    B --> C["tcp_listen(): 接続待ちPCBに変更"]
    C --> D["tcp_accept(): 接続受付コールバックを登録"]
    D --> E["クライアントからの接続を待つ"]
```

`tcp_bind(pcb, IP_ADDR_ANY, TCP_PORT)` により、任意のローカルIPv4アドレスのポート5000を使用します。

`tcp_listen()` は成功すると、元のPCBを解放して新しい接続待ち用PCBを返します。失敗時には元のPCBが残るため、戻り値は別の変数で受け取ります。

```c
listen_pcb = tcp_listen(pcb);

if (listen_pcb == NULL) {
    tcp_close(pcb);
    return -1;
}

tcp_accept(listen_pcb, tcp_accept_callback);
```

### 7.3 クライアント接続

```mermaid
sequenceDiagram
    participant PC as Linux PC
    participant W as Pico W
    PC->>W: SYN
    Note over W: 通信用PCBを確保 (SYN_RCVD)
    W-->>PC: SYN + ACK
    PC->>W: ACK
    Note over W: ESTABLISHED
    Note over W: tcp_accept_callback()
    PC->>W: Hello Pico W
    Note over W: tcp_recv_callback()
    W-->>PC: Hello Pico W
```

TCPでは3-way handshakeで接続を確立してから通常のデータ通信を行います。

接続受付コールバックに渡される `newpcb` は、クライアントとの通信用PCBです。

```c
tcp_recv(newpcb, tcp_recv_callback);
```

ここで受信コールバックを登録します。接続待ちPCBはそのまま残り、次のクライアントからの接続要求も待ち受けます。

### 7.4 Echo返信

今回の受信コールバックの主要なデータ処理を示します（異常処理や切断処理の一部は説明のため省略）。

```c
pbuf_copy_partial(p, echo_buf, p->tot_len, 0);

err_t ret = tcp_write(tpcb, echo_buf, p->tot_len,
                      TCP_WRITE_FLAG_COPY);

if (ret == ERR_MEM) {
    return ERR_MEM;
}

/* ERR_OKの場合の処理 */
tcp_recved(tpcb, p->tot_len);
pbuf_free(p);
tcp_output(tpcb);
```

実装では `echo_buf[TCP_WND]` を使用してpbufチェーンを連続領域へコピーし、バッファサイズ超過や送信エラーも処理します。上記は成功経路と再試行の説明用抜粋であり、完全なコールバックは `main.c` を参照してください。

| 関数 | 役割 |
| --- | --- |
| pbuf_copy_partial() | pbufチェーンからデータをコピー |
| tcp_write() | 送信キューにデータを登録 |
| tcp_recved() | データを消費したことをlwIPに通知 |
| pbuf_free() | 受信pbufの参照を解放 |
| tcp_output() | 送信処理を促す |

`TCP_WRITE_FLAG_COPY` を指定するため、登録成功後はアプリケーションのEchoバッファを再利用できます。

`ERR_MEM` を返す場合は受信pbufを解放せず、`tcp_recved()` も実行しません。lwIPが保持して後から受信コールバックを再実行します。

### 7.5 切断処理

受信コールバックに `p == NULL` が通知された場合、相手側の正常な送信終了（FIN）を意味します。

```c
if (p == NULL) {
    printf("TCP client disconnected\n");
    if (tcp_close(tpcb) != ERR_OK) {
        tcp_abort(tpcb);
        return ERR_ABRT;
    }
    return ERR_OK;
}
```

- `tcp_close()`：接続終了を開始する。通常はFINを使用するが、未処理受信データが残る場合などにRSTを送ることもある。
- `tcp_abort()`：接続を強制終了する。
- 終了に成功したPCBをアプリケーションから再参照しない。
- コールバック内で `tcp_abort()` を呼び出した場合は `ERR_ABRT` を返す。

## 8. 実機動作確認

2026年12月26日にPico WとLinux PCの間でTCP接続・13バイト受信・Echo返信を確認しました。

Linux PCから接続します。

```bash
nc -v 192.168.10.108 5000
```

IPアドレスは実験時の値です。DHCPにより変更される場合があります。

接続時に確認したPC側のログ：

```text
Connection to 192.168.10.108 5000 port [tcp/*] succeeded!
```

`Hello Pico W` と入力してEnterを押します。入力は12バイト、改行（LF）を含めると13バイトです。

Echo返信が成功した場合のPC側の表示例（入力行と返信行）：

```text
Hello Pico W
Hello Pico W
```

minicom側で取得したログ：

```text
Connecting to Wi-Fi...
Wi-Fi connected
IP address: 192.168.10.108
TCP Server started
Port: 5000
TCP client connected
TCP received: 13 bytes
TCP echo queued: 13 bytes
```

`TCP echo queued` は送信キューへの登録成功を示します。相手側で実際にEcho返信を受信できたことも確認しました。

| 試験項目 | 結果 |
| --- | --- |
| Wi-Fi接続・IP取得 | OK |
| TCPサーバ起動 | OK |
| Linux PCからのTCP接続 | OK |
| 13バイトの受信 | OK |
| Echoデータの送信キュー登録 | OK |
| Linux PCでEcho返信受信 | OK |
| 多数の同時接続・長時間連続通信 | 未検証 |
| 切断時・メモリ不足時の詳細な回帰試験 | 未検証 |

### 初回起動時の問題と対策

初回の実装では `Pico W TCP Echo Test` を表示した直後に停止しました。

`cyw43_arch_init()` と `cyw43_arch_enable_sta_mode()` が抜けた状態でWi-Fi接続関数を呼び出していたことが原因と考えられます。

両方を追加することでWi-Fi接続とTCPサーバ起動に成功しました。

## 9. UDPとTCPの比較

| 項目 | UDP | TCP |
| --- | --- | --- |
| 通信形式 | データグラム | バイトストリーム |
| 接続確立 | 不要 | 必要 |
| PCB確保 | udp_new() | tcp_new() |
| ポート設定 | udp_bind() | tcp_bind() |
| 接続待ち | なし | tcp_listen() |
| 接続受付通知 | なし | tcp_accept() |
| 受信通知 | udp_recv() | tcp_recv() |
| 送信 | udp_sendto() | tcp_write(), tcp_output() |
| 受信容量の回復通知 | 不要 | tcp_recved() |
| 終了 | udp_remove() | tcp_close(), tcp_abort() |
| 順序・再送の管理 | なし | あり |

TCPはバイトストリームなので、1回の送信が1回の受信や1つのTCPセグメントに対応するとは限りません。Heartbeatやコマンド通信では、固定長、長さフィールド、改行区切りなどのメッセージ境界を別途設計する必要があります。

---

## 10. lwIP内部実装の調査記録（復習用）

以下はPico SDKに含まれるlwIPソースを実際に確認した結果です。版やビルドオプションによって定義や実装は異なる場合があります。

### 10.1 3つの基本構造体

```text
tcp_pcb（接続の管理）
  ├── unsent / unacked / ooseq
  │        ↓
  │      tcp_seg（個々のTCPセグメントを管理）
  │        ↓ p
  │      pbuf（ヘッダやデータのバッファ）
  └── refused_data（未消費の受信pbuf）
```

| 構造体 | 役割 |
| --- | --- |
| struct tcp_pcb | TCP接続の状態・送受信・タイマ・コールバック管理 |
| struct tcp_pcb_listen | 接続待ち専用の小さなPCB |
| struct tcp_seg | セグメントとpbufの管理、キュー連結 |
| struct pbuf | データ領域、長さ、次ポインタ、参照カウント |

通常PCBと接続待ちPCBは先頭に `IP_PCB` と `TCP_PCB_COMMON` で共通メンバを配置しています。`union tcp_listen_pcbs_t` により、接続待ちリストの先頭を2種類のポインタ型で扱います。

### 10.2 PCBのメモリプールとリスト

`memp_std.h` と `opt.h` で確認したデフォルト値：

| メモリプール | 要素数（デフォルト） |
| --- | ---: |
| MEMP_NUM_TCP_PCB | 5 |
| MEMP_NUM_TCP_PCB_LISTEN | 8 |
| MEMP_NUM_TCP_SEG | 16 |

これらは固定メモリプール構成での設定値です。各接続が16個のセグメントを専有するわけではなく、プールを共有します。SYN_RCVDやTIME_WAITなどでも通常PCBを使用するため、接続数の実際の上限は通信状況やその他の設定にも依存します。

| リスト | 管理対象 |
| --- | --- |
| tcp_bound_pcbs | bind済み、接続未確立のPCB |
| tcp_listen_pcbs | LISTEN状態 |
| tcp_active_pcbs | 接続確立途中・通信中・切断処理中 |
| tcp_tw_pcbs | TIME_WAIT状態 |

`TCP_REG()` はリスト先頭への挿入、`TCP_RMV()` はリストからの切り離しを行います。後者だけではメモリを解放しません。

`tcp_alloc()` がPCB確保に失敗した場合、保留FINの処理やTIME_WAIT、LAST_ACK、CLOSING状態のPCBの回収を試みます。さらに不足する場合は新規PCBより低い優先度のアクティブPCBのうち、最も低い優先度、同じ優先度なら最も長く非活動のPCBを選びます（`tcp_kill_prio()`）。

TCP優先度のデフォルトは64（範囲1～127）。RTOSのCPU実行優先度とは異なり、PCBリソース管理などで使用します。

### 10.3 接続確立

| 関数 | 主な処理 |
| --- | --- |
| tcp_new() / tcp_alloc() | 通常PCBを確保、初期状態はCLOSED |
| tcp_bind() | ローカルポートの重複確認、boundリスト登録 |
| tcp_listen_with_backlog_and_err() | 接続待ちPCB確保、情報コピー、元のPCB解放 |
| tcp_accept() | 接続待ちPCBのaccept関数ポインタを設定 |
| tcp_listen_input() | SYN受信、新規通信用PCB確保、SYN_RCVD、SYN+ACK送信 |
| tcp_process() | 正常なACK受信でESTABLISHEDへ遷移 |
| TCP_EVENT_ACCEPT | 接続受付コールバックを実行 |

SYNとFINはアプリケーションデータを含まなくてもシーケンス番号を1つ消費します。

デフォルトでは `LWIP_EVENT_API=0`、`LWIP_CALLBACK_API=1` です。今回使用したRaw APIのコールバック方式ではPCB内の関数ポインタを通して通知します。`TCP_LISTEN_BACKLOG` のデフォルトは0で、backlog管理は無効です。

### 10.4 受信データの保留と再処理

`tcp_input()` の `TCP_EVENT_RECV` から受信コールバックが呼ばれます。

- ERR_OK：アプリケーションがデータを受け取った。
- ERR_MEM：受信pbufを解放せずに返し、PCBの `refused_data` で保持する。
- ERR_ABRT：コールバック内で接続を強制終了した。解放済みPCBを参照しない。

`tcp_process_refused_data()` は保留pbufを受信コールバックへ再通知します。再処理は `tcp_fasttmr()`（標準250ms周期）や、新しいセグメントを受信したときの `tcp_input()` で実行されます。

タイマ処理中、コールバックがPCBリストを変更した場合は `tcp_active_pcbs_changed` により探索をやり直します。`last_timer` を使い、同じ周期で処理済みのPCBを重複処理しないようにしています。

### 10.5 受信ウィンドウとフロー制御

| 変数 | 意味 |
| --- | --- |
| rcv_nxt | 次に期待するシーケンス番号 |
| rcv_wnd | 現在の受信可能容量 |
| rcv_ann_wnd | 相手へ通知するウィンドウ |
| rcv_ann_right_edge | 相手に通知済みの右端 |

データ受信時は `rcv_wnd` が減少し、アプリケーションが `tcp_recved()` を呼ぶと増加します。

```text
受信ウィンドウ初期値：2920
13バイト受信後     ：2907
tcp_recved(13) 後   ：2920
```

`tcp_recved()` は受信容量を回復する処理であり、pbufのメモリ解放は `pbuf_free()` が担当します。

`tcp_update_rcv_ann_wnd()` は `rcv_nxt + rcv_wnd` でウィンドウ右端を算出します。小さな容量変化のたびに通知を送らないように、通知ウィンドウの拡大と即時ACK送信に別々のしきい値を使用します。

今回の設定、接続時MSS=1460と仮定した場合：
- 通知値拡大の条件：min(TCP_WND/2, pcb->mss) = 1460
- 即時通知しきい値：min(TCP_WND/4, TCP_MSS*4) = 730

後者だけを満たしても、前者によるウィンドウ拡大量が0なら即時更新条件は成立しません。

### 10.6 送信キューとACKによる解放

```mermaid
flowchart TD
    A["tcp_write(): データ登録"] --> B["unsent: 未送信・再送待ち"]
    B --> C["tcp_output(): 送信条件を確認"]
    C --> D["unacked: ACK待ち"]
    D -->|"再送処理"| B
    D -->|"ACK受信"| E["ACK済みセグメント解放"]
    B -->|"過去の送信に対するACK受信"| E
    E --> F["snd_buf / snd_queuelen 回復"]
```

`tcp_write_checks()` は接続状態、`snd_buf`、`snd_queuelen` の上限をチェックします。`tcp_write()` は既存pbufの余裕、pbufの連結、新規セグメントの生成を利用し、準備が成功してからキューと管理情報に反映します。

| 変数 | 意味 |
| --- | --- |
| snd_lbb | 次に登録するデータのシーケンス番号 |
| snd_nxt | 次の新規送信シーケンス番号 |
| lastack | 確認応答済みの位置 |
| snd_buf | 送信バッファの空き容量 |
| snd_queuelen | unsent/unacked内のpbuf数 |
| snd_wnd | 相手の受信ウィンドウ |
| cwnd | 輻輳ウィンドウ |

送信可能範囲は `min(snd_wnd, cwnd)` で決まり、ACK待ちデータもその範囲に含まれます。受信側の容量を守るのがフロー制御、ネットワークの混雑を抑えるのが輻輳制御です。

`tcp_output()` は受信処理中に呼ばれると送信を保留する場合があります。通常の受信処理の最後で `tcp_input_pcb = NULL` としてから改めて `tcp_output(pcb)` を実行します。したがって、ERR_OKやEcho queuedのログだけでは相手側での受信まで保証しません。

ACK受信時には `tcp_free_acked_segments()` が `unacked` と `unsent` の両方からACK済みセグメントを解放します。再送対象がunsentに戻されることがあるためです。

```c
/* tcp_write(): 登録時 */
pcb->snd_buf -= len;

/* tcp_receive(): ACK済みデータ処理後 */
pcb->snd_buf = (tcpwnd_size_t)(pcb->snd_buf + recv_acked);
```

Nagleアルゴリズムは小さなセグメントの送信を抑える仕組みです。再送タイマ（RTO）はACKが来ない場合、Persistタイマは受信ウィンドウ不足による停止が長引く場合などに使用されます。

### 10.7 切断処理

相手からFINを受信するとCLOSE_WAITへ遷移し、受信コールバックにNULLのpbufを通知します。今回のアプリケーションでは `tcp_close()` を呼び出し、通常はFIN送信後LAST_ACKで最後のACKを待ちます。

自分から切断する場合はFIN_WAIT_1、FIN_WAIT_2、TIME_WAITなどを経由することがあります。切断経路により異なります。

`tcp_close_shutdown()` は状態に応じてPCBの解放やFIN送信を選択します。未処理の受信データを残したまま閉じる場合にはRSTを送信する処理も確認しました。

## 11. ソースコードの再調査方法

```bash
cd "$PICO_SDK_PATH/lib/lwip"

# PCB・セグメント
grep -n -A 150 '^struct tcp_pcb {' src/include/lwip/tcp.h
grep -n -A 25 '^struct tcp_pcb_listen {' src/include/lwip/tcp.h
grep -n -A 30 '^struct tcp_seg {' src/include/lwip/priv/tcp_priv.h

# メモリプール・PCB管理
grep -n 'LWIP_MEMPOOL(TCP_' src/include/lwip/priv/memp_std.h
grep -n -A 100 '^tcp_alloc(' src/core/tcp.c
grep -n -A 30 '^#define TCP_REG(' src/include/lwip/priv/tcp_priv.h

# サーバ起動・接続確立
grep -n -A 100 '^tcp_bind(' src/core/tcp.c
grep -n -A 85 '^tcp_listen_with_backlog_and_err(' src/core/tcp.c
grep -n -A 100 '^tcp_listen_input(' src/core/tcp_in.c
grep -n -A 55 'case SYN_RCVD:' src/core/tcp_in.c

# 受信・フロー制御
grep -n -C 15 'TCP_EVENT_RECV(' src/core/tcp_in.c
grep -n -A 65 '^tcp_process_refused_data(' src/core/tcp.c
grep -n -A 40 '^tcp_recved(' src/core/tcp.c

# 送信・ACK
grep -n -A 45 '^tcp_write_checks(' src/core/tcp_out.c
grep -n -A 110 '^tcp_write(' src/core/tcp_out.c
grep -n -A 130 '^tcp_output(' src/core/tcp_out.c
grep -n -A 40 '^tcp_free_acked_segments(' src/core/tcp_in.c
grep -n -C 12 'snd_buf' src/core/tcp_in.c

# 切断
grep -n -A 30 '^tcp_close(' src/core/tcp.c
grep -n -A 90 '^tcp_close_shutdown(' src/core/tcp.c
```

## 12. 結論・次回のテーマ

TCP Echo Serverの実機動作に成功し、接続確立からデータ返信、内部のバッファ管理まで理解を進めました。

特に重要な点は次の5つです。

1. 接続待ちPCBと通信用PCBは別に管理される。
2. TCPでは受信・接続受付をコールバックで処理する。
3. tcp_write()は送信登録、tcp_output()は送信処理を促す。
4. TCPの送信データはACKされるまで保持される。
5. 受信pbufの解放と受信容量の回復は別の処理である。

本サンプルは小規模な学習用Echo実装です。多数のクライアント、大容量・長時間通信、送信キュー逼迫、正常・異常切断についての網羅的な検証は今後の課題です。共有Echoバッファは単一実行コンテキストのPoll方式を前提とします。

次のテーマは `06_wifi_heartbeat` です。定期的な通信とタイムアウト検出の仕組みを実装し、将来的にTryKernel 2WDの通信断時停止へつなげます。Heartbeatの通信方式や周期、タイムアウト値は次段階で検討します。

## 13. ライセンス

本リポジトリの自作サンプルはルートの [MIT License](../LICENSE) を参照してください。Pico SDKおよびlwIPなどの外部ライブラリには、それぞれのライセンスが適用されます。


