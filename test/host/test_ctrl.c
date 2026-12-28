#include <string.h>

#include "oc_ctrl_core.h"
#include "test_util.h"

#define MS(x) ((int64_t)(x) * 1000)
#define PULSE_MS 300
#define GAP_MS 200
#define SETTLE_MS 1000

/* ---- Fake hardware ------------------------------------------------- */

typedef struct {
    bool output;          /* true = asserted (sinking)        */
    bool led;
    int output_writes;
    int fail_assert;      /* fail next N asserting writes     */
    int fail_all_output;  /* fail next N writes of any kind   */
    int fail_led;
    const int32_t *adc;   /* scripted readings, one per read */
    int adc_len, adc_pos, adc_fail_at;
} fake_hw_t;

static int fake_read_adc(void *ctx, int32_t *mv)
{
    fake_hw_t *h = ctx;
    if (h->adc_pos == h->adc_fail_at || h->adc_pos >= h->adc_len) {
        h->adc_pos++;
        return -1;
    }
    *mv = h->adc[h->adc_pos++];
    return 0;
}

static int fake_write_output(void *ctx, bool on)
{
    fake_hw_t *h = ctx;
    h->output_writes++;
    if (h->fail_all_output > 0) {
        h->fail_all_output--;
        return -1;
    }
    if (on && h->fail_assert > 0) {
        h->fail_assert--;
        return -1;
    }
    h->output = on;
    return 0;
}

static int fake_write_led(void *ctx, bool on)
{
    fake_hw_t *h = ctx;
    if (h->fail_led > 0) {
        h->fail_led--;
        return -1;
    }
    h->led = on;
    return 0;
}

static fake_hw_t hw;
static oc_ctrl_t ctrl;
static oc_msg_t ended; /* run result reported by the last command */

static void setup(uint32_t max_on_ms)
{
    memset(&hw, 0, sizeof hw);
    hw.output = true; /* pretend the pin powered up asserted */
    hw.led = true;
    oc_ctrl_config_t cfg = {
        .hw = {fake_write_output, fake_write_led, fake_read_adc, &hw},
        .pulse_us = PULSE_MS * 1000,
        .gap_us = GAP_MS * 1000,
        .max_on_us = max_on_ms * 1000,
        .run_enabled = true,
        .settle_us = SETTLE_MS * 1000,
        .run_timeout_us = 60000 * 1000,
        .run_max_presses = 5,
        .drop_mv = 100,
        .threshold_mv = 1000,
    };
    hw.adc_fail_at = -1;
    oc_ctrl_init(&ctrl, &cfg);
    oc_ctrl_connect(&ctrl, 1);
}

static oc_reply_t cmd_n(oc_cmd_t c, uint8_t n, uint32_t session, int64_t t)
{
    oc_command_t x = {c, n, false, 0};
    return oc_ctrl_command(&ctrl, &x, session, t, &ended);
}

static oc_reply_t cmd(oc_cmd_t c, int64_t t)
{
    return cmd_n(c, 1, 1, t);
}

/* ---- Tests ---------------------------------------------------------- */

static void test_init_releases(void)
{
    setup(0);
    CHECK(!hw.output);
    CHECK(!hw.led);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_on_then_off(void)
{
    setup(0);
    CHECK_EQ(cmd(OC_CMD_ON, 0), OC_REPLY_OUT_ON);
    CHECK(hw.output && hw.led);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(100000)), OC_REPLY_NONE);
    CHECK(hw.output);
    CHECK_EQ(cmd(OC_CMD_OFF, MS(100001)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output && !hw.led);
}

static void test_pulse_expires(void)
{
    setup(0);
    CHECK_EQ(cmd(OC_CMD_PULSE, MS(10)), OC_REPLY_OUT_PULSE);
    CHECK(hw.output && hw.led);
    int64_t dl;
    CHECK(oc_ctrl_next_deadline(&ctrl, &dl));
    CHECK_EQ(dl, MS(10 + PULSE_MS));
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(10 + PULSE_MS) - 1), OC_REPLY_NONE);
    CHECK(hw.output);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(10 + PULSE_MS)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output && !hw.led);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(5000)), OC_REPLY_NONE); /* once only */
}

static void test_pulse_then_on_stays_on(void)
{
    setup(0);
    cmd(OC_CMD_PULSE, 0);
    CHECK_EQ(cmd(OC_CMD_ON, MS(100)), OC_REPLY_OUT_ON);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(PULSE_MS + 1000)), OC_REPLY_NONE);
    CHECK(hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_ON);
}

static void test_pulse_then_off_releases_now(void)
{
    setup(0);
    cmd(OC_CMD_PULSE, 0);
    CHECK_EQ(cmd(OC_CMD_OFF, MS(50)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(PULSE_MS)), OC_REPLY_NONE); /* stale */
}

static void test_pulse_restart(void)
{
    setup(0);
    cmd(OC_CMD_PULSE, 0);
    CHECK_EQ(cmd(OC_CMD_PULSE, MS(200)), OC_REPLY_OUT_PULSE);
    /* Old deadline (300 ms) is stale and must not release. */
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(PULSE_MS)), OC_REPLY_NONE);
    CHECK(hw.output);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(200 + PULSE_MS) - 1), OC_REPLY_NONE);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(200 + PULSE_MS)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output);
}

static void test_query_does_not_extend(void)
{
    setup(0);
    CHECK_EQ(cmd(OC_CMD_QUERY, 0), OC_REPLY_OUT_OFF);
    cmd(OC_CMD_PULSE, 0);
    int writes = hw.output_writes;
    CHECK_EQ(cmd(OC_CMD_QUERY, MS(150)), OC_REPLY_OUT_PULSE);
    CHECK_EQ(hw.output_writes, writes); /* query touches nothing */
    int64_t dl;
    oc_ctrl_next_deadline(&ctrl, &dl);
    CHECK_EQ(dl, MS(PULSE_MS));
    /* A query issued after the deadline reports OFF, not PULSE. */
    CHECK_EQ(cmd(OC_CMD_QUERY, MS(PULSE_MS)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output);
}

static void test_disconnect_during_on_and_pulse(void)
{
    setup(0);
    cmd(OC_CMD_ON, 0);
    oc_ctrl_disconnect(&ctrl);
    CHECK(!hw.output && !hw.led);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);

    oc_ctrl_connect(&ctrl, 2);
    CHECK_EQ(cmd_n(OC_CMD_PULSE, 1, 2, MS(1000)),
             OC_REPLY_OUT_PULSE);
    oc_ctrl_disconnect(&ctrl);
    CHECK(!hw.output && !hw.led);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(5000)), OC_REPLY_NONE);
}

static void test_stale_session_commands_dropped(void)
{
    setup(0);
    oc_ctrl_disconnect(&ctrl);
    /* Commands queued during session 1 arrive after disconnect. */
    CHECK_EQ(cmd_n(OC_CMD_ON, 1, 1, 0), OC_REPLY_NONE);
    CHECK(!hw.output);
    /* Reconnect as session 2: old-session commands still dropped. */
    oc_ctrl_connect(&ctrl, 2);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK_EQ(cmd_n(OC_CMD_ON, 1, 1, 0), OC_REPLY_NONE);
    CHECK(!hw.output);
    CHECK_EQ(cmd_n(OC_CMD_QUERY, 1, 2, 0), OC_REPLY_OUT_OFF);
    CHECK_EQ(ctrl.stale_dropped, 2);
    /* Session id 0 is never valid. */
    CHECK_EQ(cmd_n(OC_CMD_ON, 1, 0, 0), OC_REPLY_NONE);
}

static void test_max_on_time(void)
{
    setup(1000);
    cmd(OC_CMD_ON, 0);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(999)), OC_REPLY_NONE);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(1000)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output);

    /* Pulse longer than max-ON is clamped. */
    ctrl.cfg.pulse_us = 5000 * 1000;
    cmd(OC_CMD_PULSE, MS(2000));
    int64_t dl;
    oc_ctrl_next_deadline(&ctrl, &dl);
    CHECK_EQ(dl, MS(3000));
}

static void test_gpio_fault_releases_and_reports(void)
{
    setup(0);
    hw.fail_assert = 1;
    CHECK_EQ(cmd(OC_CMD_ON, 0), OC_REPLY_ERR_IO);
    CHECK(!hw.output && !hw.led);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK_EQ(ctrl.output_faults, 1);

    /* Fault while asserting during an active ON: released, OFF recorded. */
    cmd(OC_CMD_ON, 0);
    hw.fail_assert = 1;
    CHECK_EQ(cmd(OC_CMD_PULSE, MS(1)), OC_REPLY_ERR_IO);
    CHECK(!hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_led_fault_does_not_block_off(void)
{
    setup(0);
    cmd(OC_CMD_ON, 0);
    hw.fail_led = 1;
    CHECK_EQ(cmd(OC_CMD_OFF, MS(1)), OC_REPLY_OUT_OFF);
    CHECK(!hw.output);
    CHECK_EQ(ctrl.led_faults, 1);
}

/* ---- '3': burst of three presses ------------------------------------ */

static int64_t step_until_change(int64_t from, int64_t to, bool *level)
{
    for (int64_t t = from; t <= to; t += 1000) { /* 1 ms granularity */
        oc_ctrl_poll(&ctrl, t);
        if (hw.output != *level) {
            *level = hw.output;
            return t;
        }
    }
    return -1;
}

static void test_burst_three_presses(void)
{
    setup(0);
    CHECK_EQ(cmd_n(OC_CMD_PULSE, 3, 1, 0), OC_REPLY_OUT_PULSE);
    CHECK(hw.output && hw.led);
    /* Expected edges: release at 300, press 500, release 800,
     * press 1000, final release 1300. */
    int64_t want[] = {MS(300), MS(500), MS(800), MS(1000), MS(1300)};
    bool level = true;
    int64_t t = 0;
    for (int i = 0; i < 5; i++) {
        t = step_until_change(t + 1000, MS(2000), &level);
        CHECK_EQ(t, want[i]);
        CHECK_EQ(hw.led, hw.output); /* D4 follows each press */
    }
    CHECK(!hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_burst_replies_only_start_and_end(void)
{
    setup(0);
    cmd_n(OC_CMD_PULSE, 3, 1, 0);
    int offs = 0;
    for (int64_t t = 1000; t <= MS(1500); t += 1000) {
        oc_reply_t r = oc_ctrl_poll(&ctrl, t);
        if (r == OC_REPLY_OUT_OFF) offs++;
        CHECK(r == OC_REPLY_NONE || r == OC_REPLY_OUT_OFF);
    }
    CHECK_EQ(offs, 1);
}

static void test_burst_query_in_gap_reports_pulse(void)
{
    setup(0);
    cmd_n(OC_CMD_PULSE, 3, 1, 0);
    oc_ctrl_poll(&ctrl, MS(300));
    CHECK(!hw.output);
    CHECK_EQ(cmd(OC_CMD_QUERY, MS(400)), OC_REPLY_OUT_PULSE);
    int64_t dl;
    oc_ctrl_next_deadline(&ctrl, &dl);
    CHECK_EQ(dl, MS(500)); /* query did not move the schedule */
}

static void test_burst_cancelled_by_off_on_and_p(void)
{
    setup(0);
    cmd_n(OC_CMD_PULSE, 3, 1, 0);
    oc_ctrl_poll(&ctrl, MS(300));              /* in first gap */
    CHECK_EQ(cmd(OC_CMD_OFF, MS(350)), OC_REPLY_OUT_OFF);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(5000)), OC_REPLY_NONE);
    CHECK(!hw.output);

    cmd_n(OC_CMD_PULSE, 3, 1, MS(6000));
    CHECK_EQ(cmd(OC_CMD_ON, MS(6100)), OC_REPLY_OUT_ON);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(9000)), OC_REPLY_NONE);
    CHECK(hw.output);

    /* Single P during a burst replaces it with one press. */
    cmd_n(OC_CMD_PULSE, 3, 1, MS(10000));
    cmd(OC_CMD_PULSE, MS(10100));
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(10400)), OC_REPLY_OUT_OFF);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(12000)), OC_REPLY_NONE);
    CHECK(!hw.output);
}

static void test_burst_disconnect_in_gap_and_press(void)
{
    setup(0);
    cmd_n(OC_CMD_PULSE, 3, 1, 0);
    oc_ctrl_poll(&ctrl, MS(300));              /* gap */
    oc_ctrl_disconnect(&ctrl);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(600)), OC_REPLY_NONE);
    CHECK(!hw.output && !hw.led);

    oc_ctrl_connect(&ctrl, 2);
    cmd_n(OC_CMD_PULSE, 3, 2, MS(1000));
    oc_ctrl_poll(&ctrl, MS(1300));
    oc_ctrl_poll(&ctrl, MS(1500));             /* second press */
    CHECK(hw.output);
    oc_ctrl_disconnect(&ctrl);
    CHECK(!hw.output && !hw.led);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_burst_fault_mid_burst(void)
{
    setup(0);
    cmd_n(OC_CMD_PULSE, 3, 1, 0);
    oc_ctrl_poll(&ctrl, MS(300));
    hw.fail_assert = 1;                        /* next press fails */
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(500)), OC_REPLY_ERR_IO);
    CHECK(!hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_burst_late_service_resyncs(void)
{
    setup(0);
    cmd_n(OC_CMD_PULSE, 3, 1, 0);
    /* Owner task stalled 100 ms past the first release. */
    oc_ctrl_poll(&ctrl, MS(400));
    int64_t dl;
    oc_ctrl_next_deadline(&ctrl, &dl);
    CHECK_EQ(dl, MS(600)); /* full gap from now, not shortened */
}

/* ---- 'R': press until ADC >= threshold ------------------------------ */

static void script(const int32_t *v, int n)
{
    hw.adc = v;
    hw.adc_len = n;
    hw.adc_pos = 0;
}

/* Advance time in 1 ms steps, collecting non-NONE replies. */
static int run_until_final(int64_t from, int64_t to, oc_reply_t *out,
                           int max, int64_t *t_end)
{
    int k = 0;
    for (int64_t t = from; t <= to; t += 1000) {
        oc_reply_t r = oc_ctrl_poll(&ctrl, t);
        if (r != OC_REPLY_NONE && k < max) {
            out[k++] = r;
            if (oc_proto_reply_is_final(r)) {
                *t_end = t;
                return k;
            }
        }
    }
    *t_end = -1;
    return k;
}

static void test_run_reaches_threshold(void)
{
    setup(0);
    static const int32_t v[] = {400, 600, 800, 1050};
    script(v, 4);
    CHECK_EQ(cmd(OC_CMD_RUN, 0), OC_REPLY_RUN_START);
    CHECK_EQ(ctrl.last_mv, 400);
    CHECK(hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_RUN);
    /* Press 300 ms, settle 1000 ms, read: release at 300, read at 1300. */
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(300)), OC_REPLY_NONE);
    CHECK(!hw.output);
    CHECK_EQ(cmd(OC_CMD_QUERY, MS(800)), OC_REPLY_OUT_RUN);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(1300)), OC_REPLY_RUN_STEP);
    CHECK_EQ(ctrl.last_n, 1);
    CHECK_EQ(ctrl.last_mv, 600);
    CHECK(hw.output);                         /* second press */
    oc_reply_t got[8];
    int64_t tend;
    int k = run_until_final(MS(1301), MS(10000), got, 8, &tend);
    CHECK_EQ(k, 2);
    CHECK_EQ(got[0], OC_REPLY_RUN_STEP);     /* 800 after press 2 */
    CHECK_EQ(got[1], OC_REPLY_RUN_DONE);     /* 1050 after press 3 */
    CHECK_EQ(tend, MS(3 * 1300));
    CHECK_EQ(ctrl.last_n, 3);
    CHECK_EQ(ctrl.last_mv, 1050);
    CHECK(!hw.output && !hw.led);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_run_result_kept_when_command_arrives_at_the_end(void)
{
    static const oc_cmd_t late[] = {OC_CMD_QUERY, OC_CMD_OFF, OC_CMD_ADC_READ};
    static const oc_reply_t reply[] = {OC_REPLY_OUT_OFF, OC_REPLY_OUT_OFF,
                                       OC_REPLY_ADC};
    for (int i = 0; i < 3; i++) {
        setup(0);
        static const int32_t v[] = {400, 1050, 777};
        script(v, 3);
        cmd(OC_CMD_RUN, 0);
        CHECK_EQ(ended.kind, OC_REPLY_NONE);
        CHECK_EQ(oc_ctrl_poll(&ctrl, MS(300)), OC_REPLY_NONE);
        /* The command is handled before the owner polled the deadline. */
        CHECK_EQ(cmd(late[i], MS(1300)), reply[i]);
        CHECK_EQ(ended.kind, OC_REPLY_RUN_DONE);
        CHECK_EQ(ended.n, 1);
        CHECK_EQ(ended.mv, 1050); /* not overwritten by 'A' */
        cmd(OC_CMD_QUERY, MS(1301));
        CHECK_EQ(ended.kind, OC_REPLY_NONE); /* reported once */
    }
}

static void test_run_disabled_is_rejected_without_effect(void)
{
    static const int32_t v[] = {400, 600};
    setup(0);
    ctrl.cfg.run_enabled = false;
    script(v, 2);
    int writes = hw.output_writes;
    CHECK_EQ(cmd(OC_CMD_RUN, 0), OC_REPLY_ERR_UNKNOWN);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK_EQ(hw.output_writes, writes); /* never pressed */
    CHECK_EQ(cmd(OC_CMD_ON, 1), OC_REPLY_OUT_ON);
    CHECK_EQ(cmd(OC_CMD_RUN, 2), OC_REPLY_ERR_UNKNOWN);
    CHECK_EQ(ctrl.state, OC_STATE_ON);  /* and ON is not disturbed */
    CHECK(hw.output);
}

static void test_pulse_end_is_not_reported_as_result(void)
{
    setup(0);
    cmd(OC_CMD_PULSE, 0);
    CHECK_EQ(cmd(OC_CMD_ON, MS(PULSE_MS)), OC_REPLY_OUT_ON);
    CHECK_EQ(ended.kind, OC_REPLY_NONE);
}

static void test_run_already_above_threshold(void)
{
    setup(0);
    static const int32_t v[] = {1200};
    script(v, 1);
    int writes = hw.output_writes;
    CHECK_EQ(cmd(OC_CMD_RUN, 0), OC_REPLY_RUN_DONE);
    CHECK_EQ(ctrl.last_n, 0);
    CHECK_EQ(hw.output_writes, writes);       /* never pressed */
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

static void test_run_stops_on_wrap(void)
{
    setup(0);
    static const int32_t v[] = {700, 850, 950, 300};
    script(v, 4);
    cmd(OC_CMD_RUN, 0);
    oc_reply_t got[8];
    int64_t tend;
    int k = run_until_final(1000, MS(20000), got, 8, &tend);
    CHECK_EQ(k, 3);
    CHECK_EQ(got[2], OC_REPLY_RUN_WRAP);
    CHECK_EQ(ctrl.last_n, 3);
    CHECK_EQ(ctrl.last_mv, 300);
    CHECK(!hw.output);
}

static void test_run_small_dip_is_noise(void)
{
    setup(0);
    static const int32_t v[] = {700, 800, 750, 1100}; /* -50 mV < 100 */
    script(v, 4);
    cmd(OC_CMD_RUN, 0);
    oc_reply_t got[8];
    int64_t tend;
    int k = run_until_final(1000, MS(20000), got, 8, &tend);
    CHECK_EQ(got[k - 1], OC_REPLY_RUN_DONE);
    CHECK_EQ(ctrl.last_n, 3);
}

static void test_run_press_limit(void)
{
    setup(0);
    static const int32_t v[] = {100, 200, 300, 400, 500, 600, 700};
    script(v, 7);
    cmd(OC_CMD_RUN, 0);
    oc_reply_t got[16];
    int64_t tend;
    int k = run_until_final(1000, MS(30000), got, 16, &tend);
    CHECK_EQ(got[k - 1], OC_REPLY_RUN_LIMIT);
    CHECK_EQ(ctrl.last_n, 5);                 /* run_max_presses */
    CHECK_EQ(hw.adc_pos, 6);                  /* baseline + 5 reads */
    CHECK(!hw.output);
}

static void test_run_timeout(void)
{
    setup(0);
    ctrl.cfg.run_timeout_us = 2500 * 1000;    /* < two full steps */
    static const int32_t v[] = {100, 200, 300, 400};
    script(v, 4);
    cmd(OC_CMD_RUN, 0);
    oc_reply_t got[8];
    int64_t tend;
    int k = run_until_final(1000, MS(20000), got, 8, &tend);
    CHECK_EQ(got[k - 1], OC_REPLY_RUN_TIME);
    CHECK_EQ(ctrl.last_n, 2);
    CHECK(!hw.output);
}

static void test_run_cancel_and_disconnect(void)
{
    setup(0);
    static const int32_t v[] = {100, 200, 300};
    script(v, 3);
    cmd(OC_CMD_RUN, 0);
    CHECK(hw.output);
    CHECK_EQ(cmd(OC_CMD_OFF, MS(100)), OC_REPLY_OUT_OFF); /* mid-press */
    CHECK(!hw.output);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(5000)), OC_REPLY_NONE);
    CHECK_EQ(hw.adc_pos, 1);                 /* no further reads */

    script(v, 3);
    cmd(OC_CMD_RUN, MS(6000));
    oc_ctrl_poll(&ctrl, MS(6300));           /* settling */
    oc_ctrl_disconnect(&ctrl);
    CHECK(!hw.output && !hw.led);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(9000)), OC_REPLY_NONE);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);

    /* P during a run replaces it with a single press. */
    oc_ctrl_connect(&ctrl, 1);
    script(v, 3);
    cmd(OC_CMD_RUN, MS(10000));
    cmd(OC_CMD_PULSE, MS(10100));
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(10400)), OC_REPLY_OUT_OFF);
    CHECK_EQ(oc_ctrl_poll(&ctrl, MS(13000)), OC_REPLY_NONE);
}

static void test_run_from_on_releases_first(void)
{
    setup(0);
    static const int32_t v[] = {1500};
    script(v, 1);
    cmd(OC_CMD_ON, 0);
    CHECK(hw.output);
    CHECK_EQ(cmd(OC_CMD_RUN, MS(10)), OC_REPLY_RUN_DONE);
    CHECK(!hw.output && !hw.led);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
}

static void test_run_adc_faults(void)
{
    setup(0);
    script(NULL, 0);                          /* baseline read fails */
    CHECK_EQ(cmd(OC_CMD_RUN, 0), OC_REPLY_ERR_ADC);
    CHECK(!hw.output);
    CHECK_EQ(cmd(OC_CMD_ADC_READ, 0), OC_REPLY_ERR_ADC);

    static const int32_t v[] = {100, 200};
    script(v, 2);
    hw.adc_fail_at = 1;                       /* first settle read fails */
    cmd(OC_CMD_RUN, MS(100));
    oc_reply_t got[4];
    int64_t tend;
    int k = run_until_final(MS(101), MS(5000), got, 4, &tend);
    CHECK_EQ(got[k - 1], OC_REPLY_ERR_ADC);
    CHECK(!hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
}

static void test_threshold_and_adc_commands(void)
{
    setup(0);
    CHECK_EQ(ctrl.threshold_mv, 1000);
    oc_command_t t = {OC_CMD_THRESHOLD, 1, true, 1250};
    CHECK_EQ(oc_ctrl_command(&ctrl, &t, 1, 0, &ended), OC_REPLY_THR);
    CHECK_EQ(ctrl.threshold_mv, 1250);
    oc_command_t q = {OC_CMD_THRESHOLD, 1, false, 0};
    CHECK_EQ(oc_ctrl_command(&ctrl, &q, 1, 0, &ended), OC_REPLY_THR);
    CHECK_EQ(ctrl.threshold_mv, 1250);
    static const int32_t v[] = {873};
    script(v, 1);
    CHECK_EQ(cmd(OC_CMD_ADC_READ, 0), OC_REPLY_ADC);
    CHECK_EQ(ctrl.last_mv, 873);
    CHECK(!hw.output);
}

static void test_run_press_fault(void)
{
    setup(0);
    static const int32_t v[] = {100, 200};
    script(v, 2);
    hw.fail_assert = 1;
    CHECK_EQ(cmd(OC_CMD_RUN, 0), OC_REPLY_ERR_IO);
    CHECK(!hw.output);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK(!oc_ctrl_next_deadline(&ctrl, NULL));
}

/* ---- Load simulation: models oc_ctrl_task's loop -------------------- */

#define QCAP 8
typedef struct { oc_cmd_t cmd; uint32_t session; } qitem_t; /* count 1 */
static qitem_t q[QCAP];
static int qhead, qlen;
static bool release_pending;
static int busy_replies, off_replies;

static bool q_push(oc_cmd_t c, uint32_t s)
{
    if (qlen == QCAP) {
        busy_replies++; /* producer answers ERR=BUSY */
        return false;
    }
    q[(qhead + qlen) % QCAP] = (qitem_t){c, s};
    qlen++;
    return true;
}

/* One wake-up of the owner task: release first, poll, then one item. */
static void service(int64_t now)
{
    if (release_pending) {
        release_pending = false;
        oc_ctrl_disconnect(&ctrl);
    }
    if (oc_ctrl_poll(&ctrl, now) == OC_REPLY_OUT_OFF) {
        off_replies++;
    }
    if (qlen) {
        qitem_t it = q[qhead];
        qhead = (qhead + 1) % QCAP;
        qlen--;
        cmd_n(it.cmd, 1, it.session, now);
    }
}

static void test_expiry_under_query_flood(void)
{
    setup(0);
    qhead = qlen = 0;
    busy_replies = off_replies = 0;
    cmd(OC_CMD_PULSE, 0);
    /* Producer floods queries 4x faster than the consumer drains. */
    int64_t t;
    bool released_at_deadline = false;
    for (t = 0; t <= MS(400); t += 250) {
        for (int k = 0; k < 4; k++) {
            q_push(OC_CMD_QUERY, 1);
        }
        service(t);
        if (t >= MS(PULSE_MS) && !released_at_deadline) {
            released_at_deadline = !hw.output;
            CHECK(!hw.output); /* released within one service step */
        }
    }
    CHECK(released_at_deadline);
    CHECK(busy_replies > 0);
    CHECK_EQ(off_replies, 1);
}

static void test_disconnect_with_saturated_queue(void)
{
    setup(0);
    qhead = qlen = 0;
    busy_replies = 0;
    cmd(OC_CMD_ON, 0);
    while (q_push(OC_CMD_ON, 1)) {
    }
    CHECK_EQ(qlen, QCAP);
    /* Disconnect arrives while the queue is full: the release flag
     * (task notification on target) cannot be lost. */
    release_pending = true;
    service(MS(1));
    CHECK(!hw.output && !hw.led);
    /* Drain the remaining stale ON commands: none may re-assert. */
    for (int i = 0; i < QCAP + 2; i++) {
        service(MS(2 + i));
        CHECK(!hw.output);
    }
    CHECK_EQ(ctrl.stale_dropped, QCAP);
    /* Reconnect: OFF, new commands accepted. */
    oc_ctrl_connect(&ctrl, 2);
    CHECK_EQ(cmd_n(OC_CMD_QUERY, 1, 2, MS(50)),
             OC_REPLY_OUT_OFF);
}

int main(void)
{
    RUN(test_init_releases);
    RUN(test_on_then_off);
    RUN(test_pulse_expires);
    RUN(test_pulse_then_on_stays_on);
    RUN(test_pulse_then_off_releases_now);
    RUN(test_pulse_restart);
    RUN(test_query_does_not_extend);
    RUN(test_disconnect_during_on_and_pulse);
    RUN(test_stale_session_commands_dropped);
    RUN(test_max_on_time);
    RUN(test_gpio_fault_releases_and_reports);
    RUN(test_led_fault_does_not_block_off);
    RUN(test_burst_three_presses);
    RUN(test_burst_replies_only_start_and_end);
    RUN(test_burst_query_in_gap_reports_pulse);
    RUN(test_burst_cancelled_by_off_on_and_p);
    RUN(test_burst_disconnect_in_gap_and_press);
    RUN(test_burst_fault_mid_burst);
    RUN(test_burst_late_service_resyncs);
    RUN(test_run_reaches_threshold);
    RUN(test_run_result_kept_when_command_arrives_at_the_end);
    RUN(test_run_disabled_is_rejected_without_effect);
    RUN(test_pulse_end_is_not_reported_as_result);
    RUN(test_run_already_above_threshold);
    RUN(test_run_stops_on_wrap);
    RUN(test_run_small_dip_is_noise);
    RUN(test_run_press_limit);
    RUN(test_run_timeout);
    RUN(test_run_cancel_and_disconnect);
    RUN(test_run_from_on_releases_first);
    RUN(test_run_adc_faults);
    RUN(test_threshold_and_adc_commands);
    RUN(test_run_press_fault);
    RUN(test_expiry_under_query_flood);
    RUN(test_disconnect_with_saturated_queue);
    TEST_EXIT();
}
