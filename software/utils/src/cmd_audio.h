/* Audio helpers: input level meter, automatic input gain, twist meter, test tones. */
#ifndef DIGMO_CMD_AUDIO_H
#define DIGMO_CMD_AUDIO_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "cmd.h"
#include "link.h"

/* stream false: one reading; true: a line per 100 ms until Ctrl+C (then the stream is stopped). */
int cmd_level(link_t *l, const cmd_ctx_t *c, FILE *out, bool stream);
/* Automatic input gain (2B) and its save. */
int cmd_adjust(link_t *l, const cmd_ctx_t *c, FILE *out);
/* Input twist measurement (2C) with a suggested input-twist value. */
int cmd_twist(link_t *l, const cmd_ctx_t *c, FILE *out);

typedef enum { TONE_MARK, TONE_SPACE, TONE_BOTH, TONE_STOP } tone_t;
/* Test tone at the configured speed on port 0 for time_s seconds, or until Ctrl+C. */
int cmd_tone(link_t *l, const cmd_ctx_t *c, FILE *out, tone_t tone, int time_s);

typedef enum { METER_GET, METER_ON, METER_OFF } meter_action_t;
/* RX level setup mode (LED meter, 0xC8): query state or switch on/off. */
int cmd_meter(link_t *l, const cmd_ctx_t *c, FILE *out, FILE *err, meter_action_t act);

#endif
