#include "ring_buffer.h"

void rb_init(ring_buffer_t *rb)
{
    atomic_init(&rb->head, 0);
    atomic_init(&rb->tail, 0);
    atomic_init(&rb->dropped, 0);
}

bool rb_push(ring_buffer_t *rb, sample_t s)
{
    uint32_t h = atomic_load_explicit(&rb->head, memory_order_relaxed);
    uint32_t t = atomic_load_explicit(&rb->tail, memory_order_acquire);
    if (h - t == RB_SIZE) {
        atomic_fetch_add_explicit(&rb->dropped, 1, memory_order_relaxed);
        return false;
    }
    rb->buf[h % RB_SIZE] = s;
    atomic_store_explicit(&rb->head, h + 1, memory_order_release);
    return true;
}

bool rb_pop(ring_buffer_t *rb, sample_t *s)
{
    uint32_t t = atomic_load_explicit(&rb->tail, memory_order_relaxed);
    if (t == atomic_load_explicit(&rb->head, memory_order_acquire)) return false;
    *s = rb->buf[t % RB_SIZE];
    atomic_store_explicit(&rb->tail, t + 1, memory_order_release);
    return true;
}
