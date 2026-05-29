#ifndef _PPPOS_H
#define _PPPOS_H

#include "main.h"

#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"

#include "esp_http_client.h"

#include "esp_modem_api.h"
#include "esp_modem_config.h"

#define MODEM_UART UART_NUM_1
#define MODEM_TX   GPIO_NUM_17
#define MODEM_RX   GPIO_NUM_16
#define MODEM_PEN  GPIO_NUM_4

typedef struct {
    char ip[16];
    char gw[16];
    char netmask[16];

    int rssi;
    int ber;

    char creg[32];
    char cgatt[16];

    bool valid;
} lte_net_info_t;

extern lte_net_info_t g_lte_net;

void update_ppp_info(esp_netif_t *netif);
void update_modem_signal(void);
void update_network_status(void);
void lte_get_network_info(lte_net_info_t *out);
void pppos_init(void);
void TaskLTEUpdate(void *pv);

#endif
