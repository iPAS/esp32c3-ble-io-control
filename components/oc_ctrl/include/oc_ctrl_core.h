/*
 * oc_ctrl_core: platform-independent output state machine.
 *
 * Single owner: every function must be called from the same task
 * (oc_ctrl_task on target, the test harness on the host).
 * Time is a caller-supplied monotonic microsecond clock, so expiry is
 * checked against a local deadline rather than trusting timer events.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "oc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    OC_STATE_OFF = 0,
    OC_STATE_ON,
    OC_STATE_PULSE,
    OC_STATE_RUN,   /* pulsing until the ADC reaches the threshold */
} oc_state_t;

typedef struct {
    /* Drive the controlled output; on=true means "asserted" (sinking in
     * native mode).  Returns 0 on success. */
    int (*write_output)(void *ctx, bool on);
    /* Drive D4 (commanded-state LED).  Returns 0 on success. */
    int (*write_state_led)(void *ctx, bool on);
    /* Read the measured level in mV (scaled to the target's side).
     * Returns 0 on success.  May be NULL if no ADC is fitted. */
    int (*read_adc_mv)(void *ctx, int32_t *mv);
    void *ctx;
} oc_ctrl_hw_t;

typedef struct {
    oc_ctrl_hw_t hw;
    uint32_t pulse_us;   /* each PULSE press                            */
    uint32_t gap_us;     /* release time between presses of a burst     */
    uint32_t max_on_us;  /* 0 = unlimited; otherwise caps ON and PULSE  */
    /* Run ('R'): press, settle, measure, repeat. */
    bool run_enabled;        /* false: 'R' is rejected as unknown      */
    uint32_t settle_us;      /* wait after each press before measuring */
    uint32_t run_timeout_us; /* give up after this long                */
    uint16_t run_max_presses;
    int32_t drop_mv;         /* fall larger than this = wrapped        */
    int32_t threshold_mv;    /* initial threshold                      */
} oc_ctrl_config_t;

typedef struct {
    oc_ctrl_config_t cfg;
    oc_state_t state;        /* last successfully commanded state */
    bool output_asserted;    /* actual output (PULSE gaps release) */
    uint8_t pulses_left;     /* presses still to start in a burst  */
    bool run_settling;       /* RUN: in the settle wait            */
    uint16_t run_presses;    /* RUN: presses made                  */
    int32_t run_last_mv;     /* RUN: previous reading              */
    int64_t run_start_us;
    int32_t threshold_mv;
    int32_t last_n;          /* numbers for the last reply         */
    int32_t last_mv;
    uint32_t adc_faults;
    bool deadline_armed;
    int64_t deadline_us;
    uint32_t generation;     /* bumped on every transition        */
    uint32_t session;        /* 0 = no connected session          */
    uint32_t output_faults;  /* write_output failures             */
    uint32_t led_faults;     /* write_state_led failures          */
    uint32_t stale_dropped;  /* commands from old sessions        */
} oc_ctrl_t;

/* Initialise and force the output released, LED off. */
void oc_ctrl_init(oc_ctrl_t *c, const oc_ctrl_config_t *cfg);

/* A new BLE session starts; commands tagged with other ids are dropped. */
void oc_ctrl_connect(oc_ctrl_t *c, uint32_t session);

/* Session lost: cancel any pulse, release, LED off, forget the session. */
void oc_ctrl_disconnect(oc_ctrl_t *c);

/*
 * Execute a command from `session` at time `now_us`.
 * OC_CMD_PULSE starts a burst of cmd->count presses (any active burst or
 * ON is replaced).  Returns the reply to send, or OC_REPLY_NONE for a
 * dropped stale command.
 *
 * An expired deadline is serviced first.  If that ends a run or hits a
 * fault, its reply is stored in *ended (kind OC_REPLY_NONE otherwise) and
 * must be sent before the returned one.
 */
oc_reply_t oc_ctrl_command(oc_ctrl_t *c, const oc_command_t *cmd,
                           uint32_t session, int64_t now_us,
                           oc_msg_t *ended);

/*
 * Check the deadline and advance a burst.  Returns OC_REPLY_OUT_OFF (or
 * OC_REPLY_ERR_IO) when a pulse/burst or max-ON deadline ended and the
 * output was released; OC_REPLY_NONE otherwise (including the internal
 * press/gap steps of a burst).
 */
oc_reply_t oc_ctrl_poll(oc_ctrl_t *c, int64_t now_us);

/* True if a deadline is armed; writes it to *deadline_us. */
bool oc_ctrl_next_deadline(const oc_ctrl_t *c, int64_t *deadline_us);

/* Reply describing the current commanded state. */
oc_reply_t oc_ctrl_state_reply(oc_state_t s);

#ifdef __cplusplus
}
#endif
