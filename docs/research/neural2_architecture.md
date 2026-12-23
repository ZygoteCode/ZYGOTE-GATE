# Architecture: quality per multiplication (2026-12-23)

**[V]** read on the primary page or PDF (partly through a page-reading tool: re-check before publishing), **[S]** snippet only, **[I]** my inference or arithmetic. The evidence tables are [V]; differences are my subtraction. Compare PESQ only inside one row or family. Up to 0.03 PESQ is noise: that is the spread of five seeds in [SlowFast](https://arxiv.org/pdf/2411.02019), and widths 20/24/28 of [one net](https://arxiv.org/html/2609.29866v1) gave 2.90/3.01/2.93.

## 1. What each component buys

| Change | PESQ | SI-SNR, dB | MAC/s | Net |
|---|---|---|---|---|
| Recurrent gate per channel, fed by energy pooled over frequency | +0.04 | +0.38 | +2 % | [GTCRN](https://sigport.org/sites/all/modules/pubdlcnt/pubdlcnt.php?fid=9363), 34M |
| The same, larger | +0.10 | +0.58 | +13 % | [UL-UNAS](https://arxiv.org/html/2503.00340v2), 24M |
| The same plus a gate per band | +0.16 | +0.86 | +25 % | UL-UNAS |
| Fixed gain and bias per channel and band | +0.05 | +0.17 | 0 | UL-UNAS |
| Own recurrent weights for 8 band groups | +0.05 | – | 0 | [FSPEN](https://research.samsung.com/blog/FSPEN-AN-ULTRA-LIGHTWEIGHT-NETWORK-FOR-REAL-TIME-SPEECH-ENAHNCMENT), on a light DPCRN |
| Per-frame mixture of kernels, 3-5x weights | +0.16 / +0.06 / +0.02 | +0.74 / +0.38 / +0.19 | +20 / +10 / +7 % | [AdaptCRN](https://arxiv.org/pdf/2502.14224v2), 34M / 734M / 1.7G |
| Fine path below 2 kHz fused with the coarse path, equal weights | +0.10 | +0.60 | −4 % | [CoFi-Lite](https://arxiv.org/html/2607.10142), 13M |
| Trunk at half the frame rate | −0.01 | +0.04 | −35 % | [HALO](https://arxiv.org/pdf/2606.12328), 34M |
| Half rate, savings spent on width | +0.10 / +0.06 / +0.01 | +0.51 / +0.32 / +0.02 | 0 | HALO, 34M / 225M / 870M |
| 1 → 2 → 3 blocks | 2.97 → 3.07 → 3.06 | – | 39 → 56 → 72M | [LiSenNet](https://arxiv.org/pdf/2409.13285) |
| Time only / bands only / bands-time-bands / four stages | 2.18 / 2.34 / 2.68 / 2.69 | 14.0 / 14.2 / 16.3 / 16.3 | not stated | [LCT](https://arxiv.org/pdf/2505.21057), 350M |

- **No lever:** activation type (PReLU, GELU, Swish: all 1.99, UL-UNAS); LayerNorm against BatchNorm (18.9, 19.0 dB, [FastEnhancer](https://arxiv.org/html/2509.21867)).
- **Unsettled:** temporal convolution. Useless beside a GRU (FastEnhancer), but removing it beside a *diagonal* recurrence like ours cost 0.35 PESQ ([S3G-Net](https://repository.essex.ac.uk/43502/1/S3G-Net.pdf), trained on PESQ, so inflated).
- **Across bands:** FastEnhancer prefers attention to a GRU (similar STOI, better SI-SDR; figure only). Without exchange between bands [BASENet](https://arxiv.org/html/2606.12662v1) (non-causal) lost 0.13 PESQ; splitting its encoder into 3 / 8 / 12 bands gave 3.55 / 3.52 / 3.47. MLP against attention: not found.
- **Token MLP:** removing the gated one cost LiSenNet 0.09 PESQ for 14 % fewer MACs. Expansion ratio: not found.
- **Challenges:** no low-complexity track found in URGENT 2026 [S].

Pattern [I]: multiplications limit these nets, weights do not.

## 2. Scaling: PESQ / dB (weights, MAC/s)

| Family, data | about 80k | 200-350k | 0.5-1M | 2M |
|---|---|---|---|---|
| DPCRN, DNS5 (AdaptCRN paper) | 2.31 / 14.4 (81k, 195M) | 2.52 / 15.6 (301k, 734M) | 2.61 / 16.0 (787k, 1.7G) | – |
| CRUSE, DNS, gain over noisy ([two-step](https://arxiv.org/pdf/2309.08144)) | +0.75 / 6.3 (62k, 52M) | +0.99 / 7.5 (350k, 193M) | – | +1.25 / 8.7 (1.9M, 834M) |
| FastEnhancer, VoiceBank | 3.13 / 19.0 (92k, 262M) | 3.19 / 19.2 (195k, 664M) | 3.26 / 19.6 (1.1M, 11G) | – |
| [TF-Refiner](https://arxiv.org/html/2609.29463) 48 kHz, VoiceBank | 3.10 / 17.1 (90k, 1.3G) | 3.36 / 18.4 (190k, 2.0G) | 3.36 / 18.4 (450k, 3.9G) | – |

CRUSE MAC/s: operations per frame × 62.5 [I]. 3M weights in the same families: not found. With large data, each doubling of MACs brings 0.07-0.13 PESQ up to about 2 GMAC/s [I]. On VoiceBank (9 h) the curve flattens after 200k weights. Our 55.6 h of voices lie between. Training volume matters less: with a tenth of the clips, 4 s crops and batch 8, UL-UNAS lost only 0.05 PESQ and 0.23 dB.

## 3. One network, several latencies

- [One Model, Many Latencies](https://arxiv.org/html/2606.25621v1), 2.9M weights, shared against specialised: 2.15 / 2.19 without look-ahead, 2.24 / 2.27 with 20 ms. Sharing costs 0.03-0.04 PESQ; 20 ms bring 0.08. A final phase with one decoder per exit, everything before it at a tenth of the learning rate, recovered 0.02-0.03.
- [Early-exit study](https://arxiv.org/pdf/2609.29867), 6-42 MMAC/s: supervising every depth of one net gave 0.04-0.11 PESQ over nets of equal cost trained alone (once with 1.0 dB less SI-SDR). Choosing the depth frame by frame added nothing.

## 4. Distillation

| Student | Teacher, loss | Gain |
|---|---|---|
| 62k weights, 35,500 h (two-step) | 1.9M causal, outputs | 0.00 PESQ, +0.01 dB |
| same | inner similarity first, then truth only | +0.06, +0.43 dB (+0.91 dB at −5 dB SNR); 240k weights: +0.04, +0.36 dB; 350k: +0.02, +0.03 dB |
| 0.6M, 20 epochs ([I2RF](https://arxiv.org/html/2506.13127v2)) | 3.5M causal, outputs | +0.01, −0.45 dB |
| same | several calibrated layers | +0.22, +0.69 dB |
| 2.2M ([RaD-Net 2](https://arxiv.org/html/2406.07498v1)) | same size but non-causal / larger causal | DNSMOS overall +0.07 / +0.02 |
| 1 / 2 layers ([RT-SEMamba](https://arxiv.org/html/2608.12099v1)) | 8 layers | +0.12 / +0.03 |

A [third comparison](https://arxiv.org/pdf/2507.19208) agrees: distilling the mask gave nothing, the first layer harmed, layers near the output helped. Gains at equal total time, teacher included: not found.

## 5. Output type and low SNR

| Net | Output | PESQ | SI-SDR, dB |
|---|---|---|---|
| LCT, 140k | magnitude mask / complex mask / complex mapping | 2.68 / 2.65 / 2.60 | 16.3 / 15.9 / 15.3 |
| [DeepFilterNet](https://ar5iv.labs.arxiv.org/html/2110.05588), 48 kHz | 32 band gains / plus 5-tap filter below 5 kHz | 2.57 / 2.81 | 13.8 / 16.6 |
| [HDF-Net](https://arxiv.org/html/2506.01023), 200k | two complex masks / time filter, then mask / time, then frequency filter | 2.93 / 2.97 / 3.01 | CBAK 3.26 / 3.49 / 3.52 |
| [Two stages](https://arxiv.org/html/2312.12415v1) | mel mask 300k / complex 600k / mask, then complex 560k | 2.43 / 2.45 / 2.58 | 17.0 / 17.0 / 17.6 |

[Low-SNR study](https://arxiv.org/html/2408.14582v1), −20 to 0 dB: complex masks and deep filters tie; small causal nets do poorly below −10 dB; training on −25 to 0 dB helped at every tested SNR; below −5 dB metrics and ears can disagree. Artefacts: LCT's authors report "spectral banding" from DeepFilterNet, and over-suppressed weak fricatives in their own net.

## 6. Below 5 ms

SlowFast (January 2025, 16 kHz): a slow recurrent net steers a tiny fast one.

| Slow net runs every | Latency | MAC/s | PESQ | SI-SNR, dB |
|---|---|---|---|---|
| (single net) | 2 ms | 126M | 2.59 | 17.8 |
| 1 ms | 2 ms | 110M | 2.66 | 18.2 |
| 3 ms | 2 ms | 39M | 2.59 | 17.9 |
| 5 ms | 2 ms | 25M | 2.52 | 17.7 |
| 10 ms | 2 ms | 15M | 2.39 | 17.1 |
| 1 ms | 0.06 ms | 105M | 2.41 | 16.6 |

At 3 ms, setting the decay and input gate of the fast recurrence gave 2.59, scaling and shifting its features 2.45, concatenation 2.07. The first is what our LIVE gates do.

[A 4 ms denoiser](https://arxiv.org/html/2603.29326v1) trained on speech and singing, without recurrence: PESQ +0.12 to +0.21, but STOI −0.016. Single-microphone results from 2026 at 2 ms or less: not found.

## Corrections to our earlier notes

- "Slow trunk plus tiny fast head" is no longer a hypothesis: measured in section 6, and 10.7 ms is too slow for the whole trunk of LIVE.
- "Time kernel 3 brings nothing" was measured beside a GRU, not beside diagonal cells.
- The planned "3 or 4 blocks" comparison tests the weakest lever.

## Decisions for us

Gains [V] from the sources above, on other nets; costs [I] for our trunk (0.77 GMAC/s, 3 blocks, 64 channels, estimated step 150-220 ms).

| # | Decision | Expected gain | Cost | Risk | 3-minute pilot |
|---|---|---|---|---|---|
| 1 | **Multiplicative gates between blocks**: channels × 2σ(W · global tokens), plus fixed gain and bias per band and channel; identity at the start | +0.04-0.10 PESQ, +0.4-0.6 dB (GTCRN, UL-UNAS); +0.05 (fixed part) | +1.5 % MACs, +63k weights, about +3 % time; the fused kernel stays | Pumping | On/off; error of LIVE 0 ms and STUDIO |
| 2 | **LIVE heads after every block**, gate loss only, weight 0.3 fading to 0 | +0.04-0.11 PESQ (early-exit study) | No MACs in the plug-in, +5-10 % time; also gives a 2-block economy mode | Lower SI-SDR | On/off; judge the last head only |
| 3 | **Low bands see their own lines**: 8 nearest contrasts per band. Today all 128 squeeze through 64 units into the 4 global tokens | Up to +0.10 PESQ, +0.6 dB (CoFi-Lite); probably less, we have a fine stage [I] | +0.4 % MACs, +1 % time | Whispers have no harmonics | On/off; noise under the voice below 2 kHz |
| 4 | **Blocks 2 and 3 every 10.7 ms**; trackers and block 1 stay at 5.3 | None: −0.01 PESQ (HALO) for a third fewer MACs | −33 % MACs, −10-15 % time | Late onsets: 5 → 10 ms cost 0.13 PESQ (SlowFast) | Voice lost at onsets, LIVE 0 ms |
| 5 | **Width, not depth**: replace the planned "3 or 4 blocks" test with 2 blocks × 128 channels | 4th block 0 to +0.04 ([DPDFNet](https://arxiv.org/html/2512.16420v2)); width +0.08-0.13 PESQ [I, from DPCRN] | 1.8 GMAC/s, about 300k weights, +50 % time. `inner` must become 256; `train.py` does not pass it | Short pilots favour small nets | Compare slopes from minute 1 to 3, not end values |
| 6 | **No distillation in the first hour.** Later: last-block features from a frozen net that hears the future, then truth only | Outputs 0; features about +0.05 PESQ, +0.4 dB at our size [I, from two-step] | A second hour plus teacher passes | Teacher no better than student | None: needs a trained teacher |
| 7 | **STUDIO: gate first, then filter, never mapping.** Try 5 frames × 1 line against 3 × 3 | Filter +0.24 PESQ, +2.8 dB (DeepFilterNet); time taps CBAK +0.23 (HDF-Net) | 10 outputs per line instead of 18 | Our frames overlap 67 %, taps are redundant | Both shapes; STUDIO error only |
| 8 | **Keep one trunk**; last 10 minutes with the trunk at a tenth of the rate | +0.02-0.03 PESQ (One Model) | None | Collides with the long-scene phase | Fork a late checkpoint, 3 minutes each way |
| 9 | **Trunk keeps steering the gates**; add a second smoothing cell per gate, mixed by the trunk | Steering +0.14 PESQ over scale-and-shift (SlowFast); second cell unknown | +0.4 % MACs | Chatter | On/off; onsets, noise in pauses |
| 10 | **Half the channels from the previous step** before the cells | 0 (FastEnhancer) to +0.35 PESQ (S3G-Net) | No MACs; kernel change | Weak evidence | Only if time is left |

**Pilot plan [I].** Single on/off runs cannot resolve 0.05 PESQ. Cross decisions 1-4 in 8 runs (half of the 16 combinations): 24 minutes, and every effect is the mean of four runs against four. With only 12 minutes: decisions 1-3 in 4 runs. Same validation scenes; accept from 0.2 dB of error upwards.
