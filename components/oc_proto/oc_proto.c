#include "oc_proto.h"

#include <stdbool.h>

static bool decode_byte(uint8_t b, oc_command_t *c)
{
    c->count = 1;
    switch (b) {
    case '1': c->cmd = OC_CMD_ON;    return true;
    case '0': c->cmd = OC_CMD_OFF;   return true;
    case 'P': c->cmd = OC_CMD_PULSE; return true;
    case '3': c->cmd = OC_CMD_PULSE; c->count = 3; return true;
    case '?': c->cmd = OC_CMD_QUERY; return true;
    default:  return false;
    }
}

/* Bytes after the command must be "", "\r", "\n" or "\r\n". */
static bool valid_terminator(const uint8_t *t, size_t n)
{
    switch (n) {
    case 0:  return true;
    case 1:  return t[0] == '\r' || t[0] == '\n';
    case 2:  return t[0] == '\r' && t[1] == '\n';
    default: return false;
    }
}

oc_parse_result_t oc_proto_parse(const uint8_t *buf, size_t len,
                                 oc_command_t *out)
{
    if (len == 0 || buf == NULL) {
        return OC_PARSE_EMPTY;
    }
    if (len > OC_PROTO_MAX_WRITE_LEN) {
        return OC_PARSE_TOO_LONG;
    }

    oc_command_t c;
    if (!decode_byte(buf[0], &c)) {
        return OC_PARSE_INVALID;
    }

    /* Validate the terminator over the entire remaining buffer. */
    if (!valid_terminator(buf + 1, len - 1)) {
        return OC_PARSE_INVALID;
    }

    *out = c;
    return OC_PARSE_OK;
}

const char *oc_proto_reply_text(oc_reply_t reply)
{
    switch (reply) {
    case OC_REPLY_OUT_ON:      return "OUT=ON\r\n";
    case OC_REPLY_OUT_OFF:     return "OUT=OFF\r\n";
    case OC_REPLY_OUT_PULSE:   return "OUT=PULSE\r\n";
    case OC_REPLY_ERR_UNKNOWN: return "ERR=UNKNOWN\r\n";
    case OC_REPLY_ERR_BUSY:    return "ERR=BUSY\r\n";
    case OC_REPLY_ERR_IO:      return "ERR=IO\r\n";
    case OC_REPLY_NONE:
    default:                   return "";
    }
}
