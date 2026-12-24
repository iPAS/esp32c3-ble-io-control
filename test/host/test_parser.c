#include <string.h>

#include "oc_proto.h"
#include "test_util.h"

static oc_parse_result_t parse(const char *s, size_t n, oc_command_t *cmd)
{
    return oc_proto_parse((const uint8_t *)s, n, cmd);
}

static void test_valid_commands_all_line_endings(void)
{
    static const struct { char c; oc_cmd_t cmd; uint8_t count; } cmds[] = {
        {'1', OC_CMD_ON, 1}, {'0', OC_CMD_OFF, 1},
        {'P', OC_CMD_PULSE, 1}, {'3', OC_CMD_PULSE, 3},
        {'?', OC_CMD_QUERY, 1}, {'A', OC_CMD_ADC_READ, 1},
        {'R', OC_CMD_RUN, 1}, {'T', OC_CMD_THRESHOLD, 1},
    };
    static const char *endings[] = {"", "\r", "\n", "\r\n"};

    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        for (size_t e = 0; e < 4; e++) {
            char buf[4];
            buf[0] = cmds[i].c;
            size_t el = strlen(endings[e]);
            memcpy(buf + 1, endings[e], el);
            oc_command_t got = {(oc_cmd_t)-1, 0, false, 0};
            CHECK_EQ(parse(buf, 1 + el, &got), OC_PARSE_OK);
            CHECK_EQ(got.cmd, cmds[i].cmd);
            CHECK_EQ(got.count, cmds[i].count);
        }
    }
}

static void expect_reject(const char *s, size_t n, oc_parse_result_t want)
{
    oc_command_t got = {(oc_cmd_t)0x5a5a, 0xa5, false, 0};
    CHECK_EQ(parse(s, n, &got), want);
    CHECK_EQ(got.cmd, (oc_cmd_t)0x5a5a); /* output untouched */
    CHECK_EQ(got.count, 0xa5);
}

static void test_invalid_inputs(void)
{
    expect_reject("", 0, OC_PARSE_EMPTY);
    oc_command_t c;
    CHECK_EQ(oc_proto_parse(NULL, 1, &c), OC_PARSE_EMPTY);

    expect_reject("\0", 1, OC_PARSE_INVALID);     /* NUL         */
    expect_reject("\x01", 1, OC_PARSE_INVALID);   /* raw 0x01    */
    expect_reject("\x00\x01", 2, OC_PARSE_INVALID);
    expect_reject("X", 1, OC_PARSE_INVALID);
    expect_reject("p", 1, OC_PARSE_INVALID);      /* case strict */
    expect_reject("10", 2, OC_PARSE_INVALID);     /* multi       */
    expect_reject("01", 2, OC_PARSE_INVALID);
    expect_reject("1\0", 2, OC_PARSE_INVALID);
    expect_reject("1 ", 2, OC_PARSE_INVALID);
    expect_reject("\r", 1, OC_PARSE_INVALID);
    expect_reject("\n", 1, OC_PARSE_INVALID);
    expect_reject("\r\n", 2, OC_PARSE_INVALID);
    expect_reject("1\n\r", 3, OC_PARSE_INVALID);  /* LFCR        */
    expect_reject("1\r\r", 3, OC_PARSE_INVALID);
    expect_reject("1\n\n", 3, OC_PARSE_INVALID);
    expect_reject("1\r1", 3, OC_PARSE_INVALID);
    expect_reject("1\xff", 2, OC_PARSE_INVALID);  /* binary      */
    expect_reject("3P", 2, OC_PARSE_INVALID);     /* old form    */
    expect_reject("33", 2, OC_PARSE_INVALID);
    expect_reject("2", 1, OC_PARSE_INVALID);      /* only '3'    */
    expect_reject("9", 1, OC_PARSE_INVALID);
    expect_reject("1\r\n0", 4, OC_PARSE_TOO_LONG);/* overflow    */
    expect_reject("1\r\n\r\n", 5, OC_PARSE_TOO_LONG);

    char big[512];
    memset(big, '1', sizeof big);
    expect_reject(big, sizeof big, OC_PARSE_TOO_LONG);
}

static void test_threshold_values(void)
{
    static const struct { const char *s; int32_t v; } ok[] = {
        {"T1", 1}, {"T1250", 1250}, {"T01250", 1250}, {"T60000", 60000},
        {"T1250\r", 1250}, {"T1250\n", 1250}, {"T1250\r\n", 1250},
        {"T00007", 7}, {"T0007", 7}, {"T000007", -1},
    };
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        oc_command_t c = {0};
        oc_parse_result_t r = parse(ok[i].s, strlen(ok[i].s), &c);
        if (ok[i].v < 0) {
            CHECK(r != OC_PARSE_OK); /* more than 5 digits */
            continue;
        }
        CHECK_EQ(r, OC_PARSE_OK);
        CHECK_EQ(c.cmd, OC_CMD_THRESHOLD);
        CHECK(c.has_value);
        CHECK_EQ(c.value, ok[i].v);
    }
    oc_command_t q = {0};
    CHECK_EQ(parse("T", 1, &q), OC_PARSE_OK);
    CHECK(!q.has_value);

    expect_reject("T0", 2, OC_PARSE_INVALID);       /* zero          */
    expect_reject("T60001", 6, OC_PARSE_INVALID);   /* above max     */
    expect_reject("T99999", 6, OC_PARSE_INVALID);
    expect_reject("T-5", 3, OC_PARSE_INVALID);      /* sign          */
    expect_reject("T 12", 4, OC_PARSE_INVALID);     /* space         */
    expect_reject("T12a", 4, OC_PARSE_INVALID);
    expect_reject("T1.2", 4, OC_PARSE_INVALID);     /* no decimals   */
    expect_reject("t100", 4, OC_PARSE_INVALID);     /* case          */
    expect_reject("T12\n\r", 5, OC_PARSE_INVALID);
    expect_reject("T123456", 7, OC_PARSE_INVALID);  /* 6 digits      */
    expect_reject("T12345\r\n0", 9, OC_PARSE_TOO_LONG);
    expect_reject("R1", 2, OC_PARSE_INVALID);
    expect_reject("A\r\n\r", 4, OC_PARSE_TOO_LONG);
    expect_reject("RR", 2, OC_PARSE_INVALID);
}

static void test_formatted_replies(void)
{
    char b[32];
    struct { oc_msg_t m; const char *want; } cases[] = {
        {{OC_REPLY_THR, 0, 0, 1250}, "THR=1250\r\n"},
        {{OC_REPLY_ADC, 0, 873, 0}, "ADC=873\r\n"},
        {{OC_REPLY_RUN_START, 0, 873, 1250}, "RUN 873/1250mV\r\n"},
        {{OC_REPLY_RUN_STEP, 1, 950, 0}, "STEP N=1 950mV\r\n"},
        {{OC_REPLY_RUN_DONE, 4, 1302, 0}, "DONE N=4 1302mV\r\n"},
        {{OC_REPLY_RUN_WRAP, 3, 200, 0}, "WRAP N=3 200mV\r\n"},
        {{OC_REPLY_RUN_LIMIT, 20, 1100, 0}, "LIMIT N=20 1100mV\r\n"},
        {{OC_REPLY_RUN_TIME, 9, 1100, 0}, "TIME N=9 1100mV\r\n"},
        {{OC_REPLY_OUT_RUN, 0, 0, 0}, "OUT=RUN\r\n"},
        {{OC_REPLY_ERR_ADC, 0, 0, 0}, "ERR=ADC\r\n"},
        {{OC_REPLY_OUT_ON, 0, 0, 0}, "OUT=ON\r\n"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        size_t n = oc_proto_format(&cases[i].m, b, sizeof b);
        CHECK(strcmp(b, cases[i].want) == 0);
        CHECK_EQ(n, strlen(cases[i].want));
    }
    /* Worst case fits a 20-byte notification (MTU 23). */
    oc_msg_t worst = {OC_REPLY_RUN_LIMIT, 99, 60000, 0};
    CHECK(oc_proto_format(&worst, b, sizeof b) <= 20);
    oc_msg_t worst2 = {OC_REPLY_RUN_START, 0, 60000, 60000};
    CHECK(oc_proto_format(&worst2, b, sizeof b) <= 20);
    oc_msg_t none = {OC_REPLY_NONE, 0, 0, 0};
    CHECK_EQ(oc_proto_format(&none, b, sizeof b), 0);
}

static void test_reply_texts(void)
{
    CHECK(strcmp(oc_proto_reply_text(OC_REPLY_OUT_ON), "OUT=ON\r\n") == 0);
    CHECK(strcmp(oc_proto_reply_text(OC_REPLY_OUT_OFF), "OUT=OFF\r\n") == 0);
    CHECK(strcmp(oc_proto_reply_text(OC_REPLY_OUT_PULSE),
                 "OUT=PULSE\r\n") == 0);
    CHECK(strcmp(oc_proto_reply_text(OC_REPLY_ERR_UNKNOWN),
                 "ERR=UNKNOWN\r\n") == 0);
    CHECK(strcmp(oc_proto_reply_text(OC_REPLY_ERR_BUSY), "ERR=BUSY\r\n") == 0);
    CHECK(strcmp(oc_proto_reply_text(OC_REPLY_NONE), "") == 0);
}

int main(void)
{
    RUN(test_valid_commands_all_line_endings);
    RUN(test_invalid_inputs);
    RUN(test_threshold_values);
    RUN(test_formatted_replies);
    RUN(test_reply_texts);
    TEST_EXIT();
}
