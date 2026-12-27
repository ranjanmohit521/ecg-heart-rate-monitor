#ifndef BIQUAD_H
#define BIQUAD_H

/* Second-order IIR section, transposed direct form II. */
typedef struct { float b0, b1, b2, a1, a2, z1, z2; } biquad_t;

void  biquad_lowpass(biquad_t *f, float fs, float fc, float q);
void  biquad_highpass(biquad_t *f, float fs, float fc, float q);
void  biquad_notch(biquad_t *f, float fs, float fc, float q);
float biquad_step(biquad_t *f, float x);

#endif
