#include <math.h>
#include <stdio.h>

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

#define DAC_SPI        spi0

#define GPIO_MISO      16
#define GPIO_CS        17
#define GPIO_SCK       18
#define GPIO_MOSI      19
#define GPIO_SHDN      21

#define DAC_VREF       3.3f

#define SAMPLE_RATE_HZ 1000.0f
#define SAMPLE_STEP_US 1000

#define OUT_LOW_V      0.15f
#define OUT_HIGH_V     2.90f

#define DAC_MAX_CODE   1023u

static inline void dac_chip_select(void)
{
    asm volatile("nop\nnop\nnop");
    gpio_put(GPIO_CS, 0);
    asm volatile("nop\nnop\nnop");
}

static inline void dac_chip_release(void)
{
    asm volatile("nop\nnop\nnop");
    gpio_put(GPIO_CS, 1);
    asm volatile("nop\nnop\nnop");
}

static float clamp_float(float x, float low, float high)
{
    if (x < low) {
        return low;
    }

    if (x > high) {
        return high;
    }

    return x;
}

static uint16_t voltage_to_dac_code(float voltage)
{
    voltage = clamp_float(voltage, 0.0f, DAC_VREF);

    float scaled = voltage * ((float)DAC_MAX_CODE / DAC_VREF);
    int code = (int)lroundf(scaled);

    if (code < 0) {
        code = 0;
    }

    if (code > (int)DAC_MAX_CODE) {
        code = DAC_MAX_CODE;
    }

    return (uint16_t)code;
}

static void write_mcp4912(uint8_t channel, uint16_t code)
{
    code &= DAC_MAX_CODE;

    uint16_t word = 0;

    if (channel) {
        word |= (1u << 15);     // DAC B
    }

    word |= (1u << 13);         // 1x gain
    word |= (1u << 12);         // active mode
    word |= (code << 2);        // 10-bit DAC data

    uint8_t tx_buffer[2] = {
        (uint8_t)(word >> 8),
        (uint8_t)(word & 0xFF)
    };

    dac_chip_select();
    spi_write_blocking(DAC_SPI, tx_buffer, 2);
    dac_chip_release();
}

static float normalized_triangle(float time_s, float period_s)
{
    float phase = fmodf(time_s, period_s) / period_s;

    return (phase < 0.5f)
        ? (2.0f * phase)
        : (2.0f - 2.0f * phase);
}

static float scale_01_to_voltage(float x)
{
    return OUT_LOW_V + x * (OUT_HIGH_V - OUT_LOW_V);
}

static void init_spi_dac(void)
{
    spi_init(DAC_SPI, 1000 * 1000);

    gpio_set_function(GPIO_MISO, GPIO_FUNC_SPI);
    gpio_set_function(GPIO_SCK,  GPIO_FUNC_SPI);
    gpio_set_function(GPIO_MOSI, GPIO_FUNC_SPI);

    spi_set_format(
        DAC_SPI,
        8,
        SPI_CPOL_0,
        SPI_CPHA_0,
        SPI_MSB_FIRST
    );

    gpio_init(GPIO_CS);
    gpio_set_dir(GPIO_CS, GPIO_OUT);
    gpio_put(GPIO_CS, 1);

    gpio_init(GPIO_SHDN);
    gpio_set_dir(GPIO_SHDN, GPIO_OUT);
    gpio_put(GPIO_SHDN, 1);
}

int main(void)
{
    stdio_init_all();
    init_spi_dac();

    absolute_time_t target_time = get_absolute_time();
    float elapsed_s = 0.0f;

    const float center_v = 0.5f * (OUT_HIGH_V + OUT_LOW_V);
    const float amplitude_v = 0.5f * (OUT_HIGH_V - OUT_LOW_V);

    while (true) {
        float sine_time = elapsed_s + 0.5f / SAMPLE_RATE_HZ;

        float sine_v = center_v +
                       amplitude_v * sinf(2.0f * (float)M_PI * 2.0f * sine_time);

        float tri_v = scale_01_to_voltage(
            normalized_triangle(elapsed_s, 1.0f)
        );

        write_mcp4912(0, voltage_to_dac_code(sine_v));
        write_mcp4912(1, voltage_to_dac_code(tri_v));

        elapsed_s += 1.0f / SAMPLE_RATE_HZ;

        target_time = delayed_by_us(target_time, SAMPLE_STEP_US);
        sleep_until(target_time);
    }

    return 0;
}