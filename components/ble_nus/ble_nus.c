#include "sdkconfig.h"

#if CONFIG_OC_DEBUG_LOGS
#define LOG_LOCAL_LEVEL ESP_LOG_DEBUG
#endif

#include "ble_nus.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "board_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "oc_ctrl_task.h"
#include "oc_outbox.h"
#include "services/gap/ble_svc_gap.h"

static const char *TAG = "ble_nus";

void ble_store_config_init(void);

/* 6E400001-B5A3-F393-E0A9-E50E24DCCA9E, little-endian byte order. */
#define NUS_UUID(b12)                                                      \
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, \
                     0xf3, 0xa3, 0xb5, (b12), 0x00, 0x40, 0x6e)

static const ble_uuid128_t s_svc_uuid = NUS_UUID(0x01);
static const ble_uuid128_t s_rx_uuid = NUS_UUID(0x02);
static const ble_uuid128_t s_tx_uuid = NUS_UUID(0x03);

#if CONFIG_OC_SECURITY_ENCRYPTED
#define RX_SEC (BLE_GATT_CHR_F_WRITE_ENC)
#define TX_SEC (BLE_GATT_CHR_F_READ_ENC)
#else
#define RX_SEC 0
#define TX_SEC 0
#endif

/* Link state shared between the NimBLE host task and oc_ctrl task. */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint32_t s_session;       /* 0 = none */
static uint32_t s_session_seq;
static bool s_subscribed;

/* Essential replies that could not be sent yet, retried every RETRY_MS.
 * s_tx_mutex guards the outbox and keeps replies in order; never take it
 * while holding s_lock. */
#define RETRY_MS 20
static oc_outbox_t s_outbox;
static SemaphoreHandle_t s_tx_mutex;
static struct ble_npl_callout s_retry;

/* Keep this many msys mbufs for essential notifications. */
#define NOTIFY_RESERVE 4

static uint16_t s_tx_handle;
static uint8_t s_own_addr_type;

static void advertise(void);

/* ---- Notifications ---------------------------------------------------- */

/* Returns true if the notification was queued. */
static bool notify_text(uint16_t conn, const char *text, bool essential)
{
    size_t len = strlen(text);
    if (len == 0) {
        return true;
    }
    if (!essential && os_msys_num_free() < NOTIFY_RESERVE) {
        ESP_LOGD(TAG, "skip non-essential notify (low buffers)");
        return false;
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(text, (uint16_t)len);
    if (!om) {
        ESP_LOGD(TAG, "notify: no mbuf");
        return false;
    }
    int rc = ble_gatts_notify_custom(conn, s_tx_handle, om); /* consumes om */
    if (rc != 0) {
        ESP_LOGD(TAG, "notify failed rc=%d", rc);
        return false;
    }
    return true;
}

static const char *current_state_text(void)
{
    return oc_proto_reply_text(oc_ctrl_state_reply(oc_ctrl_current_state()));
}

static bool live_conn(uint32_t session, uint16_t *conn)
{
    bool ok;
    portENTER_CRITICAL(&s_lock);
    ok = s_session != 0 && session == s_session && s_subscribed;
    *conn = s_conn;
    portEXIT_CRITICAL(&s_lock);
    return ok;
}

static bool send_msg(void *ctx, const oc_msg_t *msg, bool essential)
{
    char text[24];
    oc_proto_format(msg, text, sizeof text);
    return notify_text(*(const uint16_t *)ctx, text, essential);
}

static void schedule_retry(void)
{
    if (ble_npl_callout_reset(&s_retry, pdMS_TO_TICKS(RETRY_MS)) != 0) {
        ESP_LOGE(TAG, "reply retry timer failed");
    }
}

void ble_nus_send_reply(const oc_msg_t *msg, uint32_t session, bool essential)
{
    uint16_t conn;
    xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
    if (!live_conn(session, &conn)) {
        ESP_LOGD(TAG, "reply kind=%d not sent (session %u not live/subscribed)",
                 msg->kind, (unsigned)session);
    } else {
        oc_outbox_submit(&s_outbox, msg, essential,
                         oc_ctrl_state_reply(oc_ctrl_current_state()),
                         send_msg, &conn);
        if (oc_outbox_pending(&s_outbox)) {
            ESP_LOGW(TAG, "reply deferred (buffers busy)");
            schedule_retry();
        }
    }
    xSemaphoreGive(s_tx_mutex);
}

/* NimBLE host task.  BLE_GAP_EVENT_NOTIFY_TX cannot drive this: it fires
 * when a send is attempted, not when its buffer is free again. */
static void retry_cb(struct ble_npl_event *ev)
{
    (void)ev;
    uint16_t conn;
    xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
    portENTER_CRITICAL(&s_lock);
    bool ok = s_session != 0 && s_subscribed;
    conn = s_conn;
    portEXIT_CRITICAL(&s_lock);
    if (!ok) {
        oc_outbox_clear(&s_outbox); /* nobody is listening any more */
    } else if (oc_outbox_pending(&s_outbox)) {
        if (oc_outbox_flush(&s_outbox,
                            oc_ctrl_state_reply(oc_ctrl_current_state()),
                            send_msg, &conn)) {
            ESP_LOGI(TAG, "deferred reply sent");
        } else {
            schedule_retry();
        }
    }
    xSemaphoreGive(s_tx_mutex);
}

static void outbox_reset(void)
{
    xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
    oc_outbox_clear(&s_outbox);
    xSemaphoreGive(s_tx_mutex);
}

/* ---- GATT ---------------------------------------------------------- */

static void log_rx(const uint8_t *buf, size_t shown, size_t total)
{
    char hex[3 * 16 + 1];
    size_t n = 0;
    for (size_t i = 0; i < shown && n + 3 < sizeof hex; i++) {
        n += (size_t)snprintf(hex + n, sizeof hex - n, "%02X ", buf[i]);
    }
    hex[n ? n - 1 : 0] = '\0';
    ESP_LOGI(TAG, "RX %u byte(s): %s%s", (unsigned)total, hex,
             total > shown ? " ..." : "");
}

static int rx_write(uint16_t conn, struct os_mbuf *om)
{
    uint16_t len = OS_MBUF_PKTLEN(om); /* length of the whole chain */
    uint8_t buf[16];
    uint16_t shown = len < sizeof buf ? len : (uint16_t)sizeof buf;
    if (os_mbuf_copydata(om, 0, shown, buf) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    log_rx(buf, shown, len);

    uint32_t session;
    bool subscribed;
    portENTER_CRITICAL(&s_lock);
    session = (conn == s_conn) ? s_session : 0;
    subscribed = s_subscribed;
    portEXIT_CRITICAL(&s_lock);

    oc_command_t cmd;
    oc_parse_result_t pr = len > OC_PROTO_MAX_WRITE_LEN
                               ? OC_PARSE_TOO_LONG
                               : oc_proto_parse(buf, len, &cmd);
    if (pr != OC_PARSE_OK) {
        ESP_LOGW(TAG, "rejected write (parse=%d)", pr);
        if (subscribed) {
            notify_text(conn, oc_proto_reply_text(OC_REPLY_ERR_UNKNOWN), false);
        }
        /* Only write requests carry this back; write-no-rsp drops it. */
        return pr == OC_PARSE_INVALID ? BLE_ATT_ERR_VALUE_NOT_ALLOWED
                                      : BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    if (!oc_ctrl_submit(&cmd, session)) {
        ESP_LOGW(TAG, "command queue full");
        if (subscribed) {
            notify_text(conn, oc_proto_reply_text(OC_REPLY_ERR_BUSY), false);
        }
        return BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    return 0;
}

static int nus_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt,
                      void *arg)
{
    (void)attr;
    (void)arg;
    switch (ctxt->op) {
    case BLE_GATT_ACCESS_OP_WRITE_CHR:
        return rx_write(conn, ctxt->om);

    case BLE_GATT_ACCESS_OP_READ_CHR: {
        const char *text = current_state_text();
        return os_mbuf_append(ctxt->om, text, (uint16_t)strlen(text)) == 0
                   ? 0
                   : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
}

static const struct ble_gatt_svc_def s_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = &s_rx_uuid.u,
                .access_cb = nus_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP |
                         RX_SEC,
            },
            {
                .uuid = &s_tx_uuid.u,
                .access_cb = nus_access,
                .val_handle = &s_tx_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY | TX_SEC,
            },
            {0},
        },
    },
    {0},
};

/* ---- GAP ----------------------------------------------------------- */

static void link_up(uint16_t conn)
{
    uint32_t session;
    portENTER_CRITICAL(&s_lock);
    if (++s_session_seq == 0) {
        s_session_seq = 1;
    }
    s_conn = conn;
    s_session = session = s_session_seq;
    s_subscribed = false;
    portEXIT_CRITICAL(&s_lock);
    outbox_reset();

    oc_ctrl_set_link(session);
    if (board_io_led_link(true) != ESP_OK) {
        ESP_LOGW(TAG, "D5 on failed");
    }
    ESP_LOGI(TAG, "connected conn=%u session=%u", conn, (unsigned)session);
}

static void link_down(int reason)
{
    portENTER_CRITICAL(&s_lock);
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    s_session = 0;
    s_subscribed = false;
    portEXIT_CRITICAL(&s_lock);

    oc_ctrl_set_link(0); /* priority release path */
    outbox_reset();
    if (board_io_led_link(false) != ESP_OK) {
        ESP_LOGW(TAG, "D5 off failed");
    }
    ESP_LOGI(TAG, "disconnected reason=0x%x", reason);
}

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status == 0) {
            link_up(ev->connect.conn_handle);
        } else {
            ESP_LOGW(TAG, "connect failed status=%d", ev->connect.status);
            advertise();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        link_down(ev->disconnect.reason);
        advertise();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        portENTER_CRITICAL(&s_lock);
        bool idle = s_conn == BLE_HS_CONN_HANDLE_NONE;
        portEXIT_CRITICAL(&s_lock);
        if (idle) {
            advertise();
        }
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (ev->subscribe.attr_handle == s_tx_handle) {
            portENTER_CRITICAL(&s_lock);
            if (ev->subscribe.conn_handle == s_conn) {
                s_subscribed = ev->subscribe.cur_notify;
            }
            portEXIT_CRITICAL(&s_lock);
            ESP_LOGI(TAG, "TX notify %s",
                     ev->subscribe.cur_notify ? "enabled" : "disabled");
        }
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "MTU %u", ev->mtu.value);
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "encryption change status=%d", ev->enc_change.status);
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    default:
        return 0;
    }
}

static void advertise(void)
{
    struct ble_hs_adv_fields adv = {0};
    adv.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv.uuids128 = &s_svc_uuid;
    adv.num_uuids128 = 1;
    adv.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&adv);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv fields rc=%d", rc);
        return;
    }

    /* Name goes in the scan response: 3 + 18 bytes already used above. */
    struct ble_hs_adv_fields rsp = {0};
    const char *name = ble_svc_gap_device_name();
    rsp.name = (const uint8_t *)name;
    rsp.name_len = (uint8_t)strlen(name);
    rsp.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc != 0) {
        ESP_LOGE(TAG, "scan rsp fields rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params params = {0};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params,
                           gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "adv start rc=%d", rc);
        return;
    }
    ESP_LOGI(TAG, "advertising as \"%s\"", name);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "address setup failed rc=%d", rc);
        return;
    }
#if CONFIG_OC_CLEAR_BONDS_ON_BOOT
    ESP_LOGW(TAG, "clearing all bonds");
    ble_store_clear();
#endif
    uint8_t a[6] = {0};
    ble_hs_id_copy_addr(s_own_addr_type, a, NULL);
    ESP_LOGI(TAG, "address %02x:%02x:%02x:%02x:%02x:%02x", a[5], a[4], a[3],
             a[2], a[1], a[0]);
    advertise();
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "host reset reason=%d", reason);
    link_down(reason);
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_nus_start(const char *device_name)
{
    s_tx_mutex = xSemaphoreCreateMutex();
    if (!s_tx_mutex) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init: %s", esp_err_to_name(err));
        return err;
    }

    ble_npl_callout_init(&s_retry, nimble_port_get_dflt_eventq(), retry_cb, NULL);

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
#if CONFIG_OC_SECURITY_ENCRYPTED
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
#endif

    ble_svc_gap_init();
    /*
     * No ble_svc_gatt_init(): its Client Supported Features (0x2B29) is
     * read/write, and CircuitMagic BLE Controller 1.2.1 writes commands
     * to the first writable characteristic it finds.  Writes landed
     * there instead of NUS RX and failed with ATT 0x13 (Android 19).
     * NUS RX must be the only writable characteristic.
     */
    int rc = ble_gatts_count_cfg(s_svcs);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(s_svcs);
    }
    if (rc == 0) {
        rc = ble_svc_gap_device_name_set(device_name);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT/GAP setup rc=%d", rc);
        return ESP_FAIL;
    }
    ble_store_config_init();

    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "security: %s",
#if CONFIG_OC_SECURITY_ENCRYPTED
             "encrypted + bonded (Just Works)"
#else
             "OPEN - isolated bench use only"
#endif
    );
    return ESP_OK;
}
