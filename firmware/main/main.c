/* AD8232 heart-rate monitor for ESP32 (ESP-IDF v5).
 *
 * gptimer ISR (250 Hz) -> sampling task (ADC + electrode pins) -> queue
 *                      -> processing task (filters, R-peak detector, UART)
 */
#include <stdio.h>
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ecg.h"
#include "ring_buffer.h"

#define PIN_LO_PLUS   GPIO_NUM_32       /* AD8232 LO+                   */
#define PIN_LO_MINUS  GPIO_NUM_33       /* AD8232 LO-                   */
#define ADC_CH        ADC_CHANNEL_6     /* GPIO34, AD8232 OUTPUT        */
#define MAINS_HZ      50.0f

static ring_buffer_t queue;
static TaskHandle_t sampler, processor;
static adc_oneshot_unit_handle_t adc;

static bool IRAM_ATTR on_tick(gptimer_handle_t t, const gptimer_alarm_event_data_t *ev, void *arg)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(sampler, &woken);
    return woken == pdTRUE;
}

/* High priority and short, so the sample spacing stays even. */
static void sampling_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdFALSE, portMAX_DELAY);
        int raw = 0;
        sample_t s;
        esp_err_t err = adc_oneshot_read(adc, ADC_CH, &raw);
        s.raw = (uint16_t)raw;
        s.lead_off = err != ESP_OK || gpio_get_level(PIN_LO_PLUS) || gpio_get_level(PIN_LO_MINUS);
        rb_push(&queue, s);
        xTaskNotifyGive(processor);
    }
}

static void processing_task(void *arg)
{
    static ecg_t ecg;
    bool was_off = true;
    uint32_t n = 0, r;
    sample_t s;

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (rb_pop(&queue, &s)) {
            if (s.lead_off) {
                if (!was_off) printf("# electrode off\n");
                was_off = true;
                continue;
            }
            if (was_off) {              /* electrodes back: learn again */
                ecg_init(&ecg, MAINS_HZ);
                was_off = false;
            }
            /* 12-bit ADC count to volts around mid-supply. */
            float v = ((float)s.raw - 2048.0f) * (3.3f / 4096.0f);
            bool beat = ecg_process(&ecg, v, &r);
            if (beat) printf("# beat, %.0f bpm\n", ecg_bpm(&ecg));
            if (++n % 5 == 0)           /* 50 points per second to plot */
                printf("%.3f\n", ecg.filtered);
        }
    }
}

void app_main(void)
{
    rb_init(&queue);

    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_LO_PLUS) | (1ULL << PIN_LO_MINUS),
        .mode = GPIO_MODE_INPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    const adc_oneshot_unit_init_cfg_t unit = { .unit_id = ADC_UNIT_1 };
    const adc_oneshot_chan_cfg_t chan = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit, &adc));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc, ADC_CH, &chan));

    xTaskCreatePinnedToCore(processing_task, "process", 4096, NULL, 5, &processor, 0);
    xTaskCreatePinnedToCore(sampling_task, "sample", 3072, NULL, 10, &sampler, 1);

    gptimer_handle_t timer;
    const gptimer_config_t tc = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,
    };
    const gptimer_event_callbacks_t cb = { .on_alarm = on_tick };
    const gptimer_alarm_config_t alarm = {
        .alarm_count = 1000000 / ECG_FS,
        .flags.auto_reload_on_alarm = true,
    };
    ESP_ERROR_CHECK(gptimer_new_timer(&tc, &timer));
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer, &cb, NULL));
    ESP_ERROR_CHECK(gptimer_set_alarm_action(timer, &alarm));
    ESP_ERROR_CHECK(gptimer_enable(timer));
    ESP_ERROR_CHECK(gptimer_start(timer));
}
