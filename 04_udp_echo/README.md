# 04_udp_echo — Pico WによるUDP Echo Server

## 1. 概要

Raspberry Pi Pico WとPico SDKを使用し、lwIPのRaw APIによるUDPサーバを実装します。PCから送信したUDPデータを受信し、その内容を変更せず送信元に返信します。

前段階ではWi-Fi初期化、アクセスポイントへの接続、DHCPによるIPアドレス取得、ping、Wi-Fiスキャンを確認しました。本サンプルではアプリケーションデータの双方向通信へ進みます。

将来的なTryKernel 2WDへのWi-Fi通信機能の移植、Heartbeatによる通信状態監視のための基礎実験です。

## 2. 学習項目

- UDP Echo Serverの実装と実機通信試験
- lwIP Raw APIと受信コールバック
- UDP PCB（Protocol Control Block）の生成・登録・管理
- pbuf（Packet Buffer）の構造、連結リスト、参照カウンタ
- lwIPのヒープと固定メモリプール
- 送信先IPアドレス・ポート番号とネットワークインターフェースの選択
- メモリ解放とエラー処理

## 3. 開発環境・通信仕様

| 項目 | 内容 |
| --- | --- |
| ボード | Raspberry Pi Pico W（RP2040、CYW43439） |
| ホスト | Linux Mint（yellmint、N5110） |
| SDK | Pico SDK 2.2.0（前段階の使用環境） |
| 言語 | C |
| ビルド | CMake、arm-none-eabi-gcc |
| 書き込み | CMSIS-DAP、OpenOCD 0.12.0 |
| ログ確認 | minicom |
| 通信試験 | netcat（nc） |
| ネットワークスタック | lwIP |
| API | Raw API（`NO_SYS=1`） |
| CYW43動作方式 | Poll方式 |
| プロトコル | UDP/IPv4 |
| サーバポート | 5000 |
| IPアドレス | DHCPによる取得 |

```mermaid
sequenceDiagram
    participant PC as Linux PC (UDP client)
    participant W as Pico W (UDP port 5000)
    PC->>W: UDP datagram
    Note over W: 受信コールバックで処理
    W-->>PC: 同じデータを送信元へ返信
```

UDPはコネクションレス型の通信であり、TCPのような接続確立や到達保証はありません。本サンプルのEcho返信はアプリケーションレベルの通信確認です。

## 4. ファイル構成

```text
04_udp_echo/
├── CMakeLists.txt
├── lwipopts.h
├── main.c
├── wifi_config.example.h
├── wifi_config.h          # ローカル設定、Git管理対象外
└── README.md
```

`02_wifi_connect` をベースに作成し、CMakeのビルドターゲットを `udp_echo` に変更します。

接続情報が未設定の場合はサンプルヘッダをコピーします。

```bash
cp -n wifi_config.example.h wifi_config.h
```

`wifi_config.h` の `WIFI_SSID` と `WIFI_PASSWORD` を利用環境に合わせて設定します。実際のSSIDやパスワードはGitに登録しないでください。リポジトリ直下の `.gitignore` で `wifi_config.h` と `build/` を除外します。公開用サンプルヘッダにはプレースホルダのみを記述します。

## 5. ビルド・実行方法

`04_udp_echo` ディレクトリで実行します。

```bash
echo "$PICO_SDK_PATH"
cmake -S . -B build -DPICO_BOARD=pico_w
cmake --build build -j2
```

OpenOCDでPico Wに書き込みます。

```bash
openocd -f interface/cmsis-dap.cfg \
        -f target/rp2040.cfg \
        -c "adapter speed 1000" \
        -c "program build/udp_echo.elf verify reset exit"
```

minicomで起動ログとIPアドレスを確認します。通信試験の宛先はそのときPico Wに表示されたIPアドレスを使用します。

## 6. lwIPの設定

今回使用した `lwipopts.h` の主要設定を以下に示します。

| 設定 | 値 | 役割 |
| --- | ---: | --- |
| `NO_SYS` | 1 | OSなしの構成 |
| `LWIP_NETCONN` | 0 | Netconn APIを無効化 |
| `LWIP_SOCKET` | 0 | Socket APIを無効化 |
| `MEM_ALIGNMENT` | 4 | メモリアラインメント |
| `MEM_SIZE` | 8192 | lwIP内部ヒープサイズ |
| `LWIP_IPV4` | 1 | IPv4を有効化 |
| `LWIP_ETHERNET` | 1 | Ethernet処理を有効化 |
| `LWIP_ARP` | 1 | ARPを有効化 |
| `LWIP_ICMP` | 1 | ICMP（pingなど）を有効化 |
| `LWIP_UDP` | 1 | UDPを有効化 |
| `LWIP_TCP` | 1 | TCPを有効化 |
| `LWIP_DHCP` | 1 | DHCPを有効化 |
| `LWIP_DNS` | 1 | DNSを有効化 |
| `LWIP_NETIF_LINK_CALLBACK` | 1 | リンク状態コールバック |
| `LWIP_NETIF_STATUS_CALLBACK` | 1 | インターフェース状態コールバック |
| `LWIP_NETIF_TX_SINGLE_PBUF` | 1 | 送信時に単一pbufを要求する設定 |

`NO_SYS=1` のため、OSを必要とするSocket APIやNetconn APIではなく、Raw APIを使用します。

## 7. プログラムの構成

### 7.1 Wi-Fi接続とメインループ

`main()` では前段階と同じく `cyw43_arch_init_with_country(CYW43_COUNTRY_JAPAN)` で初期化し、STAモードを有効化します。`cyw43_arch_wifi_connect_timeout_ms()` を使用し、WPA2-AES-PSK認証で接続します（タイムアウト値30秒）。

接続成功後にIPアドレス表示、オンボードLED点灯、UDPサーバ初期化を行い、以下のループに入ります。

```c
while (true) {
    cyw43_arch_poll();
    sleep_ms(10);
}
```

10 msは待機時間であり、ポーリングの実行時間を含む厳密な周期ではありません。

### 7.2 UDPサーバ初期化

```c
static int udp_server_init(void)
{
    struct udp_pcb *pcb = udp_new();

    if (pcb == NULL) {
        printf("udp_new failed\n");
        return -1;
    }

    err_t err = udp_bind(pcb, IP_ADDR_ANY, UDP_PORT);

    if (err != ERR_OK) {
        printf("udp_bind failed: %d\n", err);
        udp_remove(pcb);
        return -1;
    }

    udp_recv(pcb, udp_recv_callback, NULL);

    printf("UDP Echo Server started\n");
    printf("Port: %d\n", UDP_PORT);

    return 0;
}
```

| API | 役割 |
| --- | --- |
| `udp_new()` | UDP PCBの確保・初期化 |
| `udp_bind()` | ローカルIPアドレスとポート番号の設定、PCBリストへの登録 |
| `udp_recv()` | 受信コールバックとユーザーデータの登録 |
| `udp_remove()` | UDP PCBの登録解除・解放 |

`IP_ADDR_ANY` を指定してローカルIPアドレスを限定せず、UDPポート5000を使用します。エラー時には確保したPCBを解放します。正常時はPCBをlwIPの管理リストに残し、サーバを継続運転します。

### 7.3 UDP受信コールバック

```c
static void udp_recv_callback(
    void *arg,
    struct udp_pcb *pcb,
    struct pbuf *p,
    const ip_addr_t *addr,
    u16_t port)
{
    (void)arg;

    if (p == NULL) {
        return;
    }

    printf("UDP received: %u bytes\n",
           (unsigned int)p->tot_len);
    printf("From: %s:%u\n", ipaddr_ntoa(addr),
           (unsigned int)port);

    err_t err = udp_sendto(pcb, p, addr, port);

    if (err == ERR_OK) {
        printf("UDP echo sent\n");
    } else {
        printf("UDP send failed: %d\n", err);
    }

    pbuf_free(p);
}
```

| 引数 | 内容 |
| --- | --- |
| `arg` | 登録時に指定したユーザーデータ（今回はNULL） |
| `pcb` | 受信先UDP PCB |
| `p` | 受信pbufまたはpbufチェーンの先頭 |
| `addr` | 送信元IPアドレス |
| `port` | 送信元UDPポート番号 |

`udp_sendto()` に受信時の送信元IPアドレスとポート番号を指定し、受信データをそのまま返信します。アプリケーション側では別のデータ配列へコピーしていませんが、ドライバやlwIP内部でコピーが発生しないことまでは保証しません。

送信の成否にかかわらず `pbuf_free(p)` を呼び出し、受信側が所有する参照を解放します。送信APIが `ERR_OK` を返してもネットワーク上での相手への到達は保証されないため、クライアント側のEcho受信で疎通を判定します。

## 8. 処理フロー

```mermaid
flowchart TD
    A[CYW43初期化・Wi-Fi接続] --> B{成功?}
    B -- No --> Z[エラー終了]
    B -- Yes --> C[udp_new]
    C --> D[udp_bind ポート5000]
    D --> E[udp_recv コールバック登録]
    E --> F[cyw43_arch_poll]
    F --> G{UDP受信?}
    G -- No --> H[10 ms待機]
    G -- Yes --> I[udp_recv_callback]
    I --> J[udp_sendto 送信元へ返信]
    J --> K[送信結果表示・pbuf_free]
    K --> H
    H --> F
```

概念図です。PCB生成やbindの失敗時にも実際のプログラムはエラー処理を行います。

## 9. lwIP内部のソースコード調査

調査対象は `$PICO_SDK_PATH/lib/lwip` です。以下はローカルSDKで確認した実装に基づきます。行番号や詳細はバージョン・ビルド設定により異なります。

### 9.1 UDP PCB（Protocol Control Block）

ファイル：`src/include/lwip/udp.h`（81行付近）、`src/include/lwip/ip.h`（76行付近）

`struct udp_pcb` はUDP通信を管理する構造体です。`IP_PCB` マクロによってIP通信に共通するメンバを先頭に配置し、UDP固有のメンバを続けます。

| メンバ | 役割 |
| --- | --- |
| `IP_PCB` | `local_ip`、`remote_ip`、`netif_idx`、`so_options`、`tos`、`ttl` 等の共通情報 |
| `next` | UDP PCBの単方向リストへのリンク |
| `flags` | UDP制御フラグ |
| `local_port` | ローカルポート番号 |
| `remote_port` | 接続先として設定されたポート番号 |
| `recv` | 受信コールバック関数 |
| `recv_arg` | コールバックのユーザーデータ |

IPアドレスはネットワークバイトオーダー、PCBのポート番号はホストバイトオーダーで保持されます。Raw APIにポート番号5000を渡す際、自分で `htons()` などを使用する必要はありません。

### 9.2 udp_new() — PCB生成

ファイル：`src/core/udp.c`（1223行付近）

```c
pcb = (struct udp_pcb *)memp_malloc(MEMP_UDP_PCB);
```

UDP PCB用のメモリを確保し、`memset()` で初期化してTTL等のデフォルト値を設定します。確保できない場合はNULLを返します。`LWIP_ASSERT_CORE_LOCKED()` は実行コンテキストのチェック用であり、ロック取得処理そのものではありません。

### 9.3 ヒープと固定メモリプール

`src/include/lwip/opt.h` と `src/include/lwip/priv/memp_std.h` を調査しました。

| 設定 | 値 | 根拠 |
| --- | ---: | --- |
| `MEM_SIZE` | 8192 | プロジェクトの `lwipopts.h` |
| `MEMP_NUM_UDP_PCB` | 4 | `opt.h` のデフォルト |
| `MEMP_MEM_MALLOC` | 0 | `opt.h` のデフォルト |
| `PBUF_POOL_SIZE` | 16 | `opt.h` のデフォルト |

プロジェクトの `lwipopts.h` に後者3つの上書き定義はありません。ただし、コンパイラ定義を含む実際のプリプロセス結果までは未確認です。

固定メモリプール構成ではPCBなどの同種・固定サイズの領域を管理し、ヒープでは可変サイズの領域を確保します。UDP PCB用メモリプールの定義は次のとおりです。

```c
LWIP_MEMPOOL(UDP_PCB, MEMP_NUM_UDP_PCB,
             sizeof(struct udp_pcb), "UDP_PCB")
```

PCBの数は通信相手の台数とは異なります。1個の未接続UDP PCBで複数のクライアントに返信できます。また、DHCPなどがUDP PCBを使用する場合もあるため、デフォルトの4個すべてがアプリケーション用とは限りません。

### 9.4 udp_bind() — ポートの設定と連結リストへの登録

ファイル：`src/core/udp.c`（932～1031行付近）

登録済みPCBを検索し、ポート番号0なら空きポートを割り当てます。明示的なポート指定の場合は他PCBとのIPアドレス・ポートの競合を検査します。通常、競合時には `ERR_USE` を返します（再利用オプション等により条件は異なります）。

成功時は `local_ip` と `local_port` を設定し、新規PCBの場合は管理リストの先頭に追加します。

```c
if (rebind == 0) {
    pcb->next = udp_pcbs;
    udp_pcbs = pcb;
}
```

```mermaid
flowchart LR
    H[udp_pcbs] --> N[新規PCB]
    N --> A[既存PCB A]
    A --> B[既存PCB B]
    B --> X[NULL]
```

`rebind` を確認することで登録済みPCBを重複登録しない構造です。連結リストはTryKernelで学習したTCB管理にも共通するデータ構造です。

### 9.5 udp_recv() — コールバック登録

ファイル：`src/core/udp.c`（1162行付近）

```c
pcb->recv = recv;
pcb->recv_arg = recv_arg;
```

受信関数のアドレスとユーザーデータをPCBに保存します。前段階 `03_wifi_scan` で調査した `wifi_scan_cb`、`wifi_scan_env` と同じ設計です。

### 9.6 udp_input() — コールバック実行

ファイル：`src/core/udp.c`（401～409行付近）

受信パケットに対応するPCBが選択され、コールバックが登録されている場合に実行されます。

```c
if (pcb->recv != NULL) {
    pcb->recv(pcb->recv_arg, pcb, p,
              ip_current_src_addr(), src);
} else {
    pbuf_free(p);
    goto end;
}
```

コールバックが登録されている場合、そのコールバックがpbufの解放責任を持ちます。未登録の場合はlwIP側で解放します。

## 10. パケットバッファ（pbuf）

### 10.1 struct pbufの構造

ファイル：`src/include/lwip/pbuf.h`（186行付近）

| メンバ | 役割 |
| --- | --- |
| `next` | 次のpbufへのポインタ |
| `payload` | データへのポインタ |
| `len` | 現在のpbufのデータ長 |
| `tot_len` | 同一パケットの現在以降の連結バッファのデータ長合計 |
| `type_internal` | バッファ種別・確保元 |
| `flags` | 制御フラグ |
| `ref` | 参照カウンタ |
| `if_idx` | 受信インターフェース番号 |

### 10.2 pbuf chain

1つのパケットを複数のpbufで管理できます。説明用に350バイトのデータを100、200、50バイトに分割した場合を以下に示します。

```text
pbuf A                   pbuf B                   pbuf C
len = 100                len = 200                len = 50
tot_len = 350           tot_len = 250            tot_len = 50
next ──────────────────> next ──────────────────> next = NULL
```

単一パケットのチェーンでは次の関係が成り立ちます。

```c
p->tot_len == p->len + (p->next ? p->next->tot_len : 0)
```

今回のコールバックが `p->tot_len` を表示しているのは、最初のバッファの長さだけでなく、UDPデータ全体の長さを表示するためです。`payload` からパケット全体を連続メモリと仮定して直接読み取るのは避け、必要に応じて `pbuf_copy_partial()` 等を使用します。

### 10.3 pbuf_free() — 参照カウンタと連結バッファの解放

ファイル：`src/core/pbuf.c`（729～804行付近）

```c
SYS_ARCH_PROTECT(old_level);
ref = --(p->ref);
SYS_ARCH_UNPROTECT(old_level);
```

参照カウンタの更新はクリティカルセクションで保護されます。保護方式はプラットフォームに依存します。参照数が0になったpbufだけを解放し、その前に次のpbufを保存しておきます。

| 確保元 | 解放関数 |
| --- | --- |
| PBUF_POOL | `memp_free(MEMP_PBUF_POOL, p)` |
| PBUF管理領域のプール | `memp_free(MEMP_PBUF, p)` |
| ヒープ | `mem_free(p)` |
| カスタムpbuf | `custom_free_function(p)` |

途中のpbufの参照数が0にならなければ、そこでチェーンの走査を終了します。

```text
解放前: A(ref=1) -> B(ref=2) -> C(ref=1)
解放後: A(解放済)   B(ref=1) -> C(ref=1)
```

`pbuf_free()` の戻り値は実際に解放したpbufの個数です。この例では1を返します。

## 11. UDP送信経路のソースコード調査

ファイル：`src/core/udp.c`（520行以降）

`udp_sendto()` は引数とIPバージョンの互換性を確認し、明示的にバインドされたネットワークインターフェースがある場合はそれを選択します。それ以外では送信先などから経路を選択します（マルチキャスト等の条件分岐もあります）。

```c
netif = ip_route(&pcb->local_ip, dst_ip);
```

利用可能な送信インターフェースがなければ `ERR_RTE` を返し、選択できた場合は `udp_sendto_if()` またはチェックサム対応版へ処理を渡します。

```text
udp_recv_callback()
  └─ udp_sendto()
       ├─ 引数・IPバージョン確認
       ├─ 送信インターフェース選択
       │    └─ ip_route() 等
       └─ udp_sendto_if() または udp_sendto_if_chksum()
            └─ 下位のUDP/IP送信処理（詳細未調査）
```

`struct netif` はネットワークインターフェースの管理情報です。今回のSTA構成では通常、Wi-Fiのネットワークインターフェースが送信に使用されます。

UDPヘッダ生成、チェックサム計算、ARPやドライバへの送信の詳細は今回の調査範囲外とします。

## 12. 実機動作確認

### 12.1 ビルド結果（2026-12-24）

```text
[100%] Built target udp_echo
```

### 12.2 Pico Wの起動ログ

実際にminicomで確認したログです。

```text
Pico W UDP Echo Test
Connecting to Wi-Fi...
Wi-Fi connected
IP address: 192.168.10.108
UDP Echo Server started
Port: 5000
```

### 12.3 UDP Echo試験

Linux Mintのターミナルで実行します。

```bash
nc -u 192.168.10.108 5000
```

任意の文字列を入力し、同じ内容が返信されることを確認します。終了は `Ctrl+C` です。IPアドレスは実行時に取得したものへ置き換えます。

期待する出力例（実測ログではありません）：

```text
Hello Pico W
Hello Pico W
```

Pico Wでは受信データ長、送信元アドレス・ポート、返信結果が表示される実装です。

実機試験ではEcho返信を確認しました。また、N5110とyellmintを用いた試験でUDP Echoの成功が報告されています。開発・ログ監視用ホストと通信試験用ホストを分ける構成にも活用できます。なお、試験ごとの正確なペイロード、送信元ポート、受信件数のログは記録していません。

### 12.4 テスト結果

| 確認項目 | 判定 |
| --- | --- |
| ビルド | PASS |
| Pico W起動・Wi-Fi接続・IP取得 | PASS |
| UDPサーバ起動（ポート5000） | PASS |
| UDP受信・コールバック処理 | PASS |
| UDP Echo返信（クライアント側受信） | PASS |
| N5110を用いた通信試験 | PASS |
| バイナリデータ・境界値・連続負荷 | 未確認 |
| Wi-Fi切断・再接続 | 未確認 |

この試験は基本疎通確認であり、パケットロス率や通信遅延、長時間の安定性は評価していません。

## 13. TryKernelへの移植に向けた考察

| lwIP | TryKernelでの関連知識 |
| --- | --- |
| UDP PCB | TCBのような制御ブロックによる管理 |
| `udp_pcbs` | 単方向連結リスト |
| 固定メモリプール | 固定サイズの管理領域 |
| 受信コールバック | 関数ポインタ・ユーザーデータの受け渡し |
| pbuf chain・参照カウンタ | データの所有権・寿命管理 |
| `SYS_ARCH_PROTECT()` | クリティカルセクション |

Poll方式はRTOSのタスク間排他を提供しないため、Wi-Fi関連APIを単一の専用タスクに集約する構成が候補です。SDKのタイマー、割り込み、待機処理との共存を検証したうえで、通信コールバックからイベントフラグ等を使って他タスクへ通知する方法を検討します。

TryKernel 2WDの無線操作に応用する際には、UDPの到達保証がないことを踏まえ、Heartbeatの途絶検出、コマンド有効期限、通信切断時の安全停止などの設計が必要です。今回のEcho Server自体にはこれらの機能はありません。

## 14. 今後の開発ロードマップ

| ディレクトリ | 内容 | 状況 |
| --- | --- | --- |
| `01_wifi_init` | Wi-Fi初期化 | 完了 |
| `02_wifi_connect` | Wi-Fi接続・IP通信 | 完了 |
| `03_wifi_scan` | アクセスポイント検索 | 完了 |
| `04_udp_echo` | UDP Echo | 基本動作確認完了 |
| `05_tcp_echo` | TCP Echo | 次回 |
| `06_wifi_heartbeat` | 通信状態監視 | 予定 |
| `07_http_server` | HTTPサーバ | 予定 |

## 15. 参考資料

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [lwIP](https://github.com/lwip-tcpip/lwip)
- [02_wifi_connect](../02_wifi_connect/)
- [03_wifi_scan](../03_wifi_scan/)

本資料は提供された `main.c`、`lwipopts.h`、実機起動ログ、通信成功の報告、およびローカルSDKのソースコード調査を基に作成しました。コード抜粋では読みやすさのため整形し、レビューで提案したログの改行修正を反映しています。Linux上の最新ファイルと再照合したものではありません。
