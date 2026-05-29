#include "user_task.h"

#include <string.h>
#include <stdio.h>

#include "driver/spi_slave.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#define TAG "SPI"

// ================= PIN =================
#define PIN_MISO 19
#define PIN_MOSI 23
#define PIN_SCLK 18
#define PIN_CS   5
#define PIN_INT  14

// ================= CONFIG =================
#define SENSOR_TOTAL 400
#define PAYLOAD_SIZE (SENSOR_TOTAL * sizeof(float))
#define PACKET_SIZE  (4 + PAYLOAD_SIZE + 1)

// ================= BUFFER =================
static uint8_t txBuf[PACKET_SIZE] __attribute__((aligned(4)));
static uint8_t rxBuf[PACKET_SIZE] __attribute__((aligned(4)));

// ================= DATA =================
float sensors_work[SENSOR_TOTAL];
float sensors_snapshot[SENSOR_TOTAL];
float sensors_rx[SENSOR_TOTAL];

volatile uint8_t sensors_updated = 0;

// relay control
volatile uint16_t tx_relay_id;
volatile uint8_t  tx_relay_state;
volatile uint8_t  spi_tx_request = 0;

// ================= LOCK =================
static portMUX_TYPE spinlock = portMUX_INITIALIZER_UNLOCKED;

// ================= DEBUG SPI =================
uint32_t spi_crc_error_count = 0;
uint32_t spi_rx_ok_count = 0;
uint32_t spi_tx_count = 0;

uint32_t spi_rx_bytes_total = 0;
uint32_t spi_tx_bytes_total = 0;
float spi_rx_mbps = 0;
float spi_tx_mbps = 0;

// ================= CRC =================
static uint8_t crc8(uint8_t *d, int len)
{
    uint8_t c = 0;
    for (int i = 0; i < len; i++)
    {
        c ^= d[i];
    }
    return c;
}

// ================= BUILD TX PACKET =================
static void build_packet(void)
{
    txBuf[0] = 0x5A;
    txBuf[1] = 0xA5;

    txBuf[2] = PAYLOAD_SIZE >> 8;
    txBuf[3] = PAYLOAD_SIZE & 0xFF;

    portENTER_CRITICAL(&spinlock);
    memcpy(sensors_snapshot, sensors_work, PAYLOAD_SIZE);
    portEXIT_CRITICAL(&spinlock);

    for (int i = 0; i < SENSOR_TOTAL; i++)
    {
        memcpy(&txBuf[4 + (i * 4)], &sensors_snapshot[i], 4);
    }

    txBuf[PACKET_SIZE - 1] = crc8(txBuf, PACKET_SIZE - 1);
}

// ================= PARSE RX =================
static void parse_rx_packet(void)
{
    if (rxBuf[0] != 0xA5 || rxBuf[1] != 0x5A)
        return;

    uint16_t len = (rxBuf[2] << 8) | rxBuf[3];
    if (len != PAYLOAD_SIZE)
        return;

    if (crc8(rxBuf, PACKET_SIZE - 1) != rxBuf[PACKET_SIZE - 1])
    {
        spi_crc_error_count++;
        ESP_LOGW(TAG, "CRC ERROR | total=%lu", spi_crc_error_count);
        return;
    }

    memcpy(sensors_rx, &rxBuf[4], PAYLOAD_SIZE);
    sensors_updated = 1;

    spi_rx_ok_count++;
    spi_rx_bytes_total += PACKET_SIZE;
}

// ================= SPI INIT =================
void spi_init(void)
{
    spi_bus_config_t buscfg = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .sclk_io_num = PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = PACKET_SIZE
    };

    spi_slave_interface_config_t slvcfg = {
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 3,
        .flags = 0,
    };

    ESP_ERROR_CHECK(
        spi_slave_initialize(VSPI_HOST, &buscfg, &slvcfg, SPI_DMA_CH_AUTO));
}

// ================= SENSOR TASK =================
void sensor_fake_task(void *arg)
{
    TickType_t lastWake = xTaskGetTickCount();

    while (1)
    {
        portENTER_CRITICAL(&spinlock);

        for (int i = 2; i < SENSOR_TOTAL; i++)
        {
            sensors_work[i] += (0.2f + (i * 0.02f));

            if (sensors_work[i] > (200 + i))
            {
                sensors_work[i] = i;
            }
        }

        portEXIT_CRITICAL(&spinlock);

        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(50));
    }
}

// ================= SPI TASK =================
void spi_task(void *arg)
{
    spi_slave_transaction_t t;

    spi_init();

    while (1)
    {
        build_packet();
        spi_tx_count++;

        memset(rxBuf, 0, PACKET_SIZE);
        memset(&t, 0, sizeof(t));

        t.length = PACKET_SIZE * 8;
        t.tx_buffer = txBuf;
        t.rx_buffer = rxBuf;

        esp_err_t ret = spi_slave_transmit(VSPI_HOST, &t, portMAX_DELAY);

        if (ret == ESP_OK)
        {
            spi_tx_bytes_total += PACKET_SIZE;
            parse_rx_packet();
        }
    }
}

// ================= SPI DEBUG TASK =================
void spi_debug_task(void *arg)
{
    uint32_t last_rx = 0;
    uint32_t last_tx = 0;

    uint32_t last_crc = 0;
    uint32_t last_ok  = 0;

    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));

        uint32_t rx = spi_rx_bytes_total;
        uint32_t tx = spi_tx_bytes_total;

        uint32_t rx_diff = rx - last_rx;
        uint32_t tx_diff = tx - last_tx;

        spi_rx_mbps = (rx_diff * 8.0f) / 1e6f;
        spi_tx_mbps = (tx_diff * 8.0f) / 1e6f;

        ESP_LOGI(TAG,
            "SPI STAT | RX=%.3f Mbps | TX=%.3f Mbps | "
            "RX_OK=%lu | CRC_ERR=%lu",
            spi_rx_mbps,
            spi_tx_mbps,
            spi_rx_ok_count - last_ok,
            spi_crc_error_count - last_crc);

        last_rx = rx;
        last_tx = tx;
        last_crc = spi_crc_error_count;
        last_ok  = spi_rx_ok_count;
    }
}

// ================= GPIO INT =================
void int_gpio_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_INT),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = 0,
        .pull_down_en = 0,
        .intr_type = GPIO_INTR_DISABLE
    };

    gpio_config(&io_conf);
    gpio_set_level(PIN_INT, 0);
}

void send_int(void)
{
    gpio_set_level(PIN_INT, 1);
    esp_rom_delay_us(50);
    gpio_set_level(PIN_INT, 0);
}

// ================= RELAY CONTROL =================
void control_relay(uint8_t relay, uint8_t state)
{
    portENTER_CRITICAL(&spinlock);

    sensors_work[0] = (float)relay;
    sensors_work[1] = (float)state;

    portEXIT_CRITICAL(&spinlock);

    send_int();
}

// ================= INIT =================
void sensors_init(void)
{
    portENTER_CRITICAL(&spinlock);
    for (int i = 0; i < SENSOR_TOTAL; i++)
    {
        sensors_work[i] = 0.0f;
    }
    portEXIT_CRITICAL(&spinlock);

    build_packet();
}