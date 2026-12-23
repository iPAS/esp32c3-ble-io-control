/*
 * oc_proto: BLE text protocol for the open-drain controller.
 *
 * Pure C, no ESP-IDF dependencies, so it is unit-tested on the host.
 *
 * One command per complete write, optionally followed by CR, LF or CRLF:
 *   '1' ON, '0' OFF, 'P' one pulse, '3' three pulses, '?' status.
 * Everything else is rejected without executing any prefix.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Longest acceptable write: command byte + CR + LF. */
#define OC_PROTO_MAX_WRITE_LEN 3u
#define OC_PROTO_MAX_PULSES    9u  /* upper bound accepted by oc_ctrl */

typedef enum {
    OC_CMD_ON = 0,  /* '1' : sink continuously */
    OC_CMD_OFF,     /* '0' : release            */
    OC_CMD_PULSE,   /* 'P' x1, '3' x3 pulses    */
    OC_CMD_QUERY,   /* '?' : report state       */
} oc_cmd_t;

typedef struct {
    oc_cmd_t cmd;
    uint8_t count;  /* pulses for OC_CMD_PULSE, else 1 */
} oc_command_t;

typedef enum {
    OC_PARSE_OK = 0,
    OC_PARSE_EMPTY,     /* zero-length write                   */
    OC_PARSE_TOO_LONG,  /* longer than OC_PROTO_MAX_WRITE_LEN  */
    OC_PARSE_INVALID,   /* unknown byte, bad terminator, multi */
} oc_parse_result_t;

/*
 * Validate the whole buffer and decode exactly one command.
 * `out` is written only when OC_PARSE_OK is returned.
 */
oc_parse_result_t oc_proto_parse(const uint8_t *buf, size_t len,
                                 oc_command_t *out);

/* Replies, each terminated with CRLF. */
typedef enum {
    OC_REPLY_NONE = 0,
    OC_REPLY_OUT_ON,
    OC_REPLY_OUT_OFF,
    OC_REPLY_OUT_PULSE,
    OC_REPLY_ERR_UNKNOWN,
    OC_REPLY_ERR_BUSY,
    OC_REPLY_ERR_IO,
} oc_reply_t;

/* Returns a static NUL-terminated string ("" for OC_REPLY_NONE). */
const char *oc_proto_reply_text(oc_reply_t reply);

#ifdef __cplusplus
}
#endif
