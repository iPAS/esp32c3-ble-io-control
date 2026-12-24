/*
 * oc_proto: BLE text protocol for the open-drain controller.
 *
 * Pure C, no ESP-IDF dependencies, so it is unit-tested on the host.
 *
 * One command per complete write, optionally followed by CR, LF or CRLF:
 *   '1' ON, '0' OFF, 'P' one pulse, '3' three pulses, '?' status,
 *   'A' read ADC, 'R' run pulses until ADC >= threshold,
 *   'T' show threshold, 'T<mV>' set threshold (1-5 digits, 1..60000).
 * Everything else is rejected without executing any prefix.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Longest acceptable write: 'T' + 5 digits + CR + LF. */
#define OC_PROTO_MAX_WRITE_LEN 8u
#define OC_PROTO_MAX_THRESHOLD_MV 60000
#define OC_PROTO_MAX_RUN_PRESSES  99   /* keeps replies <= 20 bytes */
#define OC_PROTO_MAX_PULSES    9u  /* upper bound accepted by oc_ctrl */

typedef enum {
    OC_CMD_ON = 0,  /* '1' : sink continuously */
    OC_CMD_OFF,     /* '0' : release            */
    OC_CMD_PULSE,   /* 'P' x1, '3' x3 pulses    */
    OC_CMD_QUERY,   /* '?' : report state       */
    OC_CMD_THRESHOLD, /* 'T' / 'T<mV>'          */
    OC_CMD_ADC_READ,  /* 'A'                    */
    OC_CMD_RUN,       /* 'R'                    */
} oc_cmd_t;

typedef struct {
    oc_cmd_t cmd;
    uint8_t count;  /* pulses for OC_CMD_PULSE, else 1 */
    bool has_value; /* OC_CMD_THRESHOLD: true for 'T<mV>' */
    int32_t value;  /* threshold in mV when has_value      */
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
    OC_REPLY_ERR_ADC,
    OC_REPLY_OUT_RUN,     /* status while a run is active    */
    OC_REPLY_THR,         /* THR=<thr>                       */
    OC_REPLY_ADC,         /* ADC=<mv>                        */
    OC_REPLY_RUN_START,   /* RUN <mv>/<thr>mV                */
    OC_REPLY_RUN_STEP,    /* STEP N=<n> <mv>mV               */
    OC_REPLY_RUN_DONE,    /* DONE N=<n> <mv>mV  (>= thr)     */
    OC_REPLY_RUN_WRAP,    /* WRAP N=<n> <mv>mV  (level fell) */
    OC_REPLY_RUN_LIMIT,   /* LIMIT N=<n> <mv>mV (max press)  */
    OC_REPLY_RUN_TIME,    /* TIME N=<n> <mv>mV  (timeout)    */
} oc_reply_t;

/* A reply with its numbers.  Texts stay <= 20 bytes for MTU 23. */
typedef struct {
    oc_reply_t kind;
    int32_t n;    /* presses so far           */
    int32_t mv;   /* ADC reading, mV          */
    int32_t thr;  /* threshold, mV            */
} oc_msg_t;

/* Static text for replies without numbers ("" for OC_REPLY_NONE and for
 * kinds that need oc_proto_format). */
const char *oc_proto_reply_text(oc_reply_t reply);

/* Format any reply into buf (NUL-terminated, CRLF included).
 * Returns the length, 0 for OC_REPLY_NONE. */
size_t oc_proto_format(const oc_msg_t *msg, char *buf, size_t size);

/* True for replies that report a finished run or a fault. */
bool oc_proto_reply_is_final(oc_reply_t reply);

#ifdef __cplusplus
}
#endif
