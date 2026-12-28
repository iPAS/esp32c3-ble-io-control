#include "oc_outbox.h"

void oc_outbox_clear(oc_outbox_t *o)
{
    *o = (oc_outbox_t){0};
}

bool oc_outbox_pending(const oc_outbox_t *o)
{
    return o->has_result || o->state_due;
}

static bool flush_result(oc_outbox_t *o, oc_outbox_send_t send, void *ctx)
{
    if (o->has_result && send(ctx, &o->result, true)) {
        o->has_result = false;
    }
    return !o->has_result;
}

bool oc_outbox_flush(oc_outbox_t *o, oc_reply_t state, oc_outbox_send_t send,
                     void *ctx)
{
    if (flush_result(o, send, ctx) && o->state_due) {
        const oc_msg_t msg = {.kind = state};
        if (send(ctx, &msg, true)) {
            o->state_due = false;
        }
    }
    return !oc_outbox_pending(o);
}

void oc_outbox_submit(oc_outbox_t *o, const oc_msg_t *msg, bool essential,
                      oc_reply_t state, oc_outbox_send_t send, void *ctx)
{
    bool result = oc_proto_reply_is_final(msg->kind);
    bool clear;
    if (essential && !result) {
        o->state_due = false; /* this reply is the current state */
        clear = flush_result(o, send, ctx);
    } else {
        clear = oc_outbox_flush(o, state, send, ctx);
    }
    if ((clear && send(ctx, msg, essential)) || !essential) {
        return;
    }
    if (result) {
        o->has_result = true;
        o->result = *msg;
    } else {
        o->state_due = true;
    }
}
