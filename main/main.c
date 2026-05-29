#include "main.h"

const char *TAG = "PPP_HTTP";

/* ================= APP MAIN ================= */
void app_main(void)
{
    pppos_init();
    int_gpio_init();
    /* delay nhỏ để ổn định IP stack */
    xTaskCreate(spi_task,"spi",4096,NULL,1,NULL);
    xTaskCreate(spi_debug_task,"spi",4096,NULL,1,NULL);
    //vTaskDelay(pdMS_TO_TICKS(2000));
}