# Why small real-time denoisers disappoint, and what to fix before training (2026-12-23)

**[V]** read on the linked page, mostly through a page-reading tool; RNNoise's code and DPDFNet's table checked twice. **[S]** search snippet only. **[I]** my inference, arithmetic or reading of our code. Extends `neural_losses_and_data.md`. "Pilot": the planned 2.4-minute runs, after the owner's go.

## 1-2. Failures, causes, cures

| Failure | Evidence, cause | Cure |
|---|---|---|
| Word beginnings after silence | A user: RNNoise loses "th" and "h" after a pause [V](https://obsproject.com/forum/threads/rnnoise-is-fantastic-but-it-has-a-_severe_-problem-the-th-sound.139123). DPDFNet cut the first word after 3-4 s of silence, then leaked noise; trained on 3 s clips [V](https://arxiv.org/html/2512.16420v2) | 5,000 steps on continuous 30-40 s: PESQ 2.92 to 3.04, SI-SNR 11.2 to 13.3 dB [V, same] |
| Laughter, shouting, singing | Challenge entries removed parts of emotional and sung clips [V](https://ar5iv.labs.arxiv.org/html/2009.06122); users of a commercial suppressor report muted laughter and loud speech [S] | Microsoft trains on singing, emotional speech, 2 h of laughter [V](https://ar5iv.labs.arxiv.org/html/2111.11606). Gain: not found |
| Singing against music | DeepFilterNet's author left singing out: too like the noise set's music [V](https://github.com/Rikorose/DeepFilterNet/issues/38) | Not found |
| Low male voices | One version thinned a male voice, not female ones [V](https://github.com/Rikorose/DeepFilterNet/issues/403); English speech with a low third formant gains 2-3 dB less [V](https://arxiv.org/html/2509.18885) | First case: never skipping a processing stage [V, same issue] |
| Keyboard, knocks | Clicks often share the background's level [I] | RNNoise gives "foreground noise" its own level [V](https://raw.githubusercontent.com/xiph/rnnoise/main/README). A small LSTM trained on 15 transients, 5-15 dB above the voice, was preferred to no processing by 20 listeners [V, PubMed](https://doi.org/10.1177/23312165211041475) |
| Sudden new noise | Noise trackers steered by voice presence stagnate at an abrupt step | Smoothed presence capped at 0.99 [V](https://www.inf.uni-hamburg.de/en/inst/ab/sp/publications/paper-in-journals-pdf/2012-gerkmann-hendriks-ieee-transactions-on-audio-speech-and-language-processing.pdf) |
| Pumping, musical noise | The loss ignores how the residue sounds [I] | A term on the *shape* of the residue: kurtosis ratio 0.26 to 0.13 (café), 0.20 to 0.18 (unseen bus); voice PESQ up 0.06-0.32 [V](https://ar5iv.labs.arxiv.org/html/1908.05087) |
| Band-limited, clipped input | RNNoise trained on full band failed on audio cut at 8 kHz [V](https://jmvalin.ca/demo/rnnoise). Clipping: no ablation found | Random cut-offs, bands above not judged; a quarter of mixtures limited to full scale [V](https://raw.githubusercontent.com/xiph/rnnoise/main/src/dump_features.c) |
| Rooms | Trained without them: STOI 75.5 on reverberant speech, *untouched* 78.7, trained with them 86.8 [V](https://cdn.amazon.science/67/e1/475fc9f0480cb36a32ae584b8cea/on-the-robustness-of-deep-learning-based-speech-enhancement.pdf) | Ours has rooms |
| Other voices | one video-call service keeps them [S]; DeepFilterNet can mix talkers 15-30 dB down into the *target* [V](https://raw.githubusercontent.com/Rikorose/DeepFilterNet/main/libDF/src/dataset.rs) | Sold as a separate mode [S] |
| Reset | DeepFilterNet's replays old speech: 0.7 s after 15 resets [V](https://github.com/Rikorose/DeepFilterNet/issues/719) | Test: reset equals new instance |

Not found: numbers for whispers, breathy voices, high female notes, beeps, coded input.

## 3. Mixing

| | SNR, dB | Without noise | Scene | Audio seen |
|---|---|---|---|---|
| RNNoise ([code](https://raw.githubusercontent.com/xiph/rnnoise/main/src/dump_features.c), README) | -25 to 30, mean 2.5 [I] | 11 % [I]; 1 in 12 nearly | 20 s | 75,000 steps x 128: 53,000 h [I] |
| DPDFNet [V] | -5 to 40 | not stated | 3 s, then 30-40 | 42,667 h |
| Microsoft [V] | normal, 5±10 | not stated | 10 s | not stated |
| Ours | -3 to 45, mean 21 | **none**; 8 % at 50-80 dB | 8 s, then 32 | 290-430 h |

- **SNR law:** exact training SNRs matter little [V, PubMed](https://doi.org/10.1109/TASLP.2018.2842159). Ablations of clean-only or noise-only shares: not found.
- **Length** (GRU): PESQ 2.58 at 1 s, 2.59 at 5 s, 2.64 at 10 and 20 s [V](https://ar5iv.labs.arxiv.org/html/2001.10601).
- **Diversity:** gains flatten beyond 100 speakers; more noise *types* help, more hours of the same types do not [V](https://arxiv.org/html/2412.14890). We have over 550 speakers but at most 20 singers [S](https://zenodo.org/records/1442513): our thin spot [I].
- **Balance:** 900 h from one source hurt [V](https://arxiv.org/html/2406.04269v1); 700 curated hours beat 2,500 on 7 of 10 measures [V](https://arxiv.org/html/2506.23859v2).
- **Noisy "clean" voices:** a median loss regained 0.19 PESQ at best [V](https://ar5iv.labs.arxiv.org/html/2105.12315); RNNoise's README and DPDFNet clean them first [V]. So do we (`purified`).
- **Reverberation in the target:** kept 3.31, shortened 3.36 MOS (±0.04); on reverberant recordings 3.05 and 3.37 [V](https://ar5iv.labs.arxiv.org/html/2206.07917). Telephony; a gate should keep it [I].
- **Equalisers, level:** Microsoft filters 80 % of clips [V]. Level variation raised STOI from 86.3 to 92.3 [V, Amazon]; ours cannot see level [I].

## 4. Losses against damage

- **Crowds accept damage.** Speech weight 0.05 got MOS 3.93, weight 0.3 got 3.65, yet the authors heard distortion below 0.35 [V](https://ar5iv.labs.arxiv.org/html/2001.10601). Crowd MOS must not choose our voice weight.
- **Loss tuning gives little.** All ten variants made word errors *worse* than the untouched input (27.9 to 30.1-31.9 %). Extra terms gave nothing; a 64 instead of 20 ms loss window gave 31.0 to 30.1 %; ERB weighting was worst [V](https://ar5iv.labs.arxiv.org/html/2111.11606).
- **Over-suppression term:** signal score 2.94 to 3.19, but NISQA 3.95 to 3.80 [V, DPDFNet].
- **Residual noise:** adding 0.3-0.8 of the input back cut word errors by about 20 % [V](https://ar5iv.labs.arxiv.org/html/2201.06685). A network trained for only +10 dB SNR was preferred to one removing everything; both lowered intelligibility [S](https://ntnuopen.ntnu.no/ntnu-xmlui/bitstream/handle/11250/2590000/Gelderblom+et+al.%2C+2018.pdf?sequence=1). *Range* does this without training [I].
- **"Do no harm" outputs:** nothing new found.
- **Correction** (`judge.py`, design section 7): with weight c = 1.42 the logistic loss is smallest at ln(S/N) + ln c, 1.5 dB towards the voice, not at the true share [I].

## 5. Minutes and hours

- A small recurrent network trained on 10 s lost 2.4 dB SI-SDR and 0.27 PESQ on 90 s; its GRU twin did not. Cause: a state update without contraction [V](https://arxiv.org/html/2601.14925v1). Our cell averages, so it cannot drift, but it can **latch**: a steered floor that waits during "voice" never learns a new noise [I].
- Speech recogniser trained on 6 s: 49.0 % word errors on 66 s recordings; 16.2 % when states of earlier batches were handed on with probability 0.5; 4.7 % with more diverse data [V](https://ar5iv.labs.arxiv.org/html/1910.11455). RNNoise hands states on at every batch [V](https://raw.githubusercontent.com/xiph/rnnoise/main/torch/rnnoise/train_rnnoise.py); ours restart with every scene.
- `train.py` credits long scenes with 3 dB; DPDFNet's table: 2.1.

## 6. Pre-flight list

From [Karpathy](https://karpathy.github.io/2019/04/25/recipe/) and Google's [playbook](https://github.com/google-research/tuning_playbook) [V]; item 2 [I].

1. Listen to 30 scenes as they enter `judge`: mix, voice, difference.
2. Bracket the loss: constant answer, untrained gate, oracle (odds = ln(S/N) + 0.354). Report progress as a percentage of that range.
3. Overfit two scenes almost to the oracle.
4. Zeroed input must do clearly worse.
5. Same settings, two seeds: their gap is the smallest difference that counts.
6. Best learning rate not at the edge of those tried; a curve still falling at the end: too short.
7. A larger network must reach a lower training loss.
8. Follow fixed scenes through training; choose the checkpoint afterwards.

## What to change before training

| # | Where | Change | Reason | Cheap test |
|---|---|---|---|---|
| 1 | `train.py`, `check()` | Now 24 scenes, one mean. Add an exam by category: onset after 20 s, whisper, laughter, shout, low male, held high note, noise-free, keystrokes, fan switched on, 10 minutes. Voice lost and noise left for each | A mean hides the failures above [I] | Untrained network and DSP gate: over 3 dB between categories proves the mean blind |
| 2 | `noises()`, `make()` | Separate SNRs for floor (10-60 dB) and events (-15 to 30). Today a generated click is at most 18 dB above the floor: a loud keyboard in a quiet room is rare [I] | RNNoise's foreground noise | Pilot pair: noise left of keystrokes over a -55 dB floor |
| 3 | `voice()`, `noises()` | Pauses up to 20 s in the 32 s scenes (inserted ones end at 4 s); hiss and hum switching on and off (now constant or drifting) | DPDFNet; stagnation | Voice lost in the first 50 ms after 1 and 20 s; seconds until a new fan is closed |
| 4 | `make()` | One gain curve on voice *and* noise, so shares stay exact: hard clipping, digital gaps, slow AGC [I]. No noise at all in 5-10 % | RNNoise clips and has noise-free scenes | Voice lost on noise-free fades and reverb tails |
| 5 | `hum()`, `revoiced()` | Hum, mains included, sways by up to ±95 cents, like a wavering sung note, and counts as noise; 46 % of scenes hold tonal noise, 28 % are sung [I]. Keep hum steady; make sung speech (`synth.series`, note steps, vibrato) from our 550 speakers | Singing/music conflict; few singers | Voice lost on held notes against noise left on held flute and violin |
| 6 | Budget | Is one hour enough? It hears 100-180 times less audio than RNNoise or DPDFNet [I] | Section 3 | 2.4 against 9.6 minutes: a gain above the seed gap asks for more |
| 7 | `felt` | Listen to all 220 files (24 minutes): each is heard 35-55 times [I] | Curation beats hours | Count flawed files; drop them |
| 8 | `kernels.py`, `model.py` | Optional start state, handed on with probability 0.5; slowest rate for steered floors | Section 5 | Same 10 s at the start and after 10 minutes; fan test |
| 9 | `judge.py` | Add a window near 64 ms; residue-shape term only if the exam shows pumping | Section 4 | Pilot pair judged by the exam, not the loss |

Leave alone: SNR law, voice weight, loss family; no evidence that they decide the result.
