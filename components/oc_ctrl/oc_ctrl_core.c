#include "oc_ctrl_core.h"

#include <string.h>

/* If a phase deadline is serviced later than this, schedule the next
 * phase from "now" instead of catching up with shortened phases. */
#define LATE_RESYNC_US 2000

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

static void arm(oc_ctrl_t *c, int64_t base_us, uint32_t duration_us)
{
    c->deadline_armed = true;
    c->deadline_us = base_us + (int64_t)duration_us;
}

static uint32_t press_us(const oc_ctrl_t *c)
{
    uint32_t d = c->cfg.pulse_us;
    if (c->cfg.max_on_us && d > c->cfg.max_on_us) {
        d = c->cfg.max_on_us;
    }
    return d;
}

/* Release unconditionally; used on disconnect and on faults. */
static bool force_release(oc_ctrl_t *c)
{
    bool ok = c->cfg.hw.write_output(c->cfg.hw.ctx, false) == 0;
    if (!ok) {
        c->output_faults++;
    }
    disarm(c);
    c->pulses_left = 0;
    c->state = OC_STATE_OFF;
    c->output_asserted = false;
    c->generation++;
    set_led(c, false);
    return ok;
}

/* Drive the output; D4 follows the output.  On failure release and
 * report ERR=IO.  Returns OC_REPLY_NONE on success. */
static oc_reply_t drive(oc_ctrl_t *c, bool asserted)
{
    if (c->cfg.hw.write_output(c->cfg.hw.ctx, asserted) != 0) {
        c->output_faults++;
        (void)force_release(c);
        return OC_REPLY_ERR_IO;
    }
    c->output_asserted = asserted;
    c->generation++;
    set_led(c, asserted);
    return OC_REPLY_NONE;
}

/*
 * Apply the output first; record the new state only on success.
 * Any running burst or deadline is cancelled by the caller re-arming.
 */
static oc_reply_t transition(oc_ctrl_t *c, oc_state_t next)
{
    disarm(c);
    c->pulses_left = 0;
    oc_reply_t r = drive(c, next != OC_STATE_OFF);
    if (r != OC_REPLY_NONE) {
        return r;
    }
    c->state = next;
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

oc_reply_t oc_ctrl_command(oc_ctrl_t *c, const oc_command_t *cmd,
                           uint32_t session, int64_t now_us)
{
    if (session == 0 || session != c->session) {
        c->stale_dropped++;
        return OC_REPLY_NONE;
    }

    /* Honour an expired deadline before acting on the new command. */
    (void)oc_ctrl_poll(c, now_us);

    oc_reply_t r;
    switch (cmd->cmd) {
    case OC_CMD_ON:
        r = transition(c, OC_STATE_ON);
        if (r == OC_REPLY_OUT_ON && c->cfg.max_on_us) {
            arm(c, now_us, c->cfg.max_on_us);
        }
        return r;

    case OC_CMD_OFF:
        return transition(c, OC_STATE_OFF);

    case OC_CMD_PULSE: {
        uint8_t n = cmd->count;
        if (n < 1 || n > OC_PROTO_MAX_PULSES) {
            return OC_REPLY_ERR_UNKNOWN;
        }
        r = transition(c, OC_STATE_PULSE); /* restarts any burst */
        if (r == OC_REPLY_OUT_PULSE) {
            c->pulses_left = (uint8_t)(n - 1);
            arm(c, now_us, press_us(c));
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
    int64_t base = c->deadline_us;
    if (now_us - base > LATE_RESYNC_US) {
        base = now_us;
    }

    if (c->state == OC_STATE_PULSE) {
        if (c->output_asserted && c->pulses_left > 0) {
            /* End of a press with more to come: release for the gap. */
            oc_reply_t r = drive(c, false);
            if (r == OC_REPLY_NONE) {
                arm(c, base, c->cfg.gap_us);
            }
            return r;
        }
        if (!c->output_asserted) {
            /* End of a gap: next press. */
            oc_reply_t r = drive(c, true);
            if (r == OC_REPLY_NONE) {
                c->pulses_left--;
                arm(c, base, press_us(c));
            }
            return r;
        }
    }
    /* Last press done, or max-ON expired. */
    return transition(c, OC_STATE_OFF);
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
