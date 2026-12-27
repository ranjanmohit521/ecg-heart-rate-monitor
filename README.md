# ECG Heart-Rate Monitor

Real-time heartbeat detection in C for an ESP32 and Analog Devices' AD8232 ECG front end. The detector finds R peaks sample by sample, uses 860 bytes of state and no heap, and runs unchanged on a PC for testing.

**Result:** 99.63% sensitivity and 99.59% precision over 109,196 annotated heartbeats, on all 48 records of the MIT-BIH Arrhythmia Database.

![Detected beats on MIT-BIH record 100](docs/detection.png)

> Educational project, not a medical device.

## Architecture

```mermaid
flowchart LR
    E[Electrodes] --> A[AD8232<br/>analog front end]
    A -- OUTPUT --> ADC[ESP32 ADC1<br/>12 bit]
    A -- LO+ / LO- --> G[GPIO<br/>electrode check]
    T[gptimer ISR<br/>250 Hz] -- notify --> S[Sampling task<br/>core 1, priority 10]
    ADC --> S
    G --> S
    S --> Q[(Lock-free<br/>ring buffer)]
    Q --> P[Processing task<br/>core 0, priority 5]
    P --> U[UART<br/>waveform and bpm]
```

Sampling and processing are separate tasks so that slow UART output cannot disturb the sample timing. The queue holds about one second of samples and counts any it has to drop.

### Signal chain

```mermaid
flowchart LR
    X[Sample] --> N[50 Hz notch] --> B[Band-pass<br/>5-15 Hz] --> D[Derivative] --> S[Square] --> M[150 ms moving<br/>average] --> C{Peak above<br/>adaptive threshold?}
    C -- yes --> R[Locate R peak] --> H[Median of 8 intervals<br/>= heart rate]
    C -- no --> K[Update noise level]
```

The method follows Pan and Tompkins (1985):

- **Adaptive threshold** between running estimates of signal and noise level.
- **Refractory period** of 200 ms, since the heart cannot beat again sooner.
- **T-wave check:** a peak within 360 ms of the last beat must reach 40% of its height.
- **Search-back:** after 1.66 times the usual interval with no beat, the best rejected peak is reconsidered.

## Results

| Test | Beats | Missed | False | Sensitivity | Precision |
|---|---|---|---|---|---|
| MIT-BIH, all 48 records | 109,196 | 409 | 444 | 99.63% | 99.59% |

A detection counts when it is within 150 ms of the annotated beat. The first 5 seconds of each record are skipped while thresholds are learned. No record was excluded and nothing is tuned per record. Full table: [docs/results.md](docs/results.md).

The weakest record is 207 (85.67% precision), which contains ventricular flutter, where there are no separate beats to find. Record 203 has the most missed beats (113).

The unit tests cover filter response, synthetic ECG from 40 to 180 bpm with and without mains hum, drift and noise, flat-line behaviour, and queue overflow and index wrap-around.

## Hardware

| AD8232 | ESP32 |
|---|---|
| OUTPUT | GPIO34 (ADC1 channel 6) |
| LO+ | GPIO32 |
| LO- | GPIO33 |
| 3.3V / GND | 3V3 / GND |

Run it from a battery-powered laptop or a battery, never from a mains-connected supply while electrodes are attached.

## Run it

```bash
make test        # unit tests, needs gcc
make evaluate    # MIT-BIH score, needs Python with numpy and scipy
make firmware    # needs ESP-IDF v5
```

## Layout

```
src/        detector, filters and queue (portable C11)
firmware/   ESP-IDF application
tests/      host unit tests
tools/      MIT-BIH evaluation
docs/       results
```

## Status

- Detector and queue: tested on a PC with synthetic signals and MIT-BIH recordings.
- ESP32 firmware: written against the ESP-IDF v5 API; **not yet built or tested on hardware**.

Built with AI assistance.

## References

- J. Pan and W. J. Tompkins, "A Real-Time QRS Detection Algorithm," *IEEE Trans. Biomed. Eng.*, 1985.
- G. B. Moody and R. G. Mark, "The impact of the MIT-BIH Arrhythmia Database," *IEEE Eng. in Med. and Biol.*, 2001. Data from [PhysioNet](https://physionet.org/content/mitdb/1.0.0/).
