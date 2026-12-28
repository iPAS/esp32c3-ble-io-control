/*
 * oc_ctrl_task: single FreeRTOS task that owns oc_ctrl_core.
 *
 * Producers (BLE callbacks) never touch the output directly:
 *   - commands go through a bounded queue (oc_ctrl_submit);
 *   - link changes go through an atomic session id plus a task
 *     notification bit, which cannot be lost when the queue is full,
 *     so a disconnect always releases the output.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "oc_ctrl_core.h"
#include "oc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Called from the owner task with each reply for `session`.
 * `essential` is true when the reply reports a state transition (it must
 * reach the central eventually); false for status queries.
 */
typedef void (*oc_reply_cb_t)(const oc_msg_t *msg, uint32_t session,
                              bool essential);

typedef struct {
    uint32_t pulse_ms;
    uint32_t pulse_gap_ms; /* release between presses of a burst */
    uint32_t max_on_ms;   /* 0 = unlimited */
    bool run_enabled;     /* accept 'R' */
    uint32_t settle_ms;   /* run: wait after a press before measuring */
    uint32_t run_timeout_ms;
    uint32_t run_max_presses;
    int32_t drop_mv;      /* run: fall larger than this = wrapped */
    int32_t threshold_mv; /* default; a value saved in NVS wins  */
    uint32_t queue_len;
    oc_reply_cb_t reply_cb;
} oc_ctrl_task_config_t;

esp_err_t oc_ctrl_task_start(const oc_ctrl_task_config_t *cfg);

/* Enqueue without blocking.  false => queue full (reply ERR=BUSY). */
bool oc_ctrl_submit(const oc_command_t *cmd, uint32_t session);

/* Publish the current link: session id, or 0 when disconnected.
 * Any change releases the output before the new session is accepted. */
void oc_ctrl_set_link(uint32_t session);

/* Last commanded state, safe to read from any task. */
oc_state_t oc_ctrl_current_state(void);

#ifdef __cplusplus
}
#endif
