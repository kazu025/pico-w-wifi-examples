#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "lwip/udp.h"
#include "lwip/pbuf.h"

#include "wifi_config.h"

#define UDP_PORT 5000

static void udp_recv_callback(void* arg, struct udp_pcb* pcb, struct pbuf* p,
    const ip_addr_t *addr, u16_t port);
static int udp_server_init(void);

int main(void){
    stdio_init_all();

    sleep_ms(2000);

    printf("Pico W UDP Echo Test\n");

    /* Wi-Fiドライバ初期化 */
    int ret = cyw43_arch_init_with_country(
        CYW43_COUNTRY_JAPAN
    );

    if(ret != 0){
        printf("CYW43 init failed: %d\n", ret);
        return 1;
    }
    /* Stationモード有効化 */
    cyw43_arch_enable_sta_mode();
    printf("Connecting to Wi-Fi...\n");
   
    /* アクセスポイントへ接続 */
    ret = cyw43_arch_wifi_connect_timeout_ms(
        WIFI_SSID,
        WIFI_PASSWORD,
        CYW43_AUTH_WPA2_AES_PSK,
        30000
    );

    if(ret != 0){
        printf("Wi-Fi connection failed: %d\n", ret);
        cyw43_arch_deinit();
        return 1;
    }
    printf("Wi-Fi connected\n");

    struct netif *sta = &cyw43_state.netif[CYW43_ITF_STA];

    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
    
    printf("IP address: %s\n", ip4addr_ntoa(netif_ip4_addr(sta)));

    if(udp_server_init() != 0){
        cyw43_arch_deinit();
        return 1;
    }


    while(true){
        cyw43_arch_poll();
        sleep_ms(10);
    }
}

static void udp_recv_callback(
    void* arg, 
    struct udp_pcb* pcb, 
    struct pbuf* p,
    const ip_addr_t *addr,
    u16_t port)
{
    (void)arg;
    if(p == NULL){
        return;
    }

    printf("UDP received: %u bytes\n", (unsigned int)p->tot_len);
    printf("From: %s:%u\n", ipaddr_ntoa(addr), (unsigned int)port);

    err_t err = udp_sendto(pcb, p, addr, port);

    if(err == ERR_OK){
        printf("UDP echo sent\n");
    } else {
        printf("UDP send failed: %d\n", err);
    }
    pbuf_free(p);
}

static int udp_server_init(void){
    struct udp_pcb* pcb = udp_new();

    if(pcb == NULL){
        printf("udp_new failed\n");
        return -1;
    }

    err_t err = udp_bind(pcb, IP_ADDR_ANY, UDP_PORT);

    if(err != ERR_OK){
        printf("udp_bind failed: %d\n", err);
        udp_remove(pcb);
        return -1;
    }
    udp_recv(pcb, udp_recv_callback, NULL);
    printf("UDP Echo Server started\n");
    printf("Port: %d\n", UDP_PORT);

    return 0;
}

