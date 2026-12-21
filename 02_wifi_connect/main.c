#include <stdio.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

#include "wifi_config.h"

int main(void){
    stdio_init_all();

    sleep_ms(2000);

    printf("Pico W Wi-Fi Connection Test\n");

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
    
    while(true){
        printf("IP address: %s\n",
            ip4addr_ntoa(netif_ip4_addr(sta)));
        
        for(int i=0; i<100; i++){
            cyw43_arch_poll();
            sleep_ms(10);
        }
    }
}


