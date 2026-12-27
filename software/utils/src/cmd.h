/* Shared by all cmd_* functions. */
#ifndef DIGMO_CMD_H
#define DIGMO_CMD_H

typedef struct {
    int timeout_ms;        /* one request/reply */
    int save_timeout_ms;   /* waiting for the save confirmation */
    int adjust_timeout_ms; /* waiting for the result of automatic input gain */
    int twist_timeout_ms;  /* waiting for the twist measurement */
    int loopback_timeout_ms; /* 0 = computed from the frame count; > 0 = -t override */
} cmd_ctx_t;

#endif
