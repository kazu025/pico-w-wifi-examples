#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

/*
 * スキャン結果通知コールバック
 */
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
        printf("%s%02X",
               i == 0 ? " " : ":",
               (unsigned int)result->bssid[i]);
    }

    printf("\n");

    return 0;
}

int main(void)
{
    unsigned int count = 0;

    stdio_init_all();

    sleep_ms(2000);

    printf("\nPico W Wi-Fi Scan Test\n");

    if (cyw43_arch_init() != 0) {
        printf("CYW43 initialization failed\n");
        return 1;
    }

    cyw43_arch_enable_sta_mode();

    cyw43_wifi_scan_options_t options = {0};

    printf("Scanning...\n\n");

    int ret = cyw43_wifi_scan(
        &cyw43_state,
        &options,
        &count,
        scan_callback
    );

    if (ret != 0) {
        printf("Scan start failed: %d\n", ret);
        cyw43_arch_deinit();
        return 1;
    }

    while (cyw43_wifi_scan_active(&cyw43_state)) {
        cyw43_arch_poll();
        sleep_ms(10);
    }

    printf("\nScan completed\n");
    printf("Scan results: %u\n", count);

    cyw43_arch_deinit();

    return 0;
}