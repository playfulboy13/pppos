#ifndef __USER_TASK_H
#define __USER_TASK_H

#include "main.h"
// ================= CONFIG =================
#define SENSOR_TOTAL 400

// ================= GLOBAL DATA =================
extern float sensors_rx[SENSOR_TOTAL];   // dữ liệu nhận từ master
extern volatile uint8_t sensors_updated;

extern uint32_t spi_crc_error_count;
extern uint32_t spi_rx_ok_count;
extern uint32_t spi_tx_count;

extern uint32_t spi_rx_bytes_total;
extern uint32_t spi_tx_bytes_total;

extern float spi_rx_mbps;
extern float spi_tx_mbps;

// ================= API =================
void spi_init(void);
void int_gpio_init(void);
void send_int(void);

void spi_task(void *arg);
void task_int_pulse(void *arg);
void sensor_fake_task(void *arg);
void control_relay(uint8_t relay,uint8_t state);
void int_gpio_init(void);
void sensors_init(void);
void spi_debug_task(void *arg);

#endif