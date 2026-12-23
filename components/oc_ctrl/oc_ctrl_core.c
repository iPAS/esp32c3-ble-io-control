#include "oc_ctrl_core.h"

#include <string.h>

static void set_led(oc_ctrl_t *c, bool on)
{
    if (c->cfg.hw.write_state_led(c->cfg.hw.ctx, on) != 0) {
        c->led_faults++; /* reported, never blocks the output path */
    }
}

static void disarm(oc_ctrl_t *c)
{
    c->deadline_armed = false;
    c->deadline_us = 0;
}

static void arm(oc_ctrl_t *c, int64_t now_us, uint32_t duration_us)
{
    c->deadline_armed = true;
    c->deadline_us = now_us + (int64_t)duration_us;
}

/* Release unconditionally; used on disconnect and on faults. */
static bool force_release(oc_ctrl_t *c)
{
    bool ok = c->cfg.hw.write_output(c->cfg.hw.ctx, false) == 0;
    if (!ok) {
        c->output_faults++;
    }
    disarm(c);
    c->state = OC_STATE_OFF;
    c->generation++;
    set_led(c, false);
    return ok;
}

/*
 * Apply the output first; record the new state only on success, then
 * update D4.  On failure attempt a release and report ERR=IO.
 */
static oc_reply_t transition(oc_ctrl_t *c, oc_state_t next)
{
    bool asserted = next != OC_STATE_OFF;
    if (c->cfg.hw.write_output(c->cfg.hw.ctx, asserted) != 0) {
        c->output_faults++;
        (void)force_release(c);
        return OC_REPLY_ERR_IO;
    }
    c->state = next;
    c->generation++;
    set_led(c, asserted);
    return oc_ctrl_state_reply(next);
}

void oc_ctrl_init(oc_ctrl_t *c, const oc_ctrl_config_t *cfg)
{
    memset(c, 0, sizeof(*c));
    c->cfg = *cfg;
    (void)force_release(c);
}

void oc_ctrl_connect(oc_ctrl_t *c, uint32_t session)
{
    c->session = session;
}

void oc_ctrl_disconnect(oc_ctrl_t *c)
{
    c->session = 0;
    (void)force_release(c);
}

oc_reply_t oc_ctrl_command(oc_ctrl_t *c, oc_cmd_t cmd, uint32_t session,
                           int64_t now_us)
{
    if (session == 0 || session != c->session) {
        c->stale_dropped++;
        return OC_REPLY_NONE;
    }

    /* Honour an expired deadline before acting on the new command. */
    (void)oc_ctrl_poll(c, now_us);

    oc_reply_t r;
    switch (cmd) {
    case OC_CMD_ON:
        r = transition(c, OC_STATE_ON);
        if (r == OC_REPLY_OUT_ON) {
            disarm(c);
            if (c->cfg.max_on_us) {
                arm(c, now_us, c->cfg.max_on_us);
            }
        }
        return r;

    case OC_CMD_OFF:
        r = transition(c, OC_STATE_OFF);
        disarm(c);
        return r;

    case OC_CMD_PULSE: {
        r = transition(c, OC_STATE_PULSE);
        if (r == OC_REPLY_OUT_PULSE) {
            uint32_t d = c->cfg.pulse_us;
            if (c->cfg.max_on_us && d > c->cfg.max_on_us) {
                d = c->cfg.max_on_us;
            }
            arm(c, now_us, d); /* repeated P restarts the deadline */
        }
        return r;
    }

    case OC_CMD_QUERY:
        return oc_ctrl_state_reply(c->state);

    default:
        return OC_REPLY_ERR_UNKNOWN;
    }
}

oc_reply_t oc_ctrl_poll(oc_ctrl_t *c, int64_t now_us)
{
    if (!c->deadline_armed || now_us < c->deadline_us) {
        return OC_REPLY_NONE;
    }
    oc_reply_t r = transition(c, OC_STATE_OFF);
    disarm(c);
    return r;
}

bool oc_ctrl_next_deadline(const oc_ctrl_t *c, int64_t *deadline_us)
{
    if (c->deadline_armed && deadline_us) {
        *deadline_us = c->deadline_us;
    }
    return c->deadline_armed;
}

oc_reply_t oc_ctrl_state_reply(oc_state_t s)
{
    switch (s) {
    case OC_STATE_ON:    return OC_REPLY_OUT_ON;
    case OC_STATE_PULSE: return OC_REPLY_OUT_PULSE;
    case OC_STATE_OFF:
    default:             return OC_REPLY_OUT_OFF;
    }
}
