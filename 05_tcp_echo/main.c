#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "lwip/tcp.h"
#include "lwip/pbuf.h"
#include "lwip/netif.h"

#include "wifi_config.h"

#define TCP_PORT 5000

static uint8_t echo_buf[TCP_WND];
/*
 * TCP receive callback
 */
static err_t tcp_recv_callback(
    void* arg,
    struct tcp_pcb *tpcb,
    struct pbuf* p,
    err_t err)
{
    (void)arg;

    if(err != ERR_OK){
        if(p != NULL){
            pbuf_free(p);
        }
        tcp_abort(tpcb);
        return ERR_ABRT;
    }

    /* Connection closed by clinet */
    if(p == NULL){
        printf("TCP client disconnected\n");

        if(tcp_close(tpcb) != ERR_OK){
            tcp_abort(tpcb);
        return ERR_ABRT;
        }
        return ERR_OK;
    }

    printf("TCP received: %u bytes\n", (unsigned int)p->tot_len);
    
    /* Check receive length */
    if(p->tot_len > sizeof(echo_buf)){
        pbuf_free(p);
        tcp_abort(tpcb);
        return ERR_ABRT;
    }
    /* Copy receved data from pbuf chain */
    pbuf_copy_partial(p, echo_buf, p->tot_len, 0);

    err_t ret = tcp_write(
        tpcb,
        echo_buf,
        p->tot_len,
        TCP_WRITE_FLAG_COPY
    );
    if (ret == ERR_MEM) {
        /* Retry later without freeing pbuf */
        return ERR_MEM;
    }
    if(ret != ERR_OK){
        printf("tcp_write failed: %d\n", ret);
        pbuf_free(p);
        tcp_abort(tpcb);
        return ERR_ABRT;
    }

    printf("TCP echo queued: %u bytes\n",
           (unsigned int)p->tot_len);

    /* Notify lwIP of consumed data */
    tcp_recved(tpcb, p->tot_len);

    /* Release receive buffer */
    pbuf_free(p);

    /* Start TCP output */
    ret = tcp_output(tpcb);

    if (ret != ERR_OK) {
        printf("tcp_output failed: %d\n", ret);
    }

    return ERR_OK;
}

/*
 * TCP accept callback
 */
static err_t tcp_accept_callback(
    void* arg,
    struct tcp_pcb* newpcb,
    err_t err)
{
    (void)arg;

    if (err != ERR_OK || newpcb == NULL) {
        return err != ERR_OK ? err : ERR_VAL;
    }

    printf("TCP client connected\n");

    /* Register receive callback */
    tcp_recv(newpcb, tcp_recv_callback);

    return ERR_OK;
}

/*
 * TCP server initialization
 */
static int tcp_server_init(void){
    struct tcp_pcb* pcb;
    struct tcp_pcb* listen_pcb;

    pcb = tcp_new();
    if(pcb == NULL){
        printf("tcp_new failed\n");
        return -1;
    }

    if(tcp_bind(pcb, IP_ADDR_ANY, TCP_PORT) != ERR_OK){
        printf("tcp_bind failed\n");
        tcp_close(pcb);
        return -1;
    } 

    listen_pcb = tcp_listen(pcb);
    if(listen_pcb == NULL){
        printf("tcp_listen failed\n");
        tcp_close(pcb);
        return -1;
    }

    tcp_accept(listen_pcb, tcp_accept_callback);

    printf("TCP Server started\n");
    printf("Port: %d\n", TCP_PORT);

    return 0;
}

int main(void)
{
    stdio_init_all();

    sleep_ms(2000);

    printf("\nPico W TCP Echo Test\n");
    /* Wi-Fi initialization */
    if (cyw43_arch_init() != 0) {
        printf("Wi-Fi initialization failed\n");
        return 1;
    }

    /* Enable station mode */
    cyw43_arch_enable_sta_mode();

    printf("Connecting to Wi-Fi...\n");

    if(cyw43_arch_wifi_connect_timeout_ms(
        WIFI_SSID,
        WIFI_PASSWORD,
        CYW43_AUTH_WPA2_AES_PSK,
        30000) != 0){
        
        printf("Wi-Fi connect failed\n");
        cyw43_arch_deinit();
        return 1;
    }

    printf("Wi-Fi connected\n");

    if (netif_default != NULL) {
        printf("IP address: %s\n",
               ip4addr_ntoa(
                   netif_ip4_addr(netif_default)));
    }
    
    if (tcp_server_init() != 0) {
        cyw43_arch_deinit();
        return 1;
    }

    while (true) {
        cyw43_arch_poll();
        sleep_ms(1);
    }

    return 0;
}