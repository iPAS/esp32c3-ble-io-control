/* Replies waiting for the BLE sender: order, limits and what is dropped. */
#include <string.h>

#include "oc_outbox.h"
#include "test_util.h"

static oc_outbox_t box;

static bool push(oc_reply_t kind, int32_t n, bool essential)
{
    const oc_outbox_item_t it = {
        .msg = {.kind = kind, .n = n, .mv = 1302, .thr = 1250},
        .session = 7,
        .essential = essential,
    };
    return oc_outbox_push(&box, &it);
}

/* Take the next reply and compare kind and press count. */
static bool next_is(oc_reply_t kind, int32_t n)
{
    oc_outbox_item_t it = {0};
    return oc_outbox_take(&box, &it) && it.msg.kind == kind && it.msg.n == n;
}

static bool empty(void)
{
    oc_outbox_item_t it;
    return !oc_outbox_take(&box, &it);
}

static void setup(void)
{
    memset(&box, 0, sizeof box);
}

static void test_replies_come_out_in_order_and_complete(void)
{
    setup();
    CHECK(push(OC_REPLY_RUN_DONE, 4, true));
    CHECK(push(OC_REPLY_OUT_ON, 0, true));
    CHECK(push(OC_REPLY_THR, 0, false));
    oc_outbox_item_t it = {0};
    CHECK(oc_outbox_take(&box, &it));
    CHECK_EQ(it.msg.kind, OC_REPLY_RUN_DONE);
    CHECK_EQ(it.msg.n, 4);
    CHECK_EQ(it.msg.mv, 1302);
    CHECK_EQ(it.msg.thr, 1250);
    CHECK_EQ(it.session, 7);
    CHECK(it.essential);
    CHECK(next_is(OC_REPLY_OUT_ON, 0));
    CHECK(oc_outbox_take(&box, &it));
    CHECK(!it.essential);
    CHECK(empty());
}

static void test_several_results_are_all_kept(void)
{
    setup();
    for (int i = 0; i < 3; i++) {
        CHECK(push(OC_REPLY_RUN_DONE, i, true));
    }
    for (int i = 0; i < 3; i++) {
        CHECK(next_is(OC_REPLY_RUN_DONE, i));
    }
}

static void test_full_drops_new_status_reply(void)
{
    setup();
    for (int i = 0; i < OC_OUTBOX_LEN; i++) {
        CHECK(push(OC_REPLY_OUT_OFF, i, false));
    }
    CHECK(!push(OC_REPLY_OUT_OFF, 99, false));
    for (int i = 0; i < OC_OUTBOX_LEN; i++) {
        CHECK(next_is(OC_REPLY_OUT_OFF, i));
    }
    CHECK(empty());
}

static void test_full_result_evicts_oldest_status_reply(void)
{
    setup();
    CHECK(push(OC_REPLY_OUT_ON, 1, true));
    for (int i = 1; i < OC_OUTBOX_LEN; i++) {
        push(OC_REPLY_RUN_STEP, i, false);
    }
    CHECK(!push(OC_REPLY_RUN_DONE, 50, true));
    CHECK(next_is(OC_REPLY_OUT_ON, 1));
    for (int i = 2; i < OC_OUTBOX_LEN; i++) {
        CHECK(next_is(OC_REPLY_RUN_STEP, i));
    }
    CHECK(next_is(OC_REPLY_RUN_DONE, 50));
    CHECK(empty());
}

static void test_full_evicts_old_state_before_result(void)
{
    setup();
    CHECK(push(OC_REPLY_RUN_WRAP, 1, true));
    for (int i = 1; i < OC_OUTBOX_LEN; i++) {
        push(OC_REPLY_OUT_PULSE, i, true);
    }
    CHECK(!push(OC_REPLY_OUT_OFF, 60, true));
    CHECK(next_is(OC_REPLY_RUN_WRAP, 1));
    for (int i = 2; i < OC_OUTBOX_LEN; i++) {
        CHECK(next_is(OC_REPLY_OUT_PULSE, i));
    }
    CHECK(next_is(OC_REPLY_OUT_OFF, 60)); /* the latest state survives */
}

static void test_full_of_results_keeps_newest(void)
{
    setup();
    for (int i = 0; i < OC_OUTBOX_LEN; i++) {
        push(OC_REPLY_RUN_DONE, i, true);
    }
    CHECK(!push(OC_REPLY_RUN_DONE, 70, true));
    for (int i = 1; i < OC_OUTBOX_LEN; i++) {
        CHECK(next_is(OC_REPLY_RUN_DONE, i));
    }
    CHECK(next_is(OC_REPLY_RUN_DONE, 70));
}

static void test_clear_forgets_old_session(void)
{
    setup();
    CHECK(push(OC_REPLY_RUN_DONE, 4, true));
    oc_outbox_clear(&box);
    CHECK(empty());
}

int main(void)
{
    RUN(test_replies_come_out_in_order_and_complete);
    RUN(test_several_results_are_all_kept);
    RUN(test_full_drops_new_status_reply);
    RUN(test_full_result_evicts_oldest_status_reply);
    RUN(test_full_evicts_old_state_before_result);
    RUN(test_full_of_results_keeps_newest);
    RUN(test_clear_forgets_old_session);
    TEST_EXIT();
}
