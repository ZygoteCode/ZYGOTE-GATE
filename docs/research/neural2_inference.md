# How large may the network be, and how to run it faster (2026-12-23)

**[V]** read on the primary page (through an extraction tool; the DAFx papers as text) or in our source and compiled object; **[S]** search snippet only; **[I]** inference, arithmetic. Nothing was timed: our cycle counts are static estimates.

## 1. Cost of a GMAC/s

256-bit throughput per core [V] https://uops.info ; MAC/cycle [I]:

| Core | FMA per cycle, latency | float32 | int8 AVX2 / VNNI |
|---|---|---|---|
| Skylake-Tiger Lake | 2, 4 | 16 | 32 / – |
| Alder Lake P | 2, 4 | 16 | 32 / 64 |
| Alder Lake E | 1, 6 | 8 | 8 / 16 |
| Zen 2 | 2, 5 | 16 | **16** / – |
| Zen 3-4 | 2, 4 | 16 | 32 / not found |
| Zen 5 | 2, 4 | 16 | 32 / 64 |

Share of peak:
- BLASFEO: close to peak up to size 256 on Haswell, given at least 10 accumulators [V] https://ar5iv.labs.arxiv.org/html/1704.02457
- Dense layers 55-94 %, LSTM 60-70 % on a Skylake server [V] https://ar5iv.labs.arxiv.org/html/1906.06440
- LIBXSMM: competitive only for very small problems [V] https://github.com/flame/blis/blob/master/docs/PerformanceSmall.md . XNNPACK, ggml per core: not found
- Whole engine, amp model, 0.74 GMAC/s: 2.8 % of a Ryzen 7 5700U [V] https://docs.rs/crate/NeuralAmpModeler-rs/0.1.0/source/docs/benchmarks.md = 27 GMAC/s, 39 % of peak at 4.3 GHz [I].

Percent of one core, clocks assumed [I]:

| GMAC/s | 3 GHz, 80 % of peak | 3 GHz, 39 % | 4.5 GHz, 80 % | E-core 3.5 GHz, 80 % |
|---|---|---|---|---|
| 1 | 2.6 | 5.4 | 1.7 | 4.5 |
| 3 | 7.8 | 16 | 5.2 | 13 |
| 10 | 26 | 54 | 17 | 45 |

## 2. Cheaper arithmetic

| Technique | Speed | Quality | For us [I] |
|---|---|---|---|
| int8 | LPCNet 2.5x on an i7-10810U, including sparsity and cheaper sampling [V] https://ar5iv.labs.arxiv.org/html/2202.11169 | trained for it: -0.19 dB SI-SDR, listeners indifferent [V] https://ar5iv.labs.arxiv.org/html/2005.11138 ; untrained: not found | products: VNNI 2.6x, AVX2 1.6x, Zen 2 nothing |
| Half precision | +75-80 % streams on server chips with FP16; none on Ice Lake [V, a vendor's blog] | "doesn't degrade" (vendor) | storage only |
| Pruning | whole channels 2.45x; 7.25x (i7-10610U); scattered zeros: none [V] https://ar5iv.labs.arxiv.org/html/2110.04378 | DNSMOS -0.01; -0.20, after fine-tuning (-1.6 without) | choose the size before training |
| Selective GRU, half updated | GRU MACs -33 %, counted, not timed [V] https://arxiv.org/html/2408.12425v2 | PESQ within 0.03 | our recurrences are already cheap |

Low rank: not found at this size; a 64x128 matrix gains only below rank 43 [I].

## 3. Skipping work

| Method [V] | Saved | Lost |
|---|---|---|
| Skip-RNN in DPCRN https://ar5iv.labs.arxiv.org/html/2207.11108 | MACs -33 % | PESQ -0.04 / -0.09 |
| Same, guided by voice detection | recurrent load 28 % in pure noise | no SDR with ideal labels |
| Early exit https://arxiv.org/html/2609.29867v1 | 30 % at best PESQ | 1 dB SI-SDR; smaller static nets equal it, except in pauses |
| DeepFilterNet https://ar5iv.labs.arxiv.org/html/2305.08227 | decoders off below -10 dB local SNR, one off above 20 dB | not stated |

Skipping lowers the average, not the worst case, so it does not raise the size limit [I]. We already sleep in digital silence [V]; next, half step rate while all gates are closed, if trained so [I].

## 4. Behaviour in a host

- **Isolated timings mislead.** On an M3 an RTNeural model took 21 % of a 128-sample deadline alone, but p99 158.5 % with 355 dropouts in a real callback, still without other plug-ins [V] https://dafx26.mit.edu/assets/papers/DAFx26_paper_16.pdf
- **Spread the work.** Bencina: judge the worst case, amortise over many samples [V] https://hn.jakechampion.name/reader/http://www.rossbencina.com/code/real-time-audio-programming-101-time-waits-for-nothing . Battenberg and Avizienis: time-distributed work fits hosts better and varied under 5 % between frames; threads were easier, cheaper and more reliable [V] https://cnmat.berkeley.edu/sites/default/files/main.pdf
- **Threads** add at least one buffer of latency and output zeros when late: 44,324 underruns with 16 instances, none with a faster backend [V, DAFx26]. JUCE forum: background thread plus declared latency [S].
- **Denormals** are already flushed [V]; a helper thread needs its own setting [I].

## 5. Published loads

| System [V] | Size | MAC/s | Load | GMAC/s reached [I] |
|---|---|---|---|---|
| RNNoise https://jmvalin.ca/demo/rnnoise/ | 85 kB int8 | – | 1/60 of real time, x86, not vectorised | – |
| PercepNet https://ar5iv.labs.arxiv.org/html/2008.04259 | 8M int8 | 0.8G | 5.2 %, i7-8565U | 15 |
| DeepFilterNet2 https://ar5iv.labs.arxiv.org/html/2205.05474 | 2.3M | 0.36G | 4 %, i5-8250U | 9 |
| GTCRN https://arxiv.org/html/2509.21867 | 24K | 0.04G | 6.0 %, Xeon 6248R | 0.7 |
| FastEnhancer-B same | 92K | 0.26G | 2.2 % | 12 |
| FastEnhancer-L same | 1.1M | 11G | 31 % | 35 |

MACs do not predict time: GTCRN has 6.5 times fewer than FastEnhancer-B and takes 2.7 times longer. Commercial plug-ins: not found.

## 6. Our engine

1. **`combine32Avx`**: one token at a time, 4 accumulators, mul and add separate. The compiled loop also spends a compare, two branches and two shuffles per input [V]. Best case per 32 MACs: 4.5 cycles on Skylake-Tiger Lake, 3.7 on Alder Lake P, 3 on Zen 2-4 [I]. Each token rereads a 32 KB matrix, the whole L1 of Skylake and Zen 2-4 [I].
   **Merely enabling FMA here would be slower on AMD and Alder Lake P**: four chains wait for its latency, 4 cycles, 5 on Zen 2 [I].
2. **`dotRowsAvx`** (LIVE filter, while any gate is not fully open): accumulators go through memory at every step [V], about 600 cycles per sample and channel [I]. Stereo needs 98 MMAC/s at 48 kHz, 393 at 96, 1573 at 192, twice the network (767) [I].
3. **Burst**: the whole step runs in one callback [V]: about 195 µs at 3 GHz, 29 % of a 32-sample block [I]. STUDIO adds its line network there [V].
4. SSE2 or scalar [V]: cells, unit power, FFT split, one-number exponentials: about 170k cycles per step [I].

LIVE today, 48 kHz stereo, 3 GHz [I]: products 3.7 % + filter 1.9 % + rest 1.1 % = 6.6 %.

## Decisions for us

**Largest networks** (128 channels, 256 inner, 72 across; within the engine's limits). Per block: 36x128x(256 + 128 + 2x256) + 2x128x36x72 = 4.79M MACs; 187.5 steps/s [I]:

| | LIVE, 3 blocks | STUDIO, 6 blocks |
|---|---|---|
| MACs per step | 14.4M | 28.8M |
| GMAC/s (today 0.77) | 2.70 = 3.5x | 5.39 = 7x |
| Block weights | 361k, 1.4 MB | 723k, 2.8 MB |
| 3 GHz, 13 MAC/cycle | 6.9 % | 13.8 % |
| 3 GHz, 39 % of peak | 14.5 % | 29 % |
| E-core 3.5 GHz | 12 % | 24 % |
| SSE2 only, 3 GHz | 26 % | 53 % |
| Burst in a 64-sample block, not spread | 28 % | 55 % |

Add 1-2 % for filter, FFT and cells. Rule: at most 10 % (LIVE) and 20 % (STUDIO) of a 3 GHz core (see section 4). **If the kernel reaches only 39 % of peak, both sizes fall by a third.** One 6-block trunk with LIVE heads after block 3 serves both, and lets the 4.7 % of PCs without AVX2 [V] https://store.steampowered.com/hwsurvey run STUDIO with 3.

Without improvements 1 and 3, stay near 7M MACs per step (1.7x): 25 % of a 64-sample block at 3 GHz.

**Improvements, in order** (factors [I], to be timed):

1. **Kernel of 6 tokens x 16 outputs**, 12 accumulators, panel loop outside, FMA: products 1.6-2x (Zen 5: 1.1x). 36 and 72 divide by 6, widths by 16: no remainders. Without FMA it stays bit-identical: 1.6-1.8x on Zen 2-4, 1.1-1.4x on Intel. **FMA breaks our "same bits on every CPU" rule: owner's decision.**
2. **Filter**: six output samples x two filters at once, bit-identical: 4-7x on that part. Quick version, two register accumulators: 2.3x.
3. **Spread the step** in 8 slices of 32 samples on the audio thread, answer always 256 samples later: same average, worst block 4x lower at 64 samples, 8x at 32. LIVE keeps zero audio latency, with thresholds 5.3 ms older: train with that delay. STUDIO: 256 samples more latency or less look-ahead.
4. **AVX2 for the rest**: 2.5x on it. With 1 and 2: LIVE 6.6 % to 2.6 %.
5. **Weights stored as FP16**: half the cache traffic, 1.0-1.1x.
6. **AVX-512**: up to 2x on desktop Zen 5, about 1x on Zen 4 (256-bit data paths [S]); 24.6 % of PCs [V].
7. **int8**: last, only with VNNI, only trained for it.

Accept a size only on p99 callback times in a real host at 32-128 samples.
