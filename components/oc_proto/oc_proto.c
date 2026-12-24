#include "oc_proto.h"

#include <stdbool.h>
#include <stdio.h>

static bool decode_byte(uint8_t b, oc_command_t *c)
{
    c->count = 1;
    switch (b) {
    case '1': c->cmd = OC_CMD_ON;    return true;
    case '0': c->cmd = OC_CMD_OFF;   return true;
    case 'P': c->cmd = OC_CMD_PULSE; return true;
    case '3': c->cmd = OC_CMD_PULSE; c->count = 3; return true;
    case '?': c->cmd = OC_CMD_QUERY; return true;
    case 'A': c->cmd = OC_CMD_ADC_READ; return true;
    case 'R': c->cmd = OC_CMD_RUN;   return true;
    case 'T': c->cmd = OC_CMD_THRESHOLD; return true;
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

    oc_command_t c = {0};
    if (!decode_byte(buf[0], &c)) {
        return OC_PARSE_INVALID;
    }

    size_t used = 1;
    if (c.cmd == OC_CMD_THRESHOLD) {
        /* Optional 1-5 decimal digits, no sign, no spaces. */
        int32_t v = 0;
        size_t digits = 0;
        while (used < len && buf[used] >= '0' && buf[used] <= '9') {
            if (++digits > 5) {
                return OC_PARSE_INVALID;
            }
            v = v * 10 + (buf[used] - '0');
            used++;
        }
        if (digits) {
            if (v < 1 || v > OC_PROTO_MAX_THRESHOLD_MV) {
                return OC_PARSE_INVALID;
            }
            c.has_value = true;
            c.value = v;
        }
    } else if (len > 3) {
        return OC_PARSE_TOO_LONG; /* single-byte commands: max 3 bytes */
    }

    /* Validate the terminator over the entire remaining buffer. */
    if (!valid_terminator(buf + used, len - used)) {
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
    case OC_REPLY_ERR_ADC:     return "ERR=ADC\r\n";
    case OC_REPLY_OUT_RUN:     return "OUT=RUN\r\n";
    case OC_REPLY_NONE:
    default:                   return "";
    }
}

size_t oc_proto_format(const oc_msg_t *m, char *buf, size_t size)
{
    int n;
    switch (m->kind) {
    case OC_REPLY_THR:
        n = snprintf(buf, size, "THR=%ld\r\n", (long)m->thr);
        break;
    case OC_REPLY_ADC:
        n = snprintf(buf, size, "ADC=%ld\r\n", (long)m->mv);
        break;
    case OC_REPLY_RUN_START:
        n = snprintf(buf, size, "RUN %ld/%ldmV\r\n", (long)m->mv,
                     (long)m->thr);
        break;
    case OC_REPLY_RUN_STEP:
    case OC_REPLY_RUN_DONE:
    case OC_REPLY_RUN_WRAP:
    case OC_REPLY_RUN_LIMIT:
    case OC_REPLY_RUN_TIME: {
        static const char *const tag[] = {"STEP", "DONE", "WRAP", "LIMIT",
                                          "TIME"};
        n = snprintf(buf, size, "%s N=%ld %ldmV\r\n",
                     tag[m->kind - OC_REPLY_RUN_STEP], (long)m->n,
                     (long)m->mv);
        break;
    }
    default:
        n = snprintf(buf, size, "%s", oc_proto_reply_text(m->kind));
        break;
    }
    if (n < 0) {
        return 0;
    }
    return (size_t)n < size ? (size_t)n : size - 1;
}

bool oc_proto_reply_is_final(oc_reply_t r)
{
    switch (r) {
    case OC_REPLY_RUN_DONE:
    case OC_REPLY_RUN_WRAP:
    case OC_REPLY_RUN_LIMIT:
    case OC_REPLY_RUN_TIME:
    case OC_REPLY_ERR_IO:
    case OC_REPLY_ERR_ADC:
        return true;
    default:
        return false;
    }
}
