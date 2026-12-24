#include "sdkconfig.h"

#if CONFIG_OC_DEBUG_LOGS
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG
#endif

#include "board_io.h"

#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

static const char *TAG = "board_io";

#define PIN_OUT   ((gpio_num_t)CONFIG_OC_OUTPUT_GPIO)
#define PIN_D4    ((gpio_num_t)CONFIG_OC_LED_STATE_GPIO)
#define PIN_D5    ((gpio_num_t)CONFIG_OC_LED_LINK_GPIO)

/* ---- Compile-time pin validation ----------------------------------- */

#if CONFIG_OC_OUTPUT_GPIO == CONFIG_OC_LED_STATE_GPIO || \
    CONFIG_OC_OUTPUT_GPIO == CONFIG_OC_LED_LINK_GPIO ||  \
    CONFIG_OC_LED_STATE_GPIO == CONFIG_OC_LED_LINK_GPIO
#error "OC pin conflict: output, D4 and D5 must use different GPIOs"
#endif

/* GPIO9 BOOT, GPIO11 VDD_SPI, GPIO14-17 flash, GPIO18/19 USB,
 * GPIO20/21 UART0 console. */
#define OC_PIN_RESERVED(p) \
    ((p) == 9 || (p) == 11 || ((p) >= 14 && (p) <= 21) || (p) > 21 || (p) < 0)
#if OC_PIN_RESERVED(CONFIG_OC_OUTPUT_GPIO) || \
    OC_PIN_RESERVED(CONFIG_OC_LED_STATE_GPIO) || \
    OC_PIN_RESERVED(CONFIG_OC_LED_LINK_GPIO)
#error "OC pin conflict: a configured GPIO is reserved (9, 11, 14-21)"
#endif

/* GPIO12/13 are flash SPIHD/SPIWP; only free in DIO/DOUT mode. */
#if (CONFIG_ESPTOOLPY_FLASHMODE_QIO || CONFIG_ESPTOOLPY_FLASHMODE_QOUT) && \
    (CONFIG_OC_OUTPUT_GPIO == 12 || CONFIG_OC_OUTPUT_GPIO == 13 ||          \
     CONFIG_OC_LED_STATE_GPIO == 12 || CONFIG_OC_LED_STATE_GPIO == 13 ||    \
     CONFIG_OC_LED_LINK_GPIO == 12 || CONFIG_OC_LED_LINK_GPIO == 13)
#error "GPIO12/13 are used by quad flash; select DIO flash mode"
#endif

#if CONFIG_OC_ADC_GPIO == CONFIG_OC_OUTPUT_GPIO
#error "OC pin conflict: ADC input and output must differ"
#endif

#if !CONFIG_ESPTOOLPY_FLASHMODE_DIO
#warning "This board expects DIO flash mode (CONFIG_ESPTOOLPY_FLASHMODE_DIO)"
#endif

/* ---- Output circuit ------------------------------------------------- */

#if CONFIG_OC_OUTPUT_NATIVE_OD
#define MODE_NAME "native open-drain (ON=sink LOW, OFF=released)"
#elif CONFIG_OC_OUTPUT_EXTERNAL_PP
#define MODE_NAME "external transistor push-pull (ON=HIGH, OFF=LOW)"
#elif CONFIG_OC_OUTPUT_LED_ONLY
#define MODE_NAME "LED-only test (output high-Z input)"
#else
#error "Select exactly one OC output circuit"
#endif

const char *board_io_mode_name(void)
{
    return MODE_NAME;
}

/* Put the pad in a safe, non-driving state.  gpio_output_disable()
 * also selects the plain GPIO function in the IO MUX. */
static esp_err_t pad_release_all(gpio_num_t pin)
{
    esp_err_t err = gpio_output_disable(pin);
    if (err == ESP_OK) {
        err = gpio_set_pull_mode(pin, GPIO_FLOATING);
    }
    return err;
}

static esp_err_t output_init(void)
{
    esp_err_t err;
    (void)gpio_hold_dis(PIN_OUT);

#if CONFIG_OC_OUTPUT_NATIVE_OD
    /*
     * Never let the pad drive push-pull HIGH.  gpio_set_direction()
     * enables the output before open-drain, so sequence it by hand:
     * output disabled -> no pulls -> latch 1 -> OD on -> output on.
     */
    err = pad_release_all(PIN_OUT);
    if (err == ESP_OK) err = gpio_set_level(PIN_OUT, 1);
    if (err == ESP_OK) err = gpio_od_enable(PIN_OUT);
#if CONFIG_OC_OUTPUT_READBACK
    if (err == ESP_OK) err = gpio_input_enable(PIN_OUT);
#endif
    if (err == ESP_OK) err = gpio_output_enable(PIN_OUT);

#elif CONFIG_OC_OUTPUT_EXTERNAL_PP
    /* External pull-down keeps the transistor off until here. */
    err = pad_release_all(PIN_OUT);
    if (err == ESP_OK) err = gpio_set_level(PIN_OUT, 0);
    if (err == ESP_OK) err = gpio_od_disable(PIN_OUT);
    if (err == ESP_OK) err = gpio_output_enable(PIN_OUT);

#else /* LED-only */
    err = pad_release_all(PIN_OUT);
    if (err == ESP_OK) err = gpio_input_enable(PIN_OUT);
#endif

    if (err != ESP_OK) {
        (void)gpio_output_disable(PIN_OUT); /* fail released */
    }
    return err;
}

esp_err_t board_io_output_write(bool on)
{
#if CONFIG_OC_OUTPUT_NATIVE_OD
    return gpio_set_level(PIN_OUT, on ? 0 : 1);
#elif CONFIG_OC_OUTPUT_EXTERNAL_PP
    return gpio_set_level(PIN_OUT, on ? 1 : 0);
#else
    (void)on;
    return ESP_OK;
#endif
}

int board_io_output_readback(void)
{
#if (CONFIG_OC_OUTPUT_NATIVE_OD && CONFIG_OC_OUTPUT_READBACK) || \
    CONFIG_OC_OUTPUT_LED_ONLY
    return gpio_get_level(PIN_OUT);
#else
    return -1;
#endif
}

static esp_err_t led_init(gpio_num_t pin)
{
    esp_err_t err = pad_release_all(pin);
    if (err == ESP_OK) err = gpio_set_level(pin, 0);
    if (err == ESP_OK) err = gpio_od_disable(pin);
    if (err == ESP_OK) err = gpio_output_enable(pin);
    return err;
}

esp_err_t board_io_led_state(bool on)
{
    return gpio_set_level(PIN_D4, on ? 1 : 0);
}

esp_err_t board_io_led_link(bool on)
{
    return gpio_set_level(PIN_D5, on ? 1 : 0);
}

/* ---- ADC -------------------------------------------------------------- */

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_adc_chan;

static esp_err_t adc_init(void)
{
    adc_unit_t unit;
    esp_err_t err = adc_oneshot_io_to_channel(CONFIG_OC_ADC_GPIO, &unit,
                                              &s_adc_chan);
    if (err != ESP_OK || unit != ADC_UNIT_1) {
        return err != ESP_OK ? err : ESP_ERR_INVALID_ARG;
    }
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1};
    err = adc_oneshot_new_unit(&ucfg, &s_adc);
    if (err != ESP_OK) {
        return err;
    }
    adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_oneshot_config_channel(s_adc, s_adc_chan, &ccfg);
    if (err != ESP_OK) {
        return err;
    }
    adc_cali_curve_fitting_config_t cal = {
        .unit_id = ADC_UNIT_1,
        .chan = s_adc_chan,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    return adc_cali_create_scheme_curve_fitting(&cal, &s_cali);
}

esp_err_t board_io_adc_read_mv(int32_t *mv)
{
    if (!s_adc || !s_cali) {
        return ESP_ERR_INVALID_STATE;
    }
    int64_t sum = 0;
    for (int i = 0; i < CONFIG_OC_ADC_SAMPLES; i++) {
        int pin_mv;
        esp_err_t err = adc_oneshot_get_calibrated_result(s_adc, s_cali,
                                                          s_adc_chan, &pin_mv);
        if (err != ESP_OK) {
            return err;
        }
        sum += pin_mv;
    }
    int64_t avg = sum / CONFIG_OC_ADC_SAMPLES;
    *mv = (int32_t)(avg * CONFIG_OC_ADC_SCALE_NUM / CONFIG_OC_ADC_SCALE_DEN);
    return ESP_OK;
}

esp_err_t board_io_init(void)
{
    esp_err_t err = output_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "output GPIO%d init failed: %s", PIN_OUT,
                 esp_err_to_name(err));
        return err;
    }
    esp_err_t e4 = led_init(PIN_D4);
    esp_err_t e5 = led_init(PIN_D5);
    if (e4 != ESP_OK || e5 != ESP_OK) {
        ESP_LOGE(TAG, "LED init failed: D4=%s D5=%s", esp_err_to_name(e4),
                 esp_err_to_name(e5));
    }
    ESP_LOGI(TAG, "output GPIO%d: %s; D4=GPIO%d D5=GPIO%d", PIN_OUT,
             MODE_NAME, PIN_D4, PIN_D5);
    esp_err_t ea = adc_init();
    if (ea != ESP_OK) {
        /* Not fatal: 'A' and 'R' will answer ERR=ADC. */
        ESP_LOGE(TAG, "ADC GPIO%d init failed: %s", CONFIG_OC_ADC_GPIO,
                 esp_err_to_name(ea));
    } else {
        ESP_LOGI(TAG, "ADC GPIO%d, scale %d/%d, %d samples",
                 CONFIG_OC_ADC_GPIO, CONFIG_OC_ADC_SCALE_NUM,
                 CONFIG_OC_ADC_SCALE_DEN, CONFIG_OC_ADC_SAMPLES);
    }
    return e4 != ESP_OK ? e4 : e5;
}
