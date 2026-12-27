#include "watchdog.h"

#include <stdatomic.h>

static atomic_uint g_checked_in;
static unsigned g_required = WD_ALL_MASK;

void wd_init(unsigned required_mask)
{
    g_required = required_mask;
    atomic_store(&g_checked_in, 0u);
}

void wd_checkin(wd_client_t c)
{
    atomic_fetch_or(&g_checked_in, 1u << (unsigned)c);
}

bool wd_take_all(void)
{
    /* Check-ins of clients outside the required mask are ignored. */
    unsigned cur = atomic_load(&g_checked_in);
    while ((cur & g_required) == g_required) {
        /* Clears only when the value is unchanged, so a check-in racing a take is kept. */
        if (atomic_compare_exchange_weak(&g_checked_in, &cur, 0u)) {
            return true;
        }
    }
    return false;
}

unsigned wd_peek(void)
{
    return atomic_load(&g_checked_in);
}
