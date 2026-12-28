#include "oc_outbox.h"

#include <string.h>

void oc_outbox_clear(oc_outbox_t *o)
{
    o->len = 0;
}

static void remove_at(oc_outbox_t *o, uint8_t i)
{
    o->len--;
    memmove(&o->item[i], &o->item[i + 1],
            (size_t)(o->len - i) * sizeof o->item[0]);
}

/* Index of the least important waiting reply, oldest first. */
static uint8_t victim(const oc_outbox_t *o)
{
    for (uint8_t i = 0; i < o->len; i++) {
        if (!o->item[i].essential) {
            return i;
        }
    }
    for (uint8_t i = 0; i < o->len; i++) {
        if (!oc_proto_reply_is_final(o->item[i].msg.kind)) {
            return i;
        }
    }
    return 0;
}

bool oc_outbox_push(oc_outbox_t *o, const oc_outbox_item_t *item)
{
    bool room = o->len < OC_OUTBOX_LEN;
    if (!room) {
        if (!item->essential) {
            return false;
        }
        remove_at(o, victim(o));
    }
    o->item[o->len++] = *item;
    return room;
}

bool oc_outbox_take(oc_outbox_t *o, oc_outbox_item_t *item)
{
    if (o->len == 0) {
        return false;
    }
    *item = o->item[0];
    remove_at(o, 0);
    return true;
}
