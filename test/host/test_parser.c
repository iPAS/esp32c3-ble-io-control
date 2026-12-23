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
        {'?', OC_CMD_QUERY, 1},
    };
    static const char *endings[] = {"", "\r", "\n", "\r\n"};

    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        for (size_t e = 0; e < 4; e++) {
            char buf[4];
            buf[0] = cmds[i].c;
            size_t el = strlen(endings[e]);
            memcpy(buf + 1, endings[e], el);
            oc_command_t got = {(oc_cmd_t)-1, 0};
            CHECK_EQ(parse(buf, 1 + el, &got), OC_PARSE_OK);
            CHECK_EQ(got.cmd, cmds[i].cmd);
            CHECK_EQ(got.count, cmds[i].count);
        }
    }
}

static void expect_reject(const char *s, size_t n, oc_parse_result_t want)
{
    oc_command_t got = {(oc_cmd_t)0x5a5a, 0xa5};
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
    RUN(test_reply_texts);
    TEST_EXIT();
}
