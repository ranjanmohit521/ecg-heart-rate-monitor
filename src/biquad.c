#include "biquad.h"
#include <math.h>

#define TWO_PI 6.28318531f

static void set(biquad_t *f, float b0, float b1, float b2,
                float a0, float a1, float a2)
{
    f->b0 = b0 / a0; f->b1 = b1 / a0; f->b2 = b2 / a0;
    f->a1 = a1 / a0; f->a2 = a2 / a0;
    f->z1 = f->z2 = 0.0f;
}

void biquad_lowpass(biquad_t *f, float fs, float fc, float q)
{
    float w = TWO_PI * fc / fs, c = cosf(w), al = sinf(w) / (2.0f * q);
    set(f, (1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
}

void biquad_highpass(biquad_t *f, float fs, float fc, float q)
{
    float w = TWO_PI * fc / fs, c = cosf(w), al = sinf(w) / (2.0f * q);
    set(f, (1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
}

void biquad_notch(biquad_t *f, float fs, float fc, float q)
{
    float w = TWO_PI * fc / fs, c = cosf(w), al = sinf(w) / (2.0f * q);
    set(f, 1, -2 * c, 1, 1 + al, -2 * c, 1 - al);
}

float biquad_step(biquad_t *f, float x)
{
    float y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}
