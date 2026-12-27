#include "ecg.h"
#include <math.h>
#include <string.h>

#define MS(ms)      ((uint32_t)(ECG_FS * (ms) / 1000))
#define SETTLE      MS(500)      /* let the filters settle              */
#define LEARN       MS(2500)     /* then learn the initial thresholds   */
#define REFRACTORY  MS(200)
#define T_WAVE      MS(360)
#define BP_DELAY    MS(24)       /* band-pass group delay near 10 Hz    */

void ecg_init(ecg_t *e, float mains_hz)
{
    memset(e, 0, sizeof *e);
    biquad_notch(&e->notch, ECG_FS, mains_hz, 5.0f);
    biquad_highpass(&e->hp, ECG_FS, 5.0f, 0.707f);
    biquad_lowpass(&e->lp, ECG_FS, 15.0f, 0.707f);
}

static float threshold(const ecg_t *e)
{
    return e->npk + 0.25f * (e->spk - e->npk);
}

static uint32_t rr_median(const ecg_t *e)
{
    uint32_t v[ECG_RR_LEN];
    unsigned n = e->rr_count < ECG_RR_LEN ? e->rr_count : ECG_RR_LEN;
    if (n == 0) return 0;
    for (unsigned i = 0; i < n; i++) {          /* insertion sort */
        uint32_t x = e->rr[i];
        unsigned j = i;
        while (j > 0 && v[j - 1] > x) { v[j] = v[j - 1]; j--; }
        v[j] = x;
    }
    return (n & 1) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

float ecg_bpm(const ecg_t *e)
{
    uint32_t rr = rr_median(e);
    /* No beat for 3 s: the old value is no longer valid. */
    if (rr == 0 || e->n - e->last_r > MS(3000)) return 0.0f;
    return 60.0f * ECG_FS / (float)rr;
}

/* Finds the R peak in the band-passed history that produced the integrator
 * peak at sample mwi_n. */
static uint32_t locate_r(const ecg_t *e, uint32_t mwi_n)
{
    uint32_t span = ECG_MWI_LEN + MS(60), best = mwi_n;
    float m = -1.0f;
    for (uint32_t k = 0; k <= span && k <= mwi_n; k++) {
        uint32_t i = mwi_n - k;
        if (e->n - i >= ECG_HIST_LEN) break;
        float v = e->hist[i % ECG_HIST_LEN];
        if (v > m) { m = v; best = i; }
    }
    return best > BP_DELAY ? best - BP_DELAY : 0;
}

static void accept(ecg_t *e, float peak, uint32_t mwi_n, uint32_t *r)
{
    /* A peak found by search-back is too old for the history buffer;
     * the integrator peak lags the R wave by about its window length. */
    uint32_t pos = (e->n - mwi_n < MS(200)) ? locate_r(e, mwi_n)
                 : (mwi_n > MS(110) ? mwi_n - MS(110) : 0);
    if (e->have_beat && pos > e->last_r) {
        uint32_t rr = pos - e->last_r;
        if (rr < MS(3000)) e->rr[e->rr_count++ % ECG_RR_LEN] = rr;
    }
    e->last_r = pos;
    e->last_mwi_n = mwi_n;
    e->last_peak = peak;
    e->have_beat = true;
    e->miss = 0.0f;
    *r = pos;
}

/* Decides whether a finished integrator peak is a beat or noise. */
static bool classify(ecg_t *e, float peak, uint32_t at, uint32_t *r)
{
    uint32_t gap = at - e->last_mwi_n;

    if (e->have_beat && gap < REFRACTORY) return false;
    bool t_wave = e->have_beat && gap < T_WAVE && peak < 0.4f * e->last_peak;

    if (peak > threshold(e) && !t_wave) {
        e->spk += 0.125f * (peak - e->spk);
        accept(e, peak, at, r);
        return true;
    }
    e->npk += 0.125f * (peak - e->npk);
    if (!t_wave && peak > e->miss) { e->miss = peak; e->miss_n = at; }
    return false;
}

bool ecg_process(ecg_t *e, float x, uint32_t *r_sample)
{
    bool beat = false;

    if (e->n == 0) e->valley = 0.0f;
    e->filtered = biquad_step(&e->notch, x);
    float bp = biquad_step(&e->lp, biquad_step(&e->hp, e->filtered));
    e->hist[e->n % ECG_HIST_LEN] = fabsf(bp);

    /* Five-point derivative, squared, then moving-window integration. */
    float d = (2 * bp + e->prev[0] - e->prev[2] - 2 * e->prev[3]) * 0.125f;
    e->prev[3] = e->prev[2]; e->prev[2] = e->prev[1];
    e->prev[1] = e->prev[0]; e->prev[0] = bp;

    float s = (e->n < SETTLE) ? 0.0f : d * d;
    e->mwi[e->mwi_pos] = s;
    e->mwi_pos = (e->mwi_pos + 1) % ECG_MWI_LEN;
    /* Summed afresh each time so rounding errors cannot build up. */
    e->mwi_sum = 0.0f;
    for (unsigned i = 0; i < ECG_MWI_LEN; i++) e->mwi_sum += e->mwi[i];
    float m = e->mwi_sum / ECG_MWI_LEN;

    if (e->n < LEARN) {
        if (m > e->learn_max) e->learn_max = m;
        if (e->n == LEARN - 1) {
            e->spk = 0.5f * e->learn_max;
            e->npk = 0.05f * e->learn_max;
        }
    } else {
        /* A peak is finished once the signal has halved from its top. */
        if (m > e->cand) { e->cand = m; e->cand_n = e->n; }
        else if (e->cand > 0.0f && m < 0.5f * e->cand) {
            if (e->cand > 2.0f * e->valley)
                beat = classify(e, e->cand, e->cand_n, r_sample);
            e->cand = 0.0f;
            e->valley = m;
        }
        if (e->cand == 0.0f && m < e->valley) e->valley = m;
        if (e->cand == 0.0f && m > e->valley) { e->cand = m; e->cand_n = e->n; }

        /* Search-back: no beat for 1.66 x the usual interval. */
        uint32_t rr = rr_median(e);
        if (!beat && rr && e->miss > 0.5f * threshold(e) &&
            e->n - e->last_mwi_n > rr * 166 / 100) {
            e->spk += 0.25f * (e->miss - e->spk);
            accept(e, e->miss, e->miss_n, r_sample);
            beat = true;
        }
        /* No beat for 4 s: signal level changed, relax the threshold. */
        if (e->n - e->last_mwi_n > MS(4000)) { e->spk *= 0.995f; e->npk *= 0.995f; }
    }
    e->n++;
    return beat;
}
