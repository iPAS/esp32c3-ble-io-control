#include <string.h>

#include "oc_ctrl_core.h"
#include "test_util.h"

#define MS(x) ((int64_t)(x) * 1000)
#define PULSE_MS 300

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
        .max_on_us = max_on_ms * 1000,
    };
    oc_ctrl_init(&ctrl, &cfg);
    oc_ctrl_connect(&ctrl, 1);
}

static oc_reply_t cmd(oc_cmd_t c, int64_t t)
{
    return oc_ctrl_command(&ctrl, c, 1, t);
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
    CHECK_EQ(oc_ctrl_command(&ctrl, OC_CMD_PULSE, 2, MS(1000)),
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
    CHECK_EQ(oc_ctrl_command(&ctrl, OC_CMD_ON, 1, 0), OC_REPLY_NONE);
    CHECK(!hw.output);
    /* Reconnect as session 2: old-session commands still dropped. */
    oc_ctrl_connect(&ctrl, 2);
    CHECK_EQ(ctrl.state, OC_STATE_OFF);
    CHECK_EQ(oc_ctrl_command(&ctrl, OC_CMD_ON, 1, 0), OC_REPLY_NONE);
    CHECK(!hw.output);
    CHECK_EQ(oc_ctrl_command(&ctrl, OC_CMD_QUERY, 2, 0), OC_REPLY_OUT_OFF);
    CHECK_EQ(ctrl.stale_dropped, 2);
    /* Session id 0 is never valid. */
    CHECK_EQ(oc_ctrl_command(&ctrl, OC_CMD_ON, 0, 0), OC_REPLY_NONE);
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

/* ---- Load simulation: models oc_ctrl_task's loop -------------------- */

#define QCAP 8
typedef struct { oc_cmd_t cmd; uint32_t session; } qitem_t;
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
        oc_ctrl_command(&ctrl, it.cmd, it.session, now);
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
    CHECK_EQ(oc_ctrl_command(&ctrl, OC_CMD_QUERY, 2, MS(50)),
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
    RUN(test_expiry_under_query_flood);
    RUN(test_disconnect_with_saturated_queue);
    TEST_EXIT();
}
