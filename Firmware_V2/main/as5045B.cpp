#include "hal.h"
#include "driver/spi_master.h"

// Adjust GPIOs to match your board
#define PIN_NUM_CS      10     // Connect to AS5045B CSn (Pin 11)
#define PIN_NUM_MISO    9     // Connect to AS5045B DO (Pin 9)
#define PIN_NUM_CLK     7    // Connect to AS5045B CLK (Pin 10)

bool AS5045B::valid= false;
int  AS5045B::angle12Bits= 0;

static void as5045b_task(void *)
{
    spi_bus_config_t buscfg = {
        .mosi_io_num = -1,                 // Not used
        .miso_io_num = PIN_NUM_MISO,
        .sclk_io_num = PIN_NUM_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_DISABLED));

    spi_device_interface_config_t devcfg = {
        .mode = 3,                         // CPOL=1 (idle high), CPHA=0 (sample on falling edge)
        .cs_ena_pretrans = 2,              // Hold CS low ~2 CLK cycles before first edge (>500ns)
        .cs_ena_posttrans = 2,             // Hold CS before releasing
        .clock_speed_hz = 200 * 1000,      // 200khz of 1 MHz max per AS5045B datasheet. No need to go fast...
        .spics_io_num = PIN_NUM_CS,
        .queue_size = 1,
    };
    spi_device_handle_t spi;
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &devcfg, &spi));

    while (true) 
    {
        vTaskDelay(pdMS_TO_TICKS(100));
        uint8_t rx_buf[3] = {0};
        spi_transaction_t t = { .length = 18, .rxlength = 18, .tx_buffer = NULL, .rx_buffer = rx_buf }; // clock 18 bits, 3-wire receive-only (no MOSI)
        if (spi_device_polling_transmit(spi, &t) != ESP_OK) { AS5045B::valid= false; printf("Error reading as5045b\r\n"); continue; }

        // Reconstruct 18-bit MSB-first value from 3 received bytes
        // rx_buf[0] = bits [17:10], rx_buf[1] = bits [9:2], rx_buf[2][7:6] = bits [1:0]
        uint32_t raw24 = ((uint32_t)rx_buf[0] << 16) | ((uint32_t)rx_buf[1] << 8)  | ((uint32_t)rx_buf[2]);
        uint32_t frame18 = (raw24 >> 6) & 0x3FFFF; // to be verified, but the and is most likely not needed...

        if (__builtin_parity(frame18)!=0) { AS5045B::valid= false; printf("Error parity as5045b %5lX\r\n", frame18); continue; };
        int32_t angle = (frame18 >> 6) & 0x0FFF;
        // Bit 4 (0x10): OCF (1 = OK)
        // Bit 3 (0x08): COF (0 = OK)
        // Bit 2 (0x04): LIN (0 = OK)
        // Bits [1:0] (0x03): MagINCn / MagDECn (both 1 = magnetic field out of range)
        int32_t status= (frame18 >> 1) & 0x1F;
        if ((status^0b10000)!=0)  { AS5045B::valid= false; printf("Error status as5045b %2lX %5lX\r\n", status, frame18); continue; };
        AS5045B::angle12Bits= angle;
        //printf("as5045b %ld = %ld deg (status:%lX)\r\n", angle, angle*360/4096, status);
    }
}

void AS5045B::begin() { xTaskCreate(as5045b_task, "AS5045B", 4096, nullptr, 2, nullptr); }
