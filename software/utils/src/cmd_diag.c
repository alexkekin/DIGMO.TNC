#include "cmd_diag.h"

#include <stddef.h>
#include <stdint.h>

#include "cmd_stats.h"
#include "diag_ids.h"
#include "tnc_stat_ids.h"

#define MAX_RECS 256u

static const char *const CAUSE_NAMES[] = {
    [DIAG_CAUSE_NONE] = "unknown",      [DIAG_CAUSE_POWER] = "power",
    [DIAG_CAUSE_PIN] = "pin",           [DIAG_CAUSE_SOFTWARE] = "software",
    [DIAG_CAUSE_IWDG] = "iwdg",         [DIAG_CAUSE_WWDG] = "wwdg",
    [DIAG_CAUSE_LOWPOWER] = "low-power", [DIAG_CAUSE_OPTION] = "option-bytes",
};

static const char *const FAULT_NAMES[] = {
    [DIAG_FAULT_NONE] = "unknown",          [DIAG_FAULT_ERROR_HANDLER] = "error-handler",
    [DIAG_FAULT_HARD] = "hard-fault",       [DIAG_FAULT_MEMMANAGE] = "memmanage",
    [DIAG_FAULT_BUS] = "bus-fault",         [DIAG_FAULT_USAGE] = "usage-fault",
    [DIAG_FAULT_STACK] = "stack-overflow",  [DIAG_FAULT_WATCHDOG] = "watchdog",
    [DIAG_FAULT_NMI] = "nmi",
};

static const struct {
    uint32_t bit;
    const char *name;
} STAGES[] = {
    {DIAG_STAGE_CLOCKS, "clocks"},         {DIAG_STAGE_PERIPH, "periph"},
    {DIAG_STAGE_AUDIO_INIT, "audio-init"}, {DIAG_STAGE_SCHEDULER, "scheduler"},
    {DIAG_STAGE_USB, "usb"},               {DIAG_STAGE_OPAMP, "opamp"},
    {DIAG_STAGE_ADC_CAL, "adc-cal"},       {DIAG_STAGE_AUDIO_START, "audio-start"},
    {DIAG_STAGE_FIRST_BLOCK, "first-block"}, {DIAG_STAGE_STABLE, "stable"},
};

#define NELEM(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    uint32_t info, stages, pc, lr, cfsr, addr;
} rec_t;

static uint32_t get(const stat_rec_t *v, size_t n, uint8_t id)
{
    for (size_t i = 0; i < n; i++) {
        if (v[i].id == id) {
            return v[i].value;
        }
    }
    return 0;
}

static bool has(const stat_rec_t *v, size_t n, uint8_t id)
{
    for (size_t i = 0; i < n; i++) {
        if (v[i].id == id) {
            return true;
        }
    }
    return false;
}

static rec_t get_rec(const stat_rec_t *v, size_t n, uint8_t first)
{
    /* ids first .. first + 5: info, stages, pc, lr, cfsr, addr */
    rec_t r = {get(v, n, first), get(v, n, (uint8_t)(first + 1)), get(v, n, (uint8_t)(first + 2)),
               get(v, n, (uint8_t)(first + 3)), get(v, n, (uint8_t)(first + 4)),
               get(v, n, (uint8_t)(first + 5))};
    return r;
}

static unsigned field(uint32_t info, unsigned shift)
{
    return (info >> shift) & 0xFFu;
}

static const char *name_of(const char *const *tab, size_t n, unsigned i)
{
    return i < n && tab[i] ? tab[i] : "unknown";
}

static void print_what(FILE *out, const rec_t *r)
{
    fprintf(out, "%s (reset by %s)",
            name_of(FAULT_NAMES, NELEM(FAULT_NAMES), field(r->info, DIAG_INFO_FAULT_SHIFT)),
            name_of(CAUSE_NAMES, NELEM(CAUSE_NAMES), field(r->info, DIAG_INFO_CAUSE_SHIFT)));
}

static void print_regs(FILE *out, const rec_t *r)
{
    fprintf(out, "pc 0x%08X  lr 0x%08X  cfsr 0x%08X  addr 0x%08X", (unsigned)r->pc,
            (unsigned)r->lr, (unsigned)r->cfsr, (unsigned)r->addr);
}

/* Task names are printed only for a watchdog reset: for other faults (an early Error_Handler
 * leaves the mask 0) "missing" would read as stuck tasks. The mask holds the clients that had checked in when the reset came; a required client missing
 * from it is the stuck one. Bit 0 modem, bit 1 io (wd_client_t in the firmware). */
static void print_wd(FILE *out, unsigned mask, unsigned required, bool names)
{
    static const char *const NAMES[] = {"modem", "io"};
    const char *sep = "";
    if (!names) {
        fprintf(out, "watchdog mask 0x%X", mask);
        return;
    }
    fprintf(out, "watchdog mask 0x%X (checked in: ", mask);
    for (unsigned i = 0; i < NELEM(NAMES); i++) {
        if (mask & (1u << i)) {
            fprintf(out, "%s%s", sep, NAMES[i]);
            sep = " ";
        }
    }
    fprintf(out, "%s; missing: ", *sep ? "" : "none");
    sep = "";
    for (unsigned i = 0; i < NELEM(NAMES); i++) {
        if ((required & ~mask) & (1u << i)) {
            fprintf(out, "%s%s", sep, NAMES[i]);
            sep = " ";
        }
    }
    fprintf(out, "%s)", *sep ? "" : "none");
}

static void print_failed(FILE *out, const char *lead, const rec_t *r)
{
    const char *sep = "";
    fprintf(out, "%s", lead);
    print_what(out, r);
    fprintf(out, ", reached: ");
    for (size_t i = 0; i < NELEM(STAGES); i++) {
        if (r->stages & STAGES[i].bit) {
            fprintf(out, "%s%s", sep, STAGES[i].name);
            sep = " ";
        }
    }
    if (*sep == '\0') {
        fprintf(out, "nothing");
    }
    fprintf(out, "\n  ");
    print_regs(out, r);
    fprintf(out, "  ");
    print_wd(out, field(r->info, DIAG_INFO_WD_SHIFT), 0x3u,
             field(r->info, DIAG_INFO_FAULT_SHIFT) == DIAG_FAULT_WATCHDOG);
    fprintf(out, "\n");
}

/* Load probe of the normal-mode record (firmware with ids 74..77): modem blocks processed, DWT
 * cycles of the last and the slowest block against one block period (1 ms at 168 MHz), and when
 * the io task last ran. A block above 100 % means the modem task starves io and idle. */
#define CYCLES_PER_BLOCK 168000u

static void print_load(FILE *out, const stat_rec_t *v, size_t n)
{
    if (!has(v, n, TNC_STAT_NORMAL_UPTIME_MS)) {
        return;
    }
    uint32_t last = get(v, n, TNC_STAT_NORMAL_CYCLES_LAST);
    uint32_t max = get(v, n, TNC_STAT_NORMAL_CYCLES_MAX);
    fprintf(out,
            "  modem load: %u blocks, cycles per block last %u (%u%%) max %u (%u%%) of %u; "
            "io last ran at %u ms\n",
            (unsigned)get(v, n, TNC_STAT_NORMAL_BLOCKS), (unsigned)last,
            (unsigned)((uint64_t)last * 100u / CYCLES_PER_BLOCK), (unsigned)max,
            (unsigned)((uint64_t)max * 100u / CYCLES_PER_BLOCK), CYCLES_PER_BLOCK,
            (unsigned)get(v, n, TNC_STAT_NORMAL_UPTIME_MS));
}

int diag_report(link_t *l, const cmd_ctx_t *c, FILE *out, bool *safe)
{
    static stat_rec_t v[MAX_RECS];
    size_t n = 0;
    if (safe) {
        *safe = false;
    }
    int rc = stats_fetch(l, c, v, MAX_RECS, &n);
    if (rc != 0) {
        return rc;
    }
    bool in_safe = get(v, n, TNC_STAT_SAFE_MODE) != 0;
    rec_t normal = get_rec(v, n, TNC_STAT_NORMAL_INFO);
    if (safe) {
        *safe = in_safe;
    }
    if (in_safe) {
        rec_t sm = get_rec(v, n, TNC_STAT_SAFE_INFO);
        fprintf(out, "SAFE MODE: start-up failed %u times in a row; audio, transmit and saving "
                     "are off.\n",
                (unsigned)get(v, n, TNC_STAT_BOOT_FAILS));
        print_failed(out, "Last failed start: ", &normal);
        print_load(out, v, n);
        fprintf(out, "Safe-mode resets: %u", (unsigned)get(v, n, TNC_STAT_SAFE_RESETS));
        if (field(sm.info, DIAG_INFO_FAULT_SHIFT) != DIAG_FAULT_NONE) {
            fprintf(out, ", last: ");
            print_what(out, &sm);
            fprintf(out, ", ");
            print_regs(out, &sm);
            fprintf(out, "  ");
            print_wd(out, field(sm.info, DIAG_INFO_WD_SHIFT), 0x2u,
                     field(sm.info, DIAG_INFO_FAULT_SHIFT) == DIAG_FAULT_WATCHDOG); /* safe mode: io only */
        }
        fprintf(out, "\nPower off to leave safe mode; this record is lost then.\n");
    } else if (field(normal.info, DIAG_INFO_FAULT_SHIFT) != DIAG_FAULT_NONE) {
        print_failed(out, "Last crash: ", &normal);
        print_load(out, v, n);
    }
    return 0;
}

bool diag_safe_hint(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    static stat_rec_t v[MAX_RECS];
    size_t n = 0;
    if (stats_fetch(l, c, v, MAX_RECS, &n) == 0 && get(v, n, TNC_STAT_SAFE_MODE) != 0) {
        l->explained = true;
        fprintf(out, "not available in safe mode (see digmo info)\n");
        return true;
    }
    return false;
}
