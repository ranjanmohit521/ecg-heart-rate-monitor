#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

/* Lock-free queue for exactly one producer and one consumer. */
#define RB_SIZE 256u   /* power of two, about 1 s of samples */

typedef struct { uint16_t raw; bool lead_off; } sample_t;

typedef struct {
    sample_t         buf[RB_SIZE];
    _Atomic uint32_t head, tail;
    _Atomic uint32_t dropped;
} ring_buffer_t;

void     rb_init(ring_buffer_t *rb);
bool     rb_push(ring_buffer_t *rb, sample_t s);  /* false when full  */
bool     rb_pop(ring_buffer_t *rb, sample_t *s);  /* false when empty */

#endif
