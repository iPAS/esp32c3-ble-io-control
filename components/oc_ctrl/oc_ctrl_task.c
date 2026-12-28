#include "sdkconfig.h"

#if CONFIG_OC_DEBUG_LOGS
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG
#endif

#include "oc_ctrl_task.h"

#include <stdatomic.h>
#include <string.h>

#include "board_io.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "oc_ctrl";

#define NOTIFY_CMD   (1u << 0)
#define NOTIFY_LINK  (1u << 1)

/* Sample the pad this long after a transition, once the line settles. */
#define READBACK_DELAY_US 2000

typedef struct {
    oc_command_t cmd;
    uint32_t session;
} item_t;

static oc_ctrl_t s_ctrl;
static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static oc_reply_cb_t s_reply_cb;
static _Atomic uint32_t s_link_session;
static _Atomic int s_state = OC_STATE_OFF;
static int64_t s_readback_at; /* 0 = none pending */

static const char *state_name(oc_state_t s)
{
    switch (s) {
    case OC_STATE_ON:    return "ON";
    case OC_STATE_PULSE: return "PULSE";
    case OC_STATE_RUN:   return "RUN";
    default:             return "OFF";
    }
}

/* ---- Hardware hooks for the core ------------------------------------ */

static int hw_write_output(void *ctx, bool on)
{
    (void)ctx;
    esp_err_t err = board_io_output_write(on);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "output write(%d) failed: %s", on, esp_err_to_name(err));
    }
    return err == ESP_OK ? 0 : -1;
}

static int hw_write_led(void *ctx, bool on)
{
    (void)ctx;
    esp_err_t err = board_io_led_state(on);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "D4 write(%d) failed: %s", on, esp_err_to_name(err));
    }
    return err == ESP_OK ? 0 : -1;
}

static int hw_read_adc(void *ctx, int32_t *mv)
{
    (void)ctx;
    esp_err_t err = board_io_adc_read_mv(mv);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC read failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? 0 : -1;
}

/* ---- Threshold persistence ------------------------------------------ */

#define NVS_NS  "oc"
#define NVS_THR "thr_mv"

static void threshold_load(int32_t *thr)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    int32_t v;
    if (nvs_get_i32(h, NVS_THR, &v) == ESP_OK &&
        v >= 1 && v <= OC_PROTO_MAX_THRESHOLD_MV) {
        *thr = v;
    }
    nvs_close(h);
}

static void threshold_save(int32_t thr)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_i32(h, NVS_THR, thr);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "threshold not saved: %s", esp_err_to_name(err));
    }
}

/* ---- Owner task ----------------------------------------------------- */

static void emit(const oc_msg_t *msg, uint32_t session, bool essential)
{
    if (msg->kind >= OC_REPLY_ERR_ADC) {
        char text[24];
        oc_proto_format(msg, text, sizeof text);
        text[strcspn(text, "\r")] = '\0';
        ESP_LOGI(TAG, "%s", text);
    }
    if (s_reply_cb) {
        s_reply_cb(msg, session, essential);
    }
}

static void after_step(oc_reply_t r, uint32_t session, uint32_t gen_before)
{
    atomic_store(&s_state, (int)s_ctrl.state);
    bool transition = s_ctrl.generation != gen_before;
    if (transition) {
        ESP_LOGI(TAG, "state -> %s out=%s (gen %u)", state_name(s_ctrl.state),
                 s_ctrl.output_asserted ? "asserted" : "released",
                 (unsigned)s_ctrl.generation);
        if (board_io_output_readback() >= 0) {
            s_readback_at = esp_timer_get_time() + READBACK_DELAY_US;
        }
    }
    if (r == OC_REPLY_NONE) {
        return;
    }
    oc_msg_t msg = {r, s_ctrl.last_n, s_ctrl.last_mv, s_ctrl.threshold_mv};
    /* Run steps are progress only; final results and state changes must
     * reach the central. */
    bool essential = oc_proto_reply_is_final(r) ||
                     (transition && r != OC_REPLY_RUN_STEP);
    emit(&msg, session, essential);
}

static void handle_link(void)
{
    uint32_t link = atomic_load(&s_link_session);
    if (link == s_ctrl.session) {
        return;
    }
    if (s_ctrl.session != 0 || s_ctrl.state != OC_STATE_OFF) {
        ESP_LOGI(TAG, "session %u ended: release", (unsigned)s_ctrl.session);
        uint32_t gen = s_ctrl.generation;
        oc_ctrl_disconnect(&s_ctrl); /* cancel pulse, release, D4 dark */
        after_step(OC_REPLY_NONE, 0, gen);
    }
    if (link != 0) {
        oc_ctrl_connect(&s_ctrl, link);
        ESP_LOGI(TAG, "session %u started in OFF", (unsigned)link);
    }
}

static void poll_deadline(void)
{
    uint32_t gen = s_ctrl.generation;
    oc_reply_t r = oc_ctrl_poll(&s_ctrl, esp_timer_get_time());
    after_step(r, s_ctrl.session, gen);
}

static void poll_readback(void)
{
    if (s_readback_at && esp_timer_get_time() >= s_readback_at) {
        s_readback_at = 0;
        ESP_LOGI(TAG, "readback GPIO%d level=%d (commanded %s)",
                 CONFIG_OC_OUTPUT_GPIO, board_io_output_readback(),
                 state_name(s_ctrl.state));
    }
}

static TickType_t wait_ticks(void)
{
    int64_t next = INT64_MAX;
    int64_t dl;
    if (oc_ctrl_next_deadline(&s_ctrl, &dl)) {
        next = dl;
    }
    if (s_readback_at && s_readback_at < next) {
        next = s_readback_at;
    }
    if (next == INT64_MAX) {
        return portMAX_DELAY;
    }
    int64_t now = esp_timer_get_time();
    if (next <= now) {
        return 0;
    }
    /* Round up so we never wake before the deadline. */
    int64_t us_per_tick = 1000000 / configTICK_RATE_HZ;
    return (TickType_t)((next - now + us_per_tick - 1) / us_per_tick);
}

static void owner_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, wait_ticks());

        /* Priority path: link changes first, even with a full queue. */
        handle_link();
        poll_deadline();

        item_t it;
        while (xQueueReceive(s_queue, &it, 0) == pdTRUE) {
            handle_link();
            uint32_t gen = s_ctrl.generation;
            /* The core polls the deadline before every command, so a
             * stream of commands cannot postpone an expiry. */
            oc_msg_t ended;
            oc_reply_t r = oc_ctrl_command(&s_ctrl, &it.cmd, it.session,
                                           esp_timer_get_time(), &ended);
            if (ended.kind != OC_REPLY_NONE) {
                atomic_store(&s_state, (int)s_ctrl.state);
                emit(&ended, it.session, true); /* a run just finished */
            }
            if (r == OC_REPLY_NONE) {
                ESP_LOGD(TAG, "dropped stale cmd from session %u",
                         (unsigned)it.session);
            }
            if (it.cmd.cmd == OC_CMD_THRESHOLD && it.cmd.has_value &&
                r == OC_REPLY_THR) {
                threshold_save(s_ctrl.threshold_mv);
            }
            after_step(r, it.session, gen);
        }
        poll_readback();
    }
}

/* ---- Public API ----------------------------------------------------- */

esp_err_t oc_ctrl_task_start(const oc_ctrl_task_config_t *cfg)
{
    oc_ctrl_config_t core = {
        .hw = {hw_write_output, hw_write_led, hw_read_adc, NULL},
        .pulse_us = cfg->pulse_ms * 1000u,
        .gap_us = cfg->pulse_gap_ms * 1000u,
        .max_on_us = cfg->max_on_ms * 1000u,
        .run_enabled = cfg->run_enabled,
        .settle_us = cfg->settle_ms * 1000u,
        .run_timeout_us = cfg->run_timeout_ms * 1000u,
        .run_max_presses = (uint16_t)cfg->run_max_presses,
        .drop_mv = cfg->drop_mv,
        .threshold_mv = cfg->threshold_mv,
    };
    threshold_load(&core.threshold_mv);
    oc_ctrl_init(&s_ctrl, &core);
    s_reply_cb = cfg->reply_cb;

    s_queue = xQueueCreate(cfg->queue_len, sizeof(item_t));
    if (!s_queue) {
        return ESP_ERR_NO_MEM;
    }
    /* Above the NimBLE host task so releases are not starved. */
    if (xTaskCreate(owner_task, "oc_ctrl", 3072, NULL,
                    configMAX_PRIORITIES - 3, &s_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "pulse=%u ms gap=%u ms max_on=%u ms queue=%u",
             (unsigned)cfg->pulse_ms, (unsigned)cfg->pulse_gap_ms,
             (unsigned)cfg->max_on_ms, (unsigned)cfg->queue_len);
    ESP_LOGI(TAG, "run: %s", cfg->run_enabled ? "enabled" : "disabled");
    ESP_LOGI(TAG, "run: thr=%ld mV settle=%u ms max=%u presses "
             "timeout=%u ms drop=%ld mV", (long)core.threshold_mv,
             (unsigned)cfg->settle_ms, (unsigned)cfg->run_max_presses,
             (unsigned)cfg->run_timeout_ms, (long)cfg->drop_mv);
    return ESP_OK;
}

bool oc_ctrl_submit(const oc_command_t *cmd, uint32_t session)
{
    item_t it = {*cmd, session};
    if (xQueueSend(s_queue, &it, 0) != pdTRUE) {
        xTaskNotify(s_task, NOTIFY_CMD, eSetBits); /* make sure it drains */
        return false;
    }
    xTaskNotify(s_task, NOTIFY_CMD, eSetBits);
    return true;
}

void oc_ctrl_set_link(uint32_t session)
{
    atomic_store(&s_link_session, session);
    if (s_task) {
        xTaskNotify(s_task, NOTIFY_LINK, eSetBits);
    }
}

oc_state_t oc_ctrl_current_state(void)
{
    return (oc_state_t)atomic_load(&s_state);
}
