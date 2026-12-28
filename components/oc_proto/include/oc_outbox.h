/*
 * oc_outbox: bounded FIFO of replies waiting for the BLE sender task.
 *
 * Pure C, no ESP-IDF dependencies, so it is unit-tested on the host.
 * Not thread-safe: the caller serialises access.  Pushing never waits, so
 * the output owner cannot be held up by a stuck link.
 *
 * When full, status and progress replies make way first, then the oldest
 * state change (a later one replaces it), then the oldest result.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "oc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OC_OUTBOX_LEN 16

typedef struct {
    oc_msg_t msg;
    uint32_t session;
    bool essential; /* must reach the central: retry until sent */
} oc_outbox_item_t;

typedef struct {
    oc_outbox_item_t item[OC_OUTBOX_LEN]; /* oldest first */
    uint8_t len;
} oc_outbox_t;

/* Forget everything (new or lost session). */
void oc_outbox_clear(oc_outbox_t *o);

/* Append a reply.  False if a reply had to be dropped to stay in bounds. */
bool oc_outbox_push(oc_outbox_t *o, const oc_outbox_item_t *item);

/* Remove the oldest reply into *item; false if empty. */
bool oc_outbox_take(oc_outbox_t *o, oc_outbox_item_t *item);

#ifdef __cplusplus
}
#endif
