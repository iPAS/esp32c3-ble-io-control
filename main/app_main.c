/*
 * esp32c3_ble_oc_controller
 *
 * LuatOS CORE ESP32-C3: one active-low open-drain output (IO04) driven
 * from the CircuitMagic BLE Controller app over the Nordic UART Service.
 * D4 mirrors the commanded state, D5 shows the BLE link.
 */
#include "sdkconfig.h"

#include "ble_nus.h"
#include "board_io.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "oc_ctrl_task.h"

static const char *TAG = "app";

#if CONFIG_OC_SELF_TEST
static void led_self_test(void)
{
    static const struct { bool d4, d5; const char *what; } steps[] = {
        {false, false, "both dark"},
        {true, false, "D4 only"},
        {false, true, "D5 only"},
        {true, true, "both lit"},
        {false, false, "both dark"},
    };
    ESP_LOGW(TAG, "LED self-test: BLE disabled, output released");
    for (;;) {
        for (size_t i = 0; i < sizeof steps / sizeof steps[0]; i++) {
            ESP_LOGI(TAG, "self-test: %s", steps[i].what);
            (void)board_io_led_state(steps[i].d4);
            (void)board_io_led_link(steps[i].d5);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}
#endif

#if !CONFIG_OC_SELF_TEST
static void nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}
#endif

void app_main(void)
{
#if CONFIG_OC_DEBUG_LOGS
    esp_log_level_set("*", ESP_LOG_INFO);
    esp_log_level_set("oc_ctrl", ESP_LOG_DEBUG);
    esp_log_level_set("ble_nus", ESP_LOG_DEBUG);
    esp_log_level_set("board_io", ESP_LOG_DEBUG);
#endif
    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "%s %s (IDF %s)", app->project_name, app->version,
             app->idf_ver);

    /* Output released and LEDs dark before anything else runs. */
    esp_err_t err = board_io_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "board I/O init failed; halting with output released");
        vTaskSuspend(NULL);
    }

#if CONFIG_OC_SELF_TEST
    led_self_test();
#else
    nvs_init();

    const oc_ctrl_task_config_t ctrl_cfg = {
        .pulse_ms = CONFIG_OC_PULSE_MS,
        .pulse_gap_ms = CONFIG_OC_PULSE_GAP_MS,
#if CONFIG_OC_RUN_ENABLE
        .run_enabled = true,
#endif
        .settle_ms = CONFIG_OC_RUN_SETTLE_MS,
        .run_timeout_ms = CONFIG_OC_RUN_TIMEOUT_MS,
        .run_max_presses = CONFIG_OC_RUN_MAX_PRESSES,
        .drop_mv = CONFIG_OC_RUN_DROP_MV,
        .threshold_mv = CONFIG_OC_ADC_THRESHOLD_MV,
        .max_on_ms = CONFIG_OC_MAX_ON_MS,
        .queue_len = CONFIG_OC_CMD_QUEUE_LEN,
        .reply_cb = ble_nus_send_reply,
    };
    ESP_ERROR_CHECK(oc_ctrl_task_start(&ctrl_cfg));
    ESP_ERROR_CHECK(ble_nus_start(CONFIG_OC_DEVICE_NAME));

    /* Heap trend for soak/stress evidence. */
    for (;;) {
        ESP_LOGI(TAG, "heap free=%u min=%u",
                 (unsigned)esp_get_free_heap_size(),
                 (unsigned)esp_get_minimum_free_heap_size());
        vTaskDelay(pdMS_TO_TICKS(60000));
    }
#endif
}
