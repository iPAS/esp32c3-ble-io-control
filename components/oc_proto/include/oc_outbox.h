/*
 * oc_outbox: holds replies that must reach the central when a send fails.
 *
 * Pure C, no ESP-IDF dependencies, so it is unit-tested on the host.
 * Not thread-safe: the caller serialises access.
 *
 * A finished run's result or a fault is kept word for word (one slot, the
 * newest wins).  A missed state change is replaced by the state current
 * when sending works again.  Non-essential replies are dropped.
 */
#pragma once

#include <stdbool.h>

#include "oc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool has_result;
    oc_msg_t result;
    bool state_due;
} oc_outbox_t;

/* Try to send one reply; false if it could not be queued. */
typedef bool (*oc_outbox_send_t)(void *ctx, const oc_msg_t *msg,
                                 bool essential);

/* Forget everything (new or lost session). */
void oc_outbox_clear(oc_outbox_t *o);

bool oc_outbox_pending(const oc_outbox_t *o);

/* Retry what is pending: result first, then `state` (an OUT=... reply).
 * Returns true if nothing is left. */
bool oc_outbox_flush(oc_outbox_t *o, oc_reply_t state, oc_outbox_send_t send,
                     void *ctx);

/* Send `msg` after anything pending; keep it if essential and not sent. */
void oc_outbox_submit(oc_outbox_t *o, const oc_msg_t *msg, bool essential,
                      oc_reply_t state, oc_outbox_send_t send, void *ctx);

#ifdef __cplusplus
}
#endif
