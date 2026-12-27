#ifndef LWIPOPTS_H
#define LWIPOPTS_H

/* OS configuration */
#define NO_SYS                     1    // OSを使わない構成
#define LWIP_NETCONN               0    // Netcom API っを無効か
#define LWIP_SOCKET                0    // Socket APIを無効か

/* Memory configuration */
#define MEM_ALIGNMENT              4
#define MEM_SIZE                   8192 // 	lwIP内部ヒープサイズ

/* Network protocols */
#define LWIP_IPV4                  1
#define LWIP_ETHERNET              1
#define LWIP_ARP                   1
#define LWIP_ICMP                  1    // pingなどのICMP通信を有効化
#define LWIP_UDP                   1    // UDP通信を有効化
#define LWIP_TCP                   1    // TCP通信を有効化
#define LWIP_DHCP                  1    // Pアドレスの自動取得を有効化
#define LWIP_DNS                   1

/* Network interface */
#define LWIP_NETIF_LINK_CALLBACK   1
#define LWIP_NETIF_STATUS_CALLBACK 1
#define LWIP_NETIF_TX_SINGLE_PBUF  1

/* TCP configuration */
#define TCP_MSS      1460
#define TCP_WND      (2 * TCP_MSS)
#define TCP_SND_BUF  TCP_WND

#endif