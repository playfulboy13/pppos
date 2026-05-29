#include "pppos.h"

lte_net_info_t g_lte_net;

static esp_modem_dce_t *dce = NULL;
static volatile bool ppp_up = false;


/* ================= PPP EVENT ================= */
static void on_ip_event(void *arg,
                        esp_event_base_t event_base,
                        int32_t event_id,
                        void *event_data)
{
    if (event_id == IP_EVENT_PPP_GOT_IP)
    {
        ip_event_got_ip_t *event = event_data;

        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("PPP_DEF");

        if (netif)
        {
            update_ppp_info(netif);
        }

        ESP_LOGI(TAG, "PPP GOT IP: %s", g_lte_net.ip);

        ppp_up = true;

        mqtt_app_start();
    }
}

/* ================= POWER ================= */
static void modem_power_on(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << MODEM_PEN),
        .mode = GPIO_MODE_OUTPUT,
    };

    gpio_config(&io);

    gpio_set_level(MODEM_PEN, 1);
    vTaskDelay(pdMS_TO_TICKS(2000));
}

/* ================= MODEM INIT ================= */
static void modem_init_sequence(void)
{
    esp_modem_at(dce, "AT", NULL, 1000);
    vTaskDelay(pdMS_TO_TICKS(300));

    esp_modem_at(dce, "ATE0", NULL, 1000);
    vTaskDelay(pdMS_TO_TICKS(300));

    esp_modem_at(dce, "AT+CPIN?", NULL, 2000);
    vTaskDelay(pdMS_TO_TICKS(300));

    esp_modem_at(dce, "AT+CSQ", NULL, 2000);
    vTaskDelay(pdMS_TO_TICKS(300));

    esp_modem_at(dce, "AT+CREG?", NULL, 2000);
    vTaskDelay(pdMS_TO_TICKS(300));

    esp_modem_at(dce,
                 "AT+CGDCONT=1,\"IP\",\"v-internet\"",
                 NULL,
                 3000);

    vTaskDelay(pdMS_TO_TICKS(500));

    esp_modem_at(dce, "AT+CGATT=1", NULL, 5000);
}

/* ================= HTTP CALLBACK ================= */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    switch (evt->event_id)
    {
        case HTTP_EVENT_ON_DATA:
            printf("%.*s", evt->data_len, (char *)evt->data);
            break;
        default:
            break;
    }
    return ESP_OK;
}

/* ================= HTTP TEST ================= */
static void http_test(void)
{
    ESP_LOGI(TAG, "START HTTP TEST");

    esp_http_client_config_t config = {
        .url = "http://httpbin.org/get",
        .event_handler = http_event_handler,
        .timeout_ms = 10000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);

    esp_err_t err = esp_http_client_perform(client);

    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "HTTP GET OK, status = %d",
                 esp_http_client_get_status_code(client));
    }
    else
    {
        ESP_LOGE(TAG, "HTTP GET FAILED: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
}

void update_ppp_info(esp_netif_t *netif)
{
    esp_netif_ip_info_t ip;

    if (esp_netif_get_ip_info(netif, &ip) == ESP_OK)
    {
        esp_ip4addr_ntoa(&ip.ip, g_lte_net.ip, sizeof(g_lte_net.ip));
        esp_ip4addr_ntoa(&ip.gw, g_lte_net.gw, sizeof(g_lte_net.gw));
        esp_ip4addr_ntoa(&ip.netmask, g_lte_net.netmask, sizeof(g_lte_net.netmask));

        g_lte_net.valid = true;
    }
}

void update_modem_signal(void)
{
    char resp[128] = {0};

    if (esp_modem_at(dce, "AT+CSQ", resp, 2000) == ESP_OK)
    {
        int rssi = -1, ber = -1;

        char *p = strstr(resp, "+CSQ:");
        if (p)
        {
            sscanf(p, "+CSQ: %d,%d", &rssi, &ber);
        }

        if (rssi >= 0)
        {
            g_lte_net.rssi = rssi;
            g_lte_net.ber = ber;
        }
    }
}

void update_network_status(void)
{
    char resp[64] = {0};

    if (esp_modem_at(dce, "AT+CREG?", resp, 2000) == ESP_OK)
    {
        strncpy(g_lte_net.creg, resp, sizeof(g_lte_net.creg) - 1);
    }

    if (esp_modem_at(dce, "AT+CGATT?", resp, 2000) == ESP_OK)
    {
        strncpy(g_lte_net.cgatt, resp, sizeof(g_lte_net.cgatt) - 1);
    }
}

void lte_get_network_info(lte_net_info_t *out)
{
    if (out == NULL) return;

    memcpy(out, &g_lte_net, sizeof(lte_net_info_t));
}

void TaskLTEUpdate(void *pv)
{
    while (1)
    {
        if (ppp_up)
        {
            update_modem_signal();
            update_network_status();
        }

        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

void pppos_init(void)
{
       ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_event_handler_register(IP_EVENT,
                               ESP_EVENT_ANY_ID,
                               &on_ip_event,
                               NULL);

    modem_power_on();

    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_PPP();
    esp_netif_t *netif = esp_netif_new(&cfg);
    esp_netif_set_default_netif(netif);

    esp_modem_dte_config_t dte_config = ESP_MODEM_DTE_DEFAULT_CONFIG();

    dte_config.uart_config.port_num = MODEM_UART;
    dte_config.uart_config.tx_io_num = MODEM_TX;
    dte_config.uart_config.rx_io_num = MODEM_RX;
    dte_config.uart_config.baud_rate = 115200;

    dte_config.uart_config.rx_buffer_size = 8192;
    dte_config.uart_config.tx_buffer_size = 4096;

    esp_modem_dce_config_t dce_config =
        ESP_MODEM_DCE_DEFAULT_CONFIG("v-internet");

    dce = esp_modem_new_dev(
        ESP_MODEM_DCE_GENERIC,
        &dte_config,
        &dce_config,
        netif);

    ESP_LOGI(TAG, "MODEM READY");

    modem_init_sequence();

    ESP_LOGI(TAG, "START PPP...");
    esp_modem_set_mode(dce, ESP_MODEM_MODE_DATA);

    while (!ppp_up)
    {
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    ESP_LOGI(TAG, "PPP READY -> START HTTP");
}