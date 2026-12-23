# Quality from one hour on an RTX 2060, and pilots that predict it

Checked 2026-12-23. [V] read on the primary page (assisted reader; numbers behind the decisions re-checked in the raw text), [S] search snippet, [I] my inference or arithmetic. Extends [neural_fast_training.md](neural_fast_training.md). Nothing was run. Most evidence is from language and images; audio is named where it exists.

## 1. Speedruns, December 2026

Cleanest evidence: NanoGPT's [optimisation track](https://github.com/KellerJordan/modded-nanogpt/blob/master/records/track_3_optimization/README.md). Model, data and batch are fixed; score = steps to one loss; seed noise σ = 0.0013; 100 steps are worth 0.0045 [V].

| Change [V] | Steps | Gain |
|---|---|---|
| Adam ("most likely undertuned") | 5625 | |
| Muon without momentum | 8225 | |
| Muon: rates per group and decay tuned | 3500 → 3250 | 7 % |
| Same on a sphere, equally tuned | 3250 | 0 % |
| Cool-down: Adam last 40 %, matrices last 80 % | 3225 → 3175 | 1.6 % |
| Cool-down (time left)^1.2, softer orthogonalisation | 3125 → 3030 | 3 % |
| Adam β2 0.99 → 0.997, biases ([PR 321](https://github.com/KellerJordan/modded-nanogpt/pull/321)) | 2875 → 2830 | 1.6 % |
| SOAP before Muon, every step (same PR) | 2830 → 2800 | 1.1 % |
| Final blend with a 150-step EMA | 2750 → 2720 | 1.1 % |
| Momenta 0.85 and 0.985 instead of 0.95 ([paper](https://arxiv.org/html/2608.22994)) | 2690 → 2635 | 2 %, steps 1.5-2.9 % slower |

Rates, momentum and decay are the big levers; later tricks give 1-3 % each, less than a 3-minute pilot can see [I].

- [Short track](https://github.com/KellerJordan/modded-nanogpt): growing batch 2.248 → 2.203 min; higher rate floor plus length schedule 1.516 → 1.496 [V]. The record's optimizer, [ANVIL](https://github.com/KellerJordan/modded-nanogpt/pull/349), also blends two momenta; no separate ablation [V].
- [CIFAR-10](https://www.lesswrong.com/posts/ymdHH2QcPJrw4CuDz/fable-is-sota-at-cifar-speedrun-and-specification-gaming): 1.98 → 1.83 s by starting on small images [V].
- **Averaging length chosen after the run** ([Karras](https://ar5iv.labs.arxiv.org/html/2312.02696)): over a 5× range of decay times results stay within 10 % of the best; with a fixed length, up to 72 % worse. Higher rates want shorter averages [V].
- [Averaging](https://arxiv.org/html/2502.06761v3) cannot replace decay and adds little after a full one: 3.0425 → 3.0413 [V].
- Our `k/(k+9)`, capped at 0.999, lags 10 % of the run up to step 9,000 but 5 % at step 20,000: pilots and the hour test different recipes [I, computed].
- [Settings per module](https://arxiv.org/html/2512.22382v1) saved 2.3× training length over the best global ones, after 5,000 trials [V].
- Precision: new gains are FP8 and Triton, unavailable on Turing [I].

## 2. Muon on small matrices

- [Small MLPs](https://arxiv.org/html/2604.15297v2), 17 datasets × 5 models: 55 wins, 25 ties, 5 losses against AdamW, mean +0.32 %; AdamW with EMA +0.27 % [V]. [Elsewhere](https://arxiv.org/pdf/2608.18810) fixed Muon ranks 15th of 16 on an MLP [S]. Recurrent weights, audio: not found (three searches).
- [Blocks of 64 units](https://arxiv.org/html/2612.08388) failed 4.29 times per 1,000 steps in bf16 with Polar Express coefficients; finer precision cured it, and the classic quintic, the kind we use, never failed [V]. But `optim.py` checks only the gradient: one bad orthogonalisation would write NaN weights, every later step would be skipped, and the self-stop in `train.py` (`v[0] > 0.97 * start`) never fires on NaN [I].
- [Exact orthogonality matters little](https://arxiv.org/html/2606.04058): treating only the top half of directions costs "only a minor performance gap", the top quarter 10-20 % [V]. Five iterations suffice [I].
- [Shape](https://arxiv.org/html/2512.05620): update size should follow √(out/in) [V]: ×1.41 for 64→128 and 36→72, ×0.71 back; ours is 1 [I].
- Momentum: the record warms 0.85 → 0.95 over the first 10 % and returns over the last 7 % [V].
- Rate × decay × steps: theirs 4.1; ours 4.0 for the hour but 0.2 in a 1,000-step pilot [I].

Best rate when a run gets κ times longer at the same batch:

| Source | Rule |
|---|---|
| [AdamW, cosine](https://arxiv.org/html/2512.22382v1) | κ^−0.5, "almost perfectly" [V] |
| [Adam](https://arxiv.org/html/2409.19913v3), 50M / 125M weights | κ^−0.70 / κ^−0.65 [V] |
| Same, 350M-2.7B | κ^−0.32 to κ^−0.42 [V] |
| [Eleven optimizers](https://arxiv.org/html/2509.01440v1) | unchanged at 8× for most [V] |
| Muon's exponent | not found |

From 1,000 to 20,000 steps: ÷2.5, ÷4.5, ÷8 for 0.3, 0.5, 0.7 [I]. The eleven-optimizer study advises a higher β2 for longer runs [V]; ours is 0.98.

## 3. Short runs that predict long ones

- [Cheap proxies](https://ar5iv.labs.arxiv.org/html/2001.01233) kept Spearman 0.65-0.85 with full training; all samples with few epochs beat the reverse [V]. Shorten the run, never the variety of scenes [I].
- [Equal short runs, then the best few](https://arxiv.org/html/2404.04111v1), beat successive halving and curve extrapolation: mean rank 1.1 against 2.0, 2.8 and 4.0 (small networks) [V].
- [Rankings flip](https://arxiv.org/html/2509.02046v2) during decay and with slightly wrong rates [V].
- Range tests: no proof found that they pick the best rate for a fixed budget (one search).
- [Formal comparison](https://ar5iv.labs.arxiv.org/html/2103.03098): 29 pairs [V]; out of reach.

## 4. Larger network or more steps

- [Speech pre-training](https://arxiv.org/html/2409.16295) at fixed compute: best at twice the starting size; 5× and 16× lost [V].
- [Enhancement](https://arxiv.org/html/2406.04269v1): quality first grows linearly with log(operations); simulating more from the same sources (157 → ~900 h) made results worse [V]. Fixed-compute study: not found.
- Language models are best near [7.4 tokens per weight](https://arxiv.org/html/2512.05620) with Muon [V]; we would see 1,650 frames per weight. Size limits us, not steps [I].
- The trunk takes 67 of 150-220 ms: a fourth block slows steps by 10-15 % [I].

## 5. Calmer gradients

- [Hard examples](https://ar5iv.labs.arxiv.org/html/2307.06440) lose at a fixed budget: loss 2.73 and 2.61 against 2.42 (6 h); even with free selection 2.23 and 2.19 against 2.21 [V].
- [Several variants per example](https://ar5iv.labs.arxiv.org/html/2105.13343), same batch: 72.1 → 73.7 %, 77.3 → 78.6 % [V], on finite data. With endless scenes, independent pairs vary least; reuse voices only if mixing is the bottleneck [I].
- [Stratifying](https://arxiv.org/html/2605.21489) cut variance 1-2×; yet 32× less variance (with reuse) improved nothing at equal time in one task [V].
- [Loss balancing](https://ar5iv.labs.arxiv.org/html/2201.04122): nothing consistently beat fixed weights; PCGrad ~35× slower [V]. Uncertainty weighting or GradNorm in enhancement: not found.
- [Clipping at the 10th percentile](https://ar5iv.labs.arxiv.org/html/2007.14469) of past gradient norms (speech separation, LSTM): 8.3 → 10.4 dB against none; percentile clipping beat earlier fixed limits by 0.1-0.8 dB [V].
- [4.4 s clips](https://ar5iv.labs.arxiv.org/html/2304.07142) equalled full length (14.0 dB) in 59 instead of 85 min per epoch [V].

## 6. Starts without gradients

- [Random recurrent features, least-squares output](https://arxiv.org/html/2410.23467v2): 5 s against 378 s for an LSTM, better one day ahead (2.24 / 2.53 °C), far behind the best trained network at one week (4.62 / 2.60 °C) [V]. As a start for training: not found.
- A start that saves 200 steps is 20 % of a pilot, 1 % of the hour: pilots overrate starts [I].

## Decisions for us

| # | Decision | Expected gain | Cost, risk | 3-minute test |
|---|---|---|---|---|
| 1 | **A rate belongs to a run length**: tune at 1,000 steps, divide by the measured factor (default 4.5), keep rate × decay × steps = 4 | avoids a rate wrong by 2.5-8×; 2.6× too high cost ≤ 0.027 loss at 7B [V] | Muon's exponent unknown | rate rung below |
| 2 | **Choose averaging afterwards**: two power averages (γ 16.97, 6.94), 100 snapshots | wrong decay costs 10 % instead of ≤ 72 % [V] | 120 MB; choose on half the scenes, judge on the rest | free on every pilot |
| 3 | **Muon against AdamW, own rates each** | 42 % fewer steps (Adam undertuned); +0.32 % on small MLPs [V] | – | paired |
| 4 | **Four blocks**, if the plug-in's CPU allows | optimum 2× size in speech pre-training [V] | slower steps, a third more trunk work | equal time; a tie favours four, long budgets favour size [I] |
| 5 | **Guard**: skip and count orthogonalised matrices with non-finite entries or entries above 1.5 [V] | saves the hour | two lines; stop on a NaN check too | unit test |
| 6 | β2 0.98 → 0.997; percentile clipping | 1.6 % fewer steps; 0.1-0.8 dB [V] | ring buffer | one pair, for safety |
| 7 | **Last sixth**: 32 s scenes leave two scenes per step, while speedruns grow the batch; the check has only 10 s scenes and cannot see the benefit. Add 40 s scenes | not found | little | 2 × 32 s against 4 × 16 s |
| 8 | Stratify ratio, voice and noise kind per batch (`scenes.py` not read: it may already) | variance 1-2× [V], perhaps inaudible | few lines | gradient variance at fixed weights |
| 9 | Two momenta, shape factor, momentum warm-up, bundled | ~2 % [V] | 3 % time | one pair, later |

Not now: hard examples, gradient balancing, sphere, SOAP, curve extrapolation, least-squares start.

### Pilot protocol [I]

| Rung | Runs × steps | Seeds | Minutes at 180 ms |
|---|---|---|---|
| Noise | baseline (0.045) 3 × 1,000, 1 × 1,200 | 1, 2, 3; 1 | 13 |
| Rate | 0.02, 0.09 × 1,000; 0.045, 0.09, 0.18 × 250 | 1 | 8 |
| Arms | AdamW × 2 rates, four blocks (890 steps), #6, #7 | 1 | 15 |
| Confirm | two best arms × 1,000 | 2, 3 | 12 |
| Rehearsal | winner × 3,000, rate ÷ 1.7 | 1 | 9 |

- Rates are Muon's; AdamW's stays at a tenth. 0.045 is the speedrun's 0.025 scaled by κ^−0.5; the same rule gives 0.01 for the hour, half of today's 0.02. This corrects section 10 of `NEURAL_DESIGN.md`: a rate that wins 2.4-minute runs must not go into the hour unchanged.
- Steps, not the clock, drive the schedule. Every run completes its decay; judge once, at the end, on averaged weights.
- Same seed = same initial weights and scenes. Arms that change scenes lose the pairing: three seeds.
- σ_d = spread of paired differences, pooled over arms. One seed may only reject: worse than −σ_d (before it is known, 1.4 σ of the noise rung).
- **Real**: three seeds, same sign, mean ≥ 2.5 σ_d/√3 (about eight arms; the speedrun asks 3.1), worth ≥ 3 % of training time by the 1,200-step run. Ties: cheaper arm, except size.
- Only 12 minutes: the rate rung and one AdamW run.
- Every pilot is a training: the owner's go first.
