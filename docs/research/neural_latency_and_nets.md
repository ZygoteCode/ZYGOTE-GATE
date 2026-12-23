# Low-latency and efficient speech-enhancement nets: evidence notes (2026-12-23)

**[V]** = taken from the full paper or repo page (through an extraction tool: re-check before publishing; Wang 2022 checked on the PDF text). **[S]** = search snippet only. **[D]** = my arithmetic or inference. Compare PESQ only inside one table. No source reports singing results.

## A. Quality versus latency

**Wu & Braun 2024**, CRUSE with GRU, one test set [V] https://arxiv.org/html/2409.10358

| Analysis/synthesis window, ms | Latency | MAC/s | PESQ | STOI | SI-SDR | DNSMOS OVR |
|---|---|---|---|---|---|---|
| 20/20 | 20 | 230M | 2.22 | 84.5 | 10.52 | 2.79 |
| 10/10 | 10 | 461M | 2.24 | 84.6 | 10.32 | 2.79 |
| 5/5 | 5 | 921M | 2.21 | 84.5 | 9.94 | 2.74 |
| 3/3 | 3 | 1.54G | 2.18 | 84.2 | 9.65 | 2.74 |
| 20/5 | 5 | 921M | 2.16 | 84.2 | 10.06 | 2.75 |
| 20/3 | 3 | 1.54G | 2.16 | 84.2 | 9.85 | 2.77 |
| 20/5 learned transform | 5 | 921M | 2.31 | 85.0 | 10.64 | 2.82 |
| 20/3 learned transform | 3 | 1.54G | 2.22 | 84.2 | 10.13 | 2.76 |
| 20/3, compute of the 20 ms model | 3 | 230M | 2.05 | 82.8 | 9.03 | 2.67 |
| 20/3, 8.67M params | 3 | 10.95G | 2.27 | 84.9 | 10.34 | 2.80 |
| 6/6, one frame predicted | 3 | 768M | 2.09 | 83.4 | 9.34 | 2.65 |

Long analysis windows helped mainly the weaker U-Net without GRU: OVR 2.16 (3/3) to 2.25 (20/3).

**Wang et al. 2022**, 16 kHz, monaural, reverberant, 16 ms analysis, 4 ms output, 2 ms hop, 2.32M params [V] https://arxiv.org/pdf/2204.09911

| Frames predicted | Latency | SI-SDR | PESQ | eSTOI |
|---|---|---|---|---|
| 0 | 4 | 2.8 | 1.90 | 68.2 |
| 1 | 2 | 2.5 | 1.85 | 66.6 |
| 2 | 0 | -3.6 | 1.71 | 62.2 |
| 3 | -2 | -5.5 | 1.63 | 58.7 |

With a 4 ms analysis window: 2.6 / 1.87 / 67.3 at 4 ms. When predicting one frame, a rectangular window beat Tukey (PESQ 1.85 vs 1.79): do not taper the newest samples.

**Upper range**
- LaCo-SENet (1.37M params): PESQ 3.35 / 3.36 / 3.40 / 3.43 at 12.5 / 25 / 50 / 75 ms [V] https://arxiv.org/html/2606.19688 (authors' latency definition; the window is 25 ms).
- aTENNuate: 3.27 / 3.21 / 3.06 at 46.5 / 31.25 / 16 ms [V] https://arxiv.org/html/2409.03377
- TF-Refiner-B, both-rate training, at 48 kHz: 80 ms total 3.47 and 18.27 dB; 40 ms total 3.36 and 18.41 dB [V] https://arxiv.org/html/2609.29463 (the 40 ms version also has a smaller filter).

## B. Applying gains with near-zero latency

**Deep FIR**, 16 kHz, 626K-parameter LSTM, 128 taps (8 ms), CHiME-2 [V] https://arxiv.org/html/2409.18239v2

| Method | Latency | SI-SDR | STOI | ViSQOL | DNSMOS |
|---|---|---|---|---|---|
| Overlap-add, 16 ms | 16 | 12.98 | 80.3 | 2.35 | 2.35 |
| Long/short window | 4 | 11.43 | 78.5 | 2.18 | 2.28 |
| Long/short window | 1 | 8.0 | 76.4 | 2.23 | 2.13 |
| Minimum-phase FIR, 1 ms hop | 1.25 | 6.21 | 76.1 | 2.26 | 2.01 |
| Minimum-phase FIR, 0.125 ms hop | 0.38 | 6.28 | 75.6 | 2.25 | 2.01 |

- On 600 real DNS clips the gap disappears: DNSMOS 2.52 (FIR, 1 ms) vs 2.49 (overlap-add).
- Homomorphic conversion after inference cuts group delay from 4 ms to 0.25 ms on average, for 72 of 376 MIPS. Consecutive filters are crossfaded 50 %.
- 8 to 128 taps gained only about 0.2 dB SI-SDR.
- Artefacts: noise leaks during speech, low frequencies poorly filtered. Signal MOS 3.90 (noisy), 3.18 (minimum phase), 2.84 (linear phase); minimum vs linear not significant, 8 raters.

**Filter-bank equaliser (FIR length = 2 hops) vs overlap-add** [V] https://arxiv.org/html/2409.10358

| Latency | Equaliser: MAC/s, PESQ, SI-SDR | Overlap-add: MAC/s, PESQ, SI-SDR |
|---|---|---|
| 10 | 256M, 2.05, 8.91 | 250M, 2.18, 9.90 |
| 5 | 591M, 2.00, 8.60 | 235M, 2.10, 9.29 |
| 2.5 vs 3 | 1.10G, 1.89, 7.80 | 1.54G, 2.16, 9.85 |

**Deep filter-bank equaliser** (Zheng), 16 kHz, 512 bands, hop 64, 128 taps, 4 ms [V] https://ar5iv.labs.arxiv.org/html/2202.06764: learning the shortened filter end to end beat shortening it after the net: PESQ 2.99 vs 2.69 (white), 2.77 vs 2.47 (babble), 2.82 vs 2.55 (factory). No overlap-add baseline.

**Löllmann & Vary** [S]: low-degree FIR/IIR approximation gives very low delay with "almost no loss" https://cris.fau.de/publications/211972534/ ; the warped autoregressive version is minimum phase, delay of a few samples https://www.iks.rwth-aachen.de/publikationen/publications-detail//loellmann06c/ . Figures: not found (PDF refused).

**Kates & Arehart** [S] https://link.springer.com/article/10.1155/ASP.2005.3003 : 31 all-pass sections, near-Bark resolution, group delay independent of the gains, dispersion inaudible for most of 10 normal-hearing and 11 impaired listeners. Delay in ms: not found.

## C. Streaming networks 2024-2026 (VoiceBank+DEMAND)

| Model | Params | MAC/s | Window/hop, latency ms | PESQ / STOI | Source [V] |
|---|---|---|---|---|---|
| FastEnhancer-T, 16k | 22K | 55M | 32/16 (FFT/hop) | 2.99 / .940 | https://arxiv.org/html/2509.21867 |
| FastEnhancer-B, 16k | 92K | 262M | 32/16 | 3.13 / .945 | same |
| FastEnhancer-S, 16k | 195K | 664M | 32/16 | 3.19 / .947 | same |
| BSRNN small, 16k | 334K | 245M | not stated | 3.06 / .942 | same |
| LiSenNet, streamable retrain | 37K | 56M | not stated | 2.98 / .941 | same |
| FastEnhancer-T / B / S, **48k** | 28K / 101K / 207K | 177M / 750M / 1.82G | 21.3/10.7 | not stated | https://github.com/aask1357/fastenhancer |
| TF-Refiner-T / S / B, **48k**, no look-ahead | .09M / .19M / .45M | 1.27G / 2.03G / 3.85G | 40/20, 40 | 3.10 / 3.36 / 3.36, STOI not stated | https://arxiv.org/html/2609.29463 |
| TF-Refiner-B, **48k**, look-ahead | .47M | 4.35G | 40/20, 80 | 3.47 / .951 | same |
| aTENNuate (state space, raw audio), 16k | .84M | 330M | 46.5 | 3.27 / not stated | https://arxiv.org/html/2409.03377 |
| LaCo-SENet, 16k | 1.37M | not stated | 25/6.25, 12.5 | 3.35 / .952 | https://arxiv.org/html/2606.19688 |

- FastEnhancer, TF-Refiner and LaCo-SENet train on PESQ-type losses, which flatters PESQ [D].
- LaCo-SENet runs at RTF 4.59 frame by frame (one Xeon thread). Its authors say "unidirectional" SEMamba (3.29) and xLSTM-SENet (3.26) still use non-causal padding.
- DPDFNet-2 (16k, 2.49M, 1.35G), own low-SNR set: PESQ 3.14 vs 3.04 for its equally trained DeepFilterNet2-type baseline (0.36G) [V] https://arxiv.org/html/2512.16420v2
- FastEnhancer code is MIT; its weights are not.

**Training effort.** GPU hours: stated nowhere. TF-Refiner: 400k steps, batch 2, 2 s crops (about 444 h of audio [D]). LaCo-SENet: 400k steps, batch 8. aTENNuate: 500 epochs. DPDFNet: 1.6M steps, batch 32, 3 s (42,667 h).

**Ablations: what matters**
- TF-Refiner: direct mapping instead of 3x3 deep filtering costs 0.24 PESQ and 1.79 dB; training on 16k and 48k together adds 0.12 PESQ.
- DPDFNet: over-attenuation loss +0.07 PESQ, +0.96 dB; then 5,000 fine-tuning steps on continuous 30-40 s segments +0.12 PESQ, +2.06 dB; dual-path blocks +0.10 PESQ for 3.75x MACs [D].
- FastEnhancer: time kernel 3 instead of 1 gives no gain, only cost.
- aTENNuate: BatchNorm+ReLU costs 0.22 PESQ; STFT instead of raw audio 0.34.

## D. Parallelisable recurrences

| Comparison [V] | Quality | Training speed |
|---|---|---|
| Bidirectional SRU / GRU / LSTM, waveform enhancement https://pmc.ncbi.nlm.nih.gov/articles/PMC9611713/ | PESQ 2.57 / 2.52 / 2.50 | forward+backward 7.1 / 71.6 / 96.0 ms: 10x and 13x [D] |
| Mamba / S4 / LSTM, causal, about 445K params https://arxiv.org/html/2410.11062v2 | PESQ 2.42 / 2.36 / 2.32 | not stated |
| Mamba-7 / xLSTM-7, causal https://arxiv.org/html/2507.04368v1 | PESQ at 5 dB 1.90 / 1.88 | bidirectional versions .0566 / .2567 s per step: 4.5x [D] |
| Mamba / GRU https://arxiv.org/html/2409.10358 | 20 ms: 2.27 / 2.22; 10 ms: 2.21 / 2.24; 5 ms: 2.15 / 2.21 | not stated |
| SRU / cuDNN LSTM, text https://arxiv.org/abs/1709.02755 | SRU better | 5-9x |
| minGRU / GRU, no audio tasks https://arxiv.org/html/2410.01201 | no GRU quality row | 175x at 512 steps, but against plain-PyTorch loops, not cuDNN; +88 % memory |

Not found: minGRU, LRU, RG-LRU, S5 or QRNN against GRU in enhancement or voice activity detection.

## E. Presence as sequential detection

- Hysteresis helps weak detectors, not neural ones: MCC 0.41 to 0.47 (WebRTC), 0.72 to 0.71 (Silero); 21 files, 50 ms windows [V] https://arxiv.org/html/2601.17270v1
- Sohn: likelihood ratio with first-order Markov hang-over [S] https://koreascience.kr/article/CFKO199811920214955.pdf ; Ramírez: multiple-observation ratio, better [S] https://www.academia.edu/9230421/Statistical_Voice_Activity_Detection_Using_a_Multiple_Observation_Likelihood_Ratio_Test . Onset delays: not found.
- CUSUM for voice onset: not found.
- Neural gate or learned expander papers: not found. Nearest: gate settings for kick drum chosen by maximising signal-to-distortion ratio [S] https://www.dafx.de/paper-archive/2009/papers/paper_60.pdf

Not read: Mauler & Martin 2007.

## Implications for the design

1. LIVE filter: minimum-phase FIR from the gains, about 384 taps at 48 kHz (8 ms, as in both FIR papers) [D], crossfaded every hop.
2. Train through the real FIR, conversion and crossfade included. Do not steer by SI-SDR: minimum phase changes phase [D].
3. Consider a 3-5 ms LIVE variant with overlap-add and a short synthesis window: it beat the linear-phase equaliser by 0.10-0.27 PESQ and 0.7-2.1 dB.
4. LIVE analysis: 20 ms or longer, newest samples untapered, 2.7 ms hop.
5. Low latency costs compute first: at equal MACs, 3 ms lost 0.17 PESQ and 1.5 dB. Hypothesis: slow context trunk (10.7 ms) plus tiny fast head (2.7 ms).
6. For zero latency predict magnitude gains, never future complex frames.
7. STUDIO: design for 40 ms, start near FastEnhancer-B 48k (750M MAC/s) plus 3x3 deep filtering. A further 40-60 ms bought about 0.1 PESQ: optional.
8. Recurrence: a parallel one is justified for STUDIO (published gains 5-13x over LSTM/GRU, not 175x). For LIVE, test it against GRU: Mamba fell behind at 5 ms.
9. Cheapest gain: over-attenuation loss plus a short fine-tune on long continuous clips with pauses (+0.19 PESQ, +3.0 dB together, no inference cost).
10. Presence head: joint log-odds output; hold and hysteresis as controls against chatter. CUSUM-style opening is our own experiment: plot onset delay against false openings, on singing too.
