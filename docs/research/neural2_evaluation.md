# Judging a gate without a listening panel (2026-12-23)

**[V]** read on the primary page, **[S]** search snippet only, **[I]** my inference or arithmetic. Extends `NEURAL_DESIGN.md` section 7 and `neural_losses_and_data.md` 1B; fitted to today's `ML/zgml/exam.py` and `measures.py`.

**Answer.** No predictor of listener votes can decide between two good systems. Decide with direct measures (voice and noise are known) at equal noise reduction; predictors are a second opinion.

## 1. Agreement with listeners

| Measure | Correlation with votes per clip: URGENT 2024 / 2025 / CHiME-7 [V] [1](https://arxiv.org/html/2601.18438) | Same verdict as listeners on two systems (win, tie, lose), %: URGENT 2024 / CHiME-7 [V] [2](https://arxiv.org/pdf/2609.39032) | Rank correlation with A/B preference [V] [3](https://arxiv.org/pdf/2610.36892) |
|---|---|---|---|
| SCOREQ | 0.79 / 0.74 / 0.75 | 74 / 66 | 0.75 |
| UrgentMOS (trained on URGENT data) | 0.77 / 0.74 / 0.76 | not tested | not tested |
| Distill-MOS | 0.76 / 0.71 / 0.72 | 73 / 49 | 0.41 |
| NISQA | 0.71 / 0.68 / 0.48 | 67 / 41 | 0.33 |
| UTMOS | 0.72 / 0.65 / 0.26 | 73 / 9 | 0.21 |
| DNSMOS | 0.65 / 0.65 / 0.28 | 53 / 31 | overall 0.31, background 0.40, signal 0.08 |
| ESTOI, SI-SDR, PESQ | not given | not tested | 0.48, 0.47, 0.31 |

Guessing gives about 33 % [I]. The best tested (UniVERSA-Ext, 77 / 62, no licence stated) still errs on a quarter of the pairs [V] (2). Two listening tests of the same clips agree only 0.7–0.8 [V] [4](https://arxiv.org/pdf/2110.01763). In the VoiceMOS Challenge 2026 the best prediction of paired votes reached 0.49, of single votes 0.78 [V] [5](https://arxiv.org/pdf/2609.13792).

- **Typical error:** ranking two systems that listeners call equal [V] (2).
- **Fooled by suppression:** systems tuned on DNSMOS scored best on it and were the worst for listeners [V] [6](https://arxiv.org/html/2402.01413). The system with the poorest intelligibility (ESTOI 0.53) had top DNSMOS and NISQA [V] [7](https://arxiv.org/html/2507.11306v2).
- **ESTOI is deaf where a gate works:** `pystoi` runs at 10 kHz and drops frames 40 dB below the loudest [V]; nothing above 4.3 kHz and no pause counts [I].
- **Full band:** 16 kHz predictors do as well on full-band submissions (Distill-MOS 0.80 against 0.79) [V] [8](https://arxiv.org/pdf/2502.05356), so votes hardly depend on the top octave [I]. Measure it directly.
- **Singing:** no listener-checked measure for noise suppression found. Nearest: the 2f-model, best in separation tests that included singing (0.86; PESQ 0.72–0.77; SI-SDR in the lowest third) [V] [9](https://arxiv.org/pdf/2110.11438). It skips stretches where the clean voice is silent, so it does not hear pauses [V] [24](https://arxiv.org/html/2107.10151).
- **POLQA:** licensed only. **ViSQOL:** its authors report mixed results on denoising and trouble with silence [V] [10](https://github.com/google/visqol).
- **Word error rate:** low correlation with quality [V] [11](https://arxiv.org/html/2401.14444v1); a good value may mean the system did nothing [V] [12](https://arxiv.org/html/2509.20969v1). Phoneme similarity catches lost words, but so do our direct measures [I].

## 2. Files (sizes and licences [V] from the hosting pages)

| Measure | File | MB | Licence | Rate |
|---|---|---|---|---|
| Distill-MOS | [`distillmos-0.9.1-py3-none-any.whl`](https://pypi.org/project/distillmos/) | 15.6 | MIT | 16 kHz |
| DNSMOS P.835 | [`sig_bak_ovr.onnx`, `model_v8.onnx`](https://github.com/microsoft/DNS-Challenge/tree/master/DNSMOS) | 1.4 | CC BY 4.0, code MIT | 16 kHz |
| 2f-model | [`seabass_2f-0.1.0-py3-none-any.whl`](https://pypi.org/project/seabass-2f/) | 0.02 | Apache 2.0 | 48 kHz, needs the clean voice |
| SIGMOS | [`model-sigmos_1697718653_41d092e8-epo-200.onnx`](https://github.com/microsoft/SIG-Challenge/tree/main/ICASSP2024/sigmos) | 26.3 | MIT | 48 kHz; marked alpha, correlation not found |
| UrgentMOS | [`model.pt`](https://huggingface.co/urgent-challenge/urgent-mos-f1c1m5dcorpus) | 522 | CC BY 4.0 | not stated |
| SCOREQ | [`adapt_nr_telephone.onnx`](https://zenodo.org/records/15739280) | 378 | **CC BY-NC 4.0**, corrected this month from CC BY | 16 kHz |
| NISQA | [`nisqa.tar`](https://github.com/gabrielmittag/NISQA) | 1.1 | CC BY-NC-SA 4.0 | up to 20 kHz |

Speed on a processor: not found for any. Millions of weights: DNSMOS 0.17, NISQA 0.25, Distill-MOS 4.3 [V] (8).

**PESQ, already installed:** the package says MIT, but the ITU source inside forbids nearly every use without a licence, commercial use of results included [V] [13](https://raw.githubusercontent.com/ludlows/PESQ/master/pesq/pesq.h). It lacks the 2018 correction and reads about 0.8 too low [V] [14](https://arxiv.org/html/2505.19760v2). Drop it.

## 3. Measures for gates

S, N, X, Y: voice, noise, input, output; P: mean power.

| Measure | Definition | Remark |
|---|---|---|
| SNRI, NPLR [V] [15](https://www.etsi.org/deliver/etsi_ts/126000_126099/126077/19.00.00_60/ts_126077v190000p.pdf) | NPLR = 10 lg(P_Yq/P_Xq); SNRI = 10 lg[(P_Ys/P_Yq − 1)/(P_Xs/P_Xq − 1)]; s: speech frames, q: frames with the voice 19–34 dB below its active level | **Misleading for gates** [I]: q contains word ends, so cutting them earns points; muting pauses by 40 dB gives SNRI ≈ 40 dB with the noise under the voice untouched |
| G.160 TNLR, DSN | not read (ITU server error) | |
| P.56 active level | 30 ms smoothing, 200 ms hangover, 15.9 dB margin [V] [16](https://github.com/openitu/STL) | for alignment; a suppressor may change it by 2 dB at most [V] (15) |
| Opening time [V] [17](https://www.etsi.org/deliver/etsi_ES/202700_202799/202737/01.05.01_60/es_202737v010501p.pdf) | word start to full opening, 5 ms level track | should be ≤ 15 ms |
| Noise level variation [V] (17) | output minus reference level, 35 ms track | ≤ 10 dB, tested around far-end speech |
| Over-suppressed frame | Σ max(│S│^0.3 − │Y│^0.3, 0)² > 0.1 Σ│S│^0.6 | [Eskimez](https://ar5iv.labs.arxiv.org/html/2110.09625) prints the right side unsquared and the spectra swapped [V]; corrected here. 0.1 equals 11 dB off the whole frame [I] |
| Musical noise [V] [18](https://naist.repo.nii.ac.jp/record/4778/files/IWAENC_2008_9080.pdf) | LKR = log(κ_Y/κ_X), κ = mean(p⁴)/mean(p²)², p: power of a line over noise-only frames | r = 0.84, nine listeners; log base not stated, natural assumed |
| Voice distortion SSDR [V] [19](https://ar5iv.labs.arxiv.org/html/1908.05087) | 10 lg(Σs²/Σ(s̃−s)²), clipped to −10…30 dB, mean over speech frames; s̃: voice through the same gains | our gate only |
| TS 103 281, for newer bandwidths than EG 202 396-3 [V] [20](https://www.etsi.org/deliver/etsi_ts/103200_103299/103281/01.03.02_60/ts_103281v010302p.pdf) | predicts P.835 votes at 48 kHz; per condition, unseen tests: signal 0.83–0.96, background 0.95–0.99, overall 0.95–0.97 | parameters published; no ready program found |

All can be written freely [I]; patents not searched.

**Commercial products** give no gains. Phase inversion (render s+n and s−n, add and subtract) errs both ways, mostly at pauses and fricatives [V, PubMed] [DOI](https://doi.org/10.1044/2022_AJA-22-00023): exactly where a gate acts. Keep comparing Y with S and N in tiles (band × frame) where one is 10 dB above the other, as `measures.py` does [I].

## 4. Statistics

- **Resample people, not scenes.** Plain bootstrap intervals were 1.5–2 times too narrow on real speech [V] [21](https://ar5iv.labs.arxiv.org/html/1912.09508). In our exam 40 of 92 voice scenes come from eight people.
- **Size** [I]: n = 7.85·D·(σ/δ)² for 80 % power; σ: spread of the paired difference, D ≈ 1.5 for repeated voices. 92 scenes resolve 0.36 σ, eight scenes only 1 σ.
- **Level:** DNSMOS is very sensitive to it [V] (6). One delay and one gain per product, from the active voice, never from the total.
- **Run-in:** the norms score only after 5 s of noise (17), or 8 s of noise plus 16 s with voice (20) [V]. Our 2 s penalise slow adapters.
- **Home advantage:** Squim, trained on DNS 2020, reached 0.62–0.66 with preferences on DNS 2020 clips (3); elsewhere it matched the very measures it imitates at only 0.2–0.3 (6) [V].
- **Operating point:** one loss weight slides a suppressor between clean background and intact voice [V] [22](https://arxiv.org/pdf/2111.11606). Compare curves, not points.

## 5. What listeners notice

| Quantity | Noticeable |
|---|---|
| Noise level alone | 0.7 dB [V, PubMed] [DOI](https://doi.org/10.1177/2331216515572316) |
| Voice-to-noise ratio | 3 dB, practised listeners 2 [V] (same); 6–8 dB to want a change [S] |
| Noise fluctuation | about 1 dB (earlier note) |
| Human score, 1–5 | below 0.125 a tie (2); A/B tests agree 70 % below 0.4, 80 % up to 0.8, 95 % above [V] [23](https://arxiv.org/html/2506.23874v1) |
| LKR | 0.45 = one step of five [I] from (18) |
| PESQ | unrelated to audible difference: 0.05 [V] (3) |
| ESTOI, SI-SDR, milliseconds of lost onset | not found |

## Our exam

**Scenes.** Keep the 96. Render each twice in a row and score the second pass; report the first as "cold start". Add 12 without noise (do no harm). Claim something about a kind only with 20 or more different voices (whispers and shouts now have 8 scenes, VocalSet four singers); otherwise call it an indication.

**Measures that decide** (names from `measures.py`; * = my judgement, no listener data)

| Measure | Formula | Real difference |
|---|---|---|
| `pause`, `under` | 10 lg(P_Y/P_X) in pauses; in tiles with N > S + 10 dB | 3 dB |
| `wobble` | spread of the residual level in pauses | 1 dB |
| `cut` | loudness-weighted share of tiles with S > N + 10 dB that come out 3 dB too low | 5 points* |
| `begin`, `end` | level of the first 40 ms and of word tails | 3 dB* |
| opening time (new) | first moment after which the voice stays within 3 dB; **5 ms** track, 21 ms frames hide it | 5 ms*; also the share of words over 15 ms |
| LKR (new) | section 3, 200 Hz–8 kHz, where the residue is audible | 0.45 |
| false openings (new) | share of voice-free time attenuated by less than 10 dB | 5 points* |

Give `pause`, `under`, `cut` also above 8 kHz, and for all the mean and the worst tenth of the scenes. Report `under` − `pause` (how far the noise jumps with the voice) without scoring it.

**Second opinion, never decisive:** Distill-MOS, DNSMOS background, ESTOI, SI-SDR; 2f-model for singing. Under 0.125 is a tie. If they contradict the direct measures, someone must listen.

**Fair ranking**

1. Freeze scenes, settings and thresholds before training. Choose settings and checkpoints on `valid` scenes only.
2. Per product: the default plus five settings of its main control, each used for all scenes.
3. Plot damage (`cut`, `begin`, `end`) against `under` and against `pause`. Compare at 6, 12, 18 dB and at 12, 24, 36 dB by interpolation; "cannot reach" is a result.
4. Bootstrap by person, 10 000 draws, interpolating inside each draw. **Better** means: the 95 % interval, corrected for the number of comparisons (Holm), excludes zero and the mean passes the threshold. Otherwise: tie.
5. The overall winner has less damage at equal reduction and is worse on nothing. Else say what is traded.
6. At most one summary number: the share of the way from the classic gate (0) to the ideal gains (1), damage weighted 1.42 [I].
