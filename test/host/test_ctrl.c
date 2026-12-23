#include <string.h>

#include "oc_ctrl_core.h"
#include "test_util.h"

#define MS(x) ((int64_t)(x) * 1000)
#define PULSE_MS 300
#define GAP_MS 200

/* ---- Fake hardware ------------------------------------------------- */

typedef struct {
    bool output;          /* true = asserted (sinking)        */
    bool led;
    int output_writes;
    int fail_assert;      /* fail next N asserting writes     */
    int fail_all_output;  /* fail next N writes of any kind   */
    int fail_led;
} fake_hw_t;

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

static void setup(uint32_t max_on_ms)
{
    memset(&hw, 0, sizeof hw);
    hw.output = true; /* pretend the pin powered up asserted */
    hw.led = true;
    oc_ctrl_config_t cfg = {
        .hw = {fake_write_output, fake_write_led, &hw},
        .pulse_us = PULSE_MS * 1000,
        .gap_us = GAP_MS * 1000,
        .max_on_us = max_on_ms * 1000,
    };
    oc_ctrl_init(&ctrl, &cfg);
    oc_ctrl_connect(&ctrl, 1);
}

static oc_reply_t cmd_n(oc_cmd_t c, uint8_t n, uint32_t session, int64_t t)
{
    oc_command_t x = {c, n};
    return oc_ctrl_command(&ctrl, &x, session, t);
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
    RUN(test_expiry_under_query_flood);
    RUN(test_disconnect_with_saturated_queue);
    TEST_EXIT();
}
