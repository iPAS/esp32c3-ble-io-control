#include "oc_proto.h"

#include <stdbool.h>

static bool decode_byte(uint8_t b, oc_cmd_t *cmd)
{
    switch (b) {
    case '1': *cmd = OC_CMD_ON;    return true;
    case '0': *cmd = OC_CMD_OFF;   return true;
    case 'P': *cmd = OC_CMD_PULSE; return true;
    case '?': *cmd = OC_CMD_QUERY; return true;
    default:  return false;
    }
}

oc_parse_result_t oc_proto_parse(const uint8_t *buf, size_t len, oc_cmd_t *out)
{
    if (len == 0 || buf == NULL) {
        return OC_PARSE_EMPTY;
    }
    if (len > OC_PROTO_MAX_WRITE_LEN) {
        return OC_PARSE_TOO_LONG;
    }

    oc_cmd_t cmd;
    if (!decode_byte(buf[0], &cmd)) {
        return OC_PARSE_INVALID;
    }

    /* Validate the terminator over the entire remaining buffer. */
    switch (len) {
    case 1:
        break;
    case 2:
        if (buf[1] != '\r' && buf[1] != '\n') {
            return OC_PARSE_INVALID;
        }
        break;
    case 3:
        if (buf[1] != '\r' || buf[2] != '\n') {
            return OC_PARSE_INVALID;
        }
        break;
    default:
        return OC_PARSE_TOO_LONG; /* unreachable */
    }

    *out = cmd;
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
