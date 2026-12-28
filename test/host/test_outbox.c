/* Replies that must survive a period without free BLE buffers. */
#include <string.h>

#include "oc_outbox.h"
#include "test_util.h"

typedef struct {
    int free;       /* sends that will still succeed */
    char log[256];  /* what the central received     */
} link_t;

static link_t lk;
static oc_outbox_t box;

static bool fake_send(void *ctx, const oc_msg_t *msg, bool essential)
{
    link_t *l = ctx;
    (void)essential;
    if (l->free <= 0) {
        return false;
    }
    l->free--;
    char text[24];
    oc_proto_format(msg, text, sizeof text);
    text[strcspn(text, "\r")] = '|';
    text[strcspn(text, "\n")] = '\0';
    strncat(l->log, text, sizeof l->log - strlen(l->log) - 1);
    return true;
}

static void setup(int free)
{
    memset(&lk, 0, sizeof lk);
    lk.free = free;
    oc_outbox_clear(&box);
}

static void submit(oc_reply_t kind, int32_t n, int32_t mv, bool essential,
                   oc_reply_t state)
{
    const oc_msg_t m = {.kind = kind, .n = n, .mv = mv, .thr = 1250};
    oc_outbox_submit(&box, &m, essential, state, fake_send, &lk);
}

static bool flush(oc_reply_t state)
{
    return oc_outbox_flush(&box, state, fake_send, &lk);
}

#define CHECK_LOG(want) CHECK(strcmp(lk.log, (want)) == 0)

static void test_sent_directly_when_buffers_free(void)
{
    setup(9);
    submit(OC_REPLY_RUN_DONE, 4, 1302, true, OC_REPLY_OUT_OFF);
    CHECK_LOG("DONE N=4 1302mV|");
    CHECK(!oc_outbox_pending(&box));
}

static void test_missed_result_is_delivered_unchanged(void)
{
    static const struct { oc_reply_t kind; const char *text; } r[] = {
        {OC_REPLY_RUN_DONE, "DONE N=4 1302mV|"},
        {OC_REPLY_RUN_WRAP, "WRAP N=4 1302mV|"},
        {OC_REPLY_RUN_LIMIT, "LIMIT N=4 1302mV|"},
        {OC_REPLY_RUN_TIME, "TIME N=4 1302mV|"},
        {OC_REPLY_ERR_ADC, "ERR=ADC|"},
        {OC_REPLY_ERR_IO, "ERR=IO|"},
    };
    for (size_t i = 0; i < sizeof r / sizeof r[0]; i++) {
        setup(0);
        submit(r[i].kind, 4, 1302, true, OC_REPLY_OUT_OFF);
        CHECK(oc_outbox_pending(&box));
        CHECK(!flush(OC_REPLY_OUT_OFF)); /* still no buffers: keep it */
        lk.free = 9;
        CHECK(flush(OC_REPLY_OUT_OFF));
        CHECK_LOG(r[i].text);
        CHECK(flush(OC_REPLY_OUT_OFF));  /* delivered once only */
        CHECK_LOG(r[i].text);
    }
}

static void test_missed_state_is_sent_as_current_state(void)
{
    setup(0);
    submit(OC_REPLY_OUT_PULSE, 0, 0, true, OC_REPLY_OUT_PULSE);
    lk.free = 9;
    CHECK(flush(OC_REPLY_OUT_OFF));
    CHECK_LOG("OUT=OFF|");
}

static void test_non_essential_is_dropped(void)
{
    setup(0);
    submit(OC_REPLY_RUN_STEP, 2, 950, false, OC_REPLY_OUT_RUN);
    CHECK(!oc_outbox_pending(&box));
}

static void test_missed_result_survives_later_state_change(void)
{
    setup(0);
    submit(OC_REPLY_RUN_DONE, 4, 1302, true, OC_REPLY_OUT_OFF);
    submit(OC_REPLY_OUT_ON, 0, 0, true, OC_REPLY_OUT_ON);
    lk.free = 1; /* room for one: the result goes first */
    CHECK(!flush(OC_REPLY_OUT_ON));
    lk.free = 9;
    CHECK(flush(OC_REPLY_OUT_ON));
    CHECK_LOG("DONE N=4 1302mV|OUT=ON|");
}

static void test_missed_result_precedes_next_reply(void)
{
    setup(0);
    submit(OC_REPLY_RUN_DONE, 4, 1302, true, OC_REPLY_OUT_OFF);
    lk.free = 9;
    submit(OC_REPLY_OUT_ON, 0, 0, true, OC_REPLY_OUT_ON);
    CHECK_LOG("DONE N=4 1302mV|OUT=ON|");
}

static void test_new_state_reply_supersedes_missed_state(void)
{
    setup(0);
    submit(OC_REPLY_OUT_PULSE, 0, 0, true, OC_REPLY_OUT_PULSE);
    lk.free = 9;
    submit(OC_REPLY_OUT_ON, 0, 0, true, OC_REPLY_OUT_ON);
    CHECK_LOG("OUT=ON|"); /* not twice */
    CHECK(!oc_outbox_pending(&box));
}

static void test_clear_forgets_old_session(void)
{
    setup(0);
    submit(OC_REPLY_RUN_DONE, 4, 1302, true, OC_REPLY_OUT_OFF);
    oc_outbox_clear(&box);
    lk.free = 9;
    CHECK(flush(OC_REPLY_OUT_OFF));
    CHECK_LOG("");
}

int main(void)
{
    RUN(test_sent_directly_when_buffers_free);
    RUN(test_missed_result_is_delivered_unchanged);
    RUN(test_missed_state_is_sent_as_current_state);
    RUN(test_non_essential_is_dropped);
    RUN(test_missed_result_survives_later_state_change);
    RUN(test_missed_result_precedes_next_reply);
    RUN(test_new_state_reply_supersedes_missed_state);
    RUN(test_clear_forgets_old_session);
    TEST_EXIT();
}
