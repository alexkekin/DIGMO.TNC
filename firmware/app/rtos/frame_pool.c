#include "frame_pool.h"

void frame_pool_init(frame_pool_t *p, frame_slot_t *slots, unsigned n)
{
    if (n > FRAME_POOL_MAX_SLOTS) {
        n = FRAME_POOL_MAX_SLOTS;
    }
    p->slots = slots;
    p->n = n;
    atomic_store(&p->free_mask, (1u << n) - 1u);
}

int frame_pool_get(frame_pool_t *p)
{
    unsigned m = atomic_load(&p->free_mask);
    while (m != 0u) {
        unsigned bit = m & (~m + 1u); /* lowest free slot */
        if (atomic_compare_exchange_weak(&p->free_mask, &m, m & ~bit)) {
            return __builtin_ctz(bit);
        }
        /* m was reloaded by the failed exchange */
    }
    return -1;
}

bool frame_pool_put(frame_pool_t *p, unsigned idx)
{
    if (idx >= p->n) {
        return false;
    }
    unsigned bit = 1u << idx;
    return (atomic_fetch_or(&p->free_mask, bit) & bit) == 0u;
}

frame_slot_t *frame_pool_slot(frame_pool_t *p, unsigned idx)
{
    return &p->slots[idx];
}
