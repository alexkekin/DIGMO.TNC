#include "settings_log.h"

#include <string.h>

typedef struct {
    bool found;
    unsigned page, slot;
    uint32_t seq;
} newest_t;

typedef enum { SLOT_VALID, SLOT_ERASED, SLOT_BAD } slot_kind_t;

static slot_kind_t read_slot(const settings_log_ops_t *ops, unsigned page, unsigned slot,
                             tnc_settings_t *s, uint32_t *seq)
{
    uint8_t r[TNC_REC_SIZE];
    if (!ops->read(ops->ctx, page, slot * TNC_REC_SIZE, r, sizeof r)) {
        return SLOT_BAD;
    }
    if (tnc_rec_erased(r)) {
        return SLOT_ERASED;
    }
    return tnc_rec_decode(r, s, seq) ? SLOT_VALID : SLOT_BAD;
}

static newest_t find_newest(const settings_log_ops_t *ops, tnc_settings_t *out)
{
    newest_t n = { false, 0, 0, 0 };
    for (unsigned p = 0; p < 2u; p++) {
        for (unsigned k = 0; k < SETTINGS_LOG_SLOTS; k++) {
            tnc_settings_t s;
            uint32_t seq;
            if (read_slot(ops, p, k, &s, &seq) != SLOT_VALID) {
                continue;
            }
            if (!n.found || seq > n.seq) {
                n = (newest_t){ true, p, k, seq };
                if (out != NULL) {
                    *out = s;
                }
            }
        }
    }
    return n;
}

bool settings_log_load(const settings_log_ops_t *ops, tnc_settings_t *out)
{
    newest_t n = find_newest(ops, out);
    if (!n.found) {
        tnc_settings_defaults(out);
    }
    return n.found;
}

/* First erased slot of page at or after `from`; SETTINGS_LOG_SLOTS if none. */
static unsigned free_slot(const settings_log_ops_t *ops, unsigned page, unsigned from)
{
    for (unsigned k = from; k < SETTINGS_LOG_SLOTS; k++) {
        tnc_settings_t s;
        uint32_t seq;
        if (read_slot(ops, page, k, &s, &seq) == SLOT_ERASED) {
            return k;
        }
    }
    return SETTINGS_LOG_SLOTS;
}

bool settings_log_save(const settings_log_ops_t *ops, const tnc_settings_t *s)
{
    newest_t n = find_newest(ops, NULL);
    unsigned page = n.found ? n.page : 0u;
    unsigned slot = free_slot(ops, page, n.found ? n.slot + 1u : 0u);
    if (slot == SETTINGS_LOG_SLOTS) {
        if (n.found) {
            page ^= 1u; /* the newest record's page is full: start the other one */
        }
        if (!ops->erase(ops->ctx, page)) {
            return false;
        }
        slot = 0;
    }

    uint8_t r[TNC_REC_SIZE], back[TNC_REC_SIZE];
    tnc_rec_encode(s, n.found ? n.seq + 1u : 1u, r);
    uint32_t off = slot * TNC_REC_SIZE;
    if (!ops->program(ops->ctx, page, off, r, sizeof r)) {
        return false;
    }
    if (!ops->read(ops->ctx, page, off, back, sizeof back)) {
        return false;
    }
    return memcmp(r, back, sizeof r) == 0;
}
