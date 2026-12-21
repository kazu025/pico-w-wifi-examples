#include <stdio.h>
#include <stdbool.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

int main(void)
{
    bool led_on = false;

    stdio_init_all();

    sleep_ms(2000);

    printf("Pico W Wi-Fi Driver Test\n");

    /* Wi-Fi関連機能の初期化 */
    int ret = cyw43_arch_init();

    if (ret != 0) {
        printf("CYW43 initialization failed: %d\n", ret);
        return 1;
    }

    printf("CYW43 initialized successfully\n");

    while (true) {

        /* LED ON/OFF */
        led_on = !led_on;

        /* Wi-FiチップのGPIO制御 */
        cyw43_arch_gpio_put(
            CYW43_WL_GPIO_LED_PIN,
            led_on
        );

        printf("LED: %s\n", led_on ? "ON" : "OFF");

        /* ポーリング処理 */
        for (int i = 0; i < 50; i++) {
            cyw43_arch_poll();  // Wifi関連の処理を実行する。
            
            sleep_ms(10);
        }
    }
}