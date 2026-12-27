/* Host unit tests: synthetic ECG with known beat times plus interference. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "ecg.h"
#include "ring_buffer.h"

#define PI 3.14159265358979
static int failures;
#define CHECK(c, ...) do { int ok_ = (c); printf(ok_ ? "PASS  " : "FAIL  "); \
    printf(__VA_ARGS__); printf("\n"); if (!ok_) failures++; } while (0)

static double gauss(double t, double c, double w)
{ return exp(-(t - c) * (t - c) / (2 * w * w)); }

/* P, Q, R, S and T waves around an R peak at t = 0, in mV. */
static double beat(double t)
{
    return 0.12 * gauss(t, -0.17, 0.02) - 0.12 * gauss(t, -0.026, 0.009)
         + 1.10 * gauss(t, 0, 0.010)    - 0.22 * gauss(t, 0.028, 0.010)
         + 0.30 * gauss(t, 0.24, 0.045);
}

static double noise(void) { return 2.0 * rand() / RAND_MAX - 1.0; }

typedef struct { int hit, extra, beats; float bpm; double err_ms; } result_t;

static result_t run(double bpm, double hum, double wander, double white)
{
    static ecg_t e;
    result_t r = {0};
    double T = 60.0 / bpm, secs = 60;
    ecg_init(&e, 50.0f);
    srand(1);
    int last = -1;
    for (int n = 0; n < secs * ECG_FS; n++) {
        double t = (double)n / ECG_FS, x = 0;
        int k0 = (int)(t / T);
        for (int k = k0 - 1; k <= k0 + 1; k++) x += beat(t - (k + 0.5) * T);
        x += hum * sin(2 * PI * 50 * t) + wander * sin(2 * PI * 0.3 * t) + white * noise();
        uint32_t at;
        if (ecg_process(&e, (float)x, &at)) {
            double tr = (double)at / ECG_FS;
            int k = (int)floor(tr / T);
            double err = fabs(tr - (k + 0.5) * T);
            double tb = (k + 0.5) * T;               /* skip learning, tail */
            if (tb <= 3.0 || tb >= secs - 0.5) continue;
            if (err < 0.05 && k != last) {
                r.hit++; last = k;
                if (err * 1000 > r.err_ms) r.err_ms = err * 1000;
            } else r.extra++;
        }
    }
    for (int k = 0; (k + 0.5) * T < secs - 0.5; k++)
        if ((k + 0.5) * T > 3.0) r.beats++;
    r.bpm = ecg_bpm(&e);
    return r;
}

static float gain_at(void (*mk)(biquad_t *, float, float, float),
                     float fc, float q, float f)
{
    biquad_t b; float m = 0;
    mk(&b, ECG_FS, fc, q);
    for (int n = 0; n < 5000; n++) {
        float y = fabsf(biquad_step(&b, sinf((float)(2 * PI * f * n / ECG_FS))));
        if (n > 4000 && y > m) m = y;
    }
    return m;
}

int main(void)
{
    /* Filters */
    CHECK(gain_at(biquad_notch, 50, 5, 50) < 0.01f, "notch removes 50 Hz");
    CHECK(gain_at(biquad_notch, 50, 5, 10) > 0.95f, "notch keeps 10 Hz");
    CHECK(gain_at(biquad_highpass, 5, 0.707f, 0.3f) < 0.01f, "high-pass removes 0.3 Hz drift");
    CHECK(gain_at(biquad_lowpass, 15, 0.707f, 60) < 0.06f, "low-pass attenuates 60 Hz");

    /* Detector across heart rates, clean and with interference */
    static const int rates[] = {40, 60, 75, 100, 140, 180};
    for (unsigned i = 0; i < sizeof rates / sizeof *rates; i++) {
        for (int noisy = 0; noisy < 2; noisy++) {
            result_t r = noisy ? run(rates[i], 0.3, 0.5, 0.1) : run(rates[i], 0, 0, 0);
            CHECK(r.hit == r.beats && r.extra == 0 && fabsf(r.bpm - rates[i]) < 1.5f,
                  "%3d bpm %s: %d/%d beats, %d extra, %.1f bpm, worst timing error %.0f ms",
                  rates[i], noisy ? "noisy" : "clean", r.hit, r.beats, r.extra, r.bpm, r.err_ms);
        }
    }

    /* Flat line gives no beats and no heart rate */
    static ecg_t e; uint32_t at; int beats = 0;
    ecg_init(&e, 50);
    for (int n = 0; n < 20 * ECG_FS; n++) beats += ecg_process(&e, 0.0f, &at);
    CHECK(beats == 0 && ecg_bpm(&e) == 0, "flat line reports nothing");

    /* Heart rate expires when beats stop */
    ecg_init(&e, 50);
    for (int n = 0; n < 24 * ECG_FS; n++) {
        double t = (double)n / ECG_FS, x = t < 20 ? beat(fmod(t, 1.0) - 0.5) : 0;
        ecg_process(&e, (float)x, &at);
    }
    CHECK(ecg_bpm(&e) == 0, "heart rate clears 3 s after beats stop");

    /* Ring buffer */
    static ring_buffer_t rb; sample_t s; bool ok = true;
    rb_init(&rb);
    CHECK(!rb_pop(&rb, &s), "empty queue pops nothing");
    for (unsigned i = 0; i < RB_SIZE; i++) ok &= rb_push(&rb, (sample_t){(uint16_t)i, false});
    CHECK(ok && !rb_push(&rb, (sample_t){0, false}) && rb.dropped == 1, "full queue rejects and counts");
    for (unsigned i = 0; i < RB_SIZE; i++) ok &= rb_pop(&rb, &s) && s.raw == i;
    CHECK(ok, "samples come out in order");
    rb.head = rb.tail = 0xFFFFFFF0u;
    for (unsigned i = 0; i < 100; i++) ok &= rb_push(&rb, (sample_t){(uint16_t)i, true}) && rb_pop(&rb, &s) && s.raw == i;
    CHECK(ok, "queue survives index wrap-around");

    printf("%s (sizeof ecg_t = %u bytes)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", (unsigned)sizeof(ecg_t));
    return failures != 0;
}
