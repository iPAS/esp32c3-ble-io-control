/*
 * board_io: LuatOS CORE ESP32-C3 pins for the open-drain controller.
 *
 *   Control output  CONFIG_OC_OUTPUT_GPIO     (IO04 by default)
 *   D4 state LED    CONFIG_OC_LED_STATE_GPIO  (GPIO12, active HIGH)
 *   D5 link LED     CONFIG_OC_LED_LINK_GPIO   (GPIO13, active HIGH)
 *
 * The output polarity is derived from the selected output circuit, so
 * callers only ever say "asserted" (on) or "released" (off).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Configure the output (released) and both LEDs (dark).  On error the
 * output is left released or disabled. */
esp_err_t board_io_init(void);

/* on=true asserts the output: native sinks, external drives HIGH,
 * LED-only does nothing. */
esp_err_t board_io_output_write(bool on);

/* Sampled pad level, or -1 if readback is not available in this mode. */
int board_io_output_readback(void);

esp_err_t board_io_led_state(bool on);  /* D4 */
esp_err_t board_io_led_link(bool on);   /* D5 */

/* Averaged, calibrated ADC reading on CONFIG_OC_ADC_GPIO, scaled by the
 * divider ratio to the target's side, in mV. */
esp_err_t board_io_adc_read_mv(int32_t *mv);

/* Human-readable output circuit name for logs. */
const char *board_io_mode_name(void);

#ifdef __cplusplus
}
#endif
