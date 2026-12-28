/*
 * ble_nus: NimBLE peripheral exposing the Nordic UART Service for the
 * CircuitMagic BLE Controller app.  One central at a time.
 *
 *   RX 6E400002-...  write / write-no-response  -> oc_proto_parse -> queue
 *   TX 6E400003-...  read (commanded state) / notify (replies)
 *
 * D5 mirrors the GAP link.  Link changes are forwarded to the output
 * owner via oc_ctrl_set_link(), which releases the output on disconnect.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "oc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Requires NVS initialised and oc_ctrl_task started. */
esp_err_t ble_nus_start(const char *device_name);

/*
 * oc_reply_cb_t: notify `reply` if `session` is still the live one and
 * the central subscribed to TX.  Non-essential replies (queries, errors)
 * are skipped when NimBLE buffers run low.  An essential reply that cannot
 * be sent is retried: results and faults word for word, state changes as
 * the then-current state (see oc_outbox.h).
 */
void ble_nus_send_reply(const oc_msg_t *msg, uint32_t session, bool essential);

#ifdef __cplusplus
}
#endif
