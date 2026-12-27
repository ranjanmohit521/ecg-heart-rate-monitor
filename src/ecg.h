#ifndef ECG_H
#define ECG_H

#include <stdbool.h>
#include <stdint.h>
#include "biquad.h"

/* Streaming R-peak detector in the style of Pan and Tompkins (1985).
 * No heap, no OS calls: feed one sample at a time. */

#define ECG_FS        250                    /* sample rate, Hz        */
#define ECG_MWI_LEN   (ECG_FS * 150 / 1000)  /* integration window     */
#define ECG_HIST_LEN  128                    /* power of two, > 0.4 s  */
#define ECG_RR_LEN    8

typedef struct {
    biquad_t notch, hp, lp;
    float    prev[4];                  /* derivative delay line         */
    float    mwi[ECG_MWI_LEN];
    float    mwi_sum;
    unsigned mwi_pos;
    float    hist[ECG_HIST_LEN];       /* band-passed signal, magnitude */

    uint32_t n;                        /* samples processed             */
    float    learn_max;
    float    spk, npk;                 /* signal and noise estimates    */

    float    cand, valley;             /* running peak tracker          */
    uint32_t cand_n;
    float    last_peak;                /* integrator height of last beat*/
    uint32_t last_mwi_n, last_r;
    bool     have_beat;

    float    miss;                     /* best rejected peak, search-back */
    uint32_t miss_n;

    uint32_t rr[ECG_RR_LEN];
    unsigned rr_count;
    float    filtered;                 /* notch-filtered output, plotting */
} ecg_t;

void  ecg_init(ecg_t *e, float mains_hz);

/* Returns true when a beat was found; *r_sample gets its sample index. */
bool  ecg_process(ecg_t *e, float x, uint32_t *r_sample);

/* Median heart rate of the last beats in bpm, or 0 if not known. */
float ecg_bpm(const ecg_t *e);

#endif
