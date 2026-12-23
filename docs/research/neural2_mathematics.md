# Mathematics for a better neural gate (2026-12-23)

**[V]** read on the primary page or its PDF. **[S]** search snippet only. **[I]** my derivation, inference or calculation ("calc.": toy models, no recordings). Extends `NEURAL_DESIGN.md`.

$\xi=S/N$, $\ell=\ln\xi$, $W=\sigma(\ell)$. $K$ = bandwidth × hop: independent coefficients per 2.7 ms hop (0.16 at 50 Hz, 0.5 at 1.1 kHz, 57 in all 32 bands).

## Corrections to the design

1. **The LIVE losses contradict each other** [I, calc.]. The logistic loss drives the amplitude gain to $\sigma(\ell+0.35)$; the compressed loss is smallest at $\sigma(\ell+0.35)^{0.52}$. At $\xi=-10$ dB: −18.1 against −9.5 dB. STUDIO's loss, deep filter ignored, wants exponent 0.58. $S/(S+N)$ is the best amplitude gain only for complex squared error; to restore the voice's level it must be the *power* gain.
2. **Prior art.** A network steering 27 band expanders was published in 2023: median 75/100 from 18 listeners, equal to an 83.6 M-weight network, on mostly stationary noise [V] [Steinmetz](https://ar5iv.labs.arxiv.org/html/2310.11364). "Neural gate: not found" and part of "[originale]" in section 1 must go.
3. **Look-ahead delays the audio, yet the filter stays minimum phase**: see 5.

## 1. Quickest detection

With mean time $\gamma$ between false alarms, asymptotically $E[\text{delay}]\ge\ln\gamma/D(f_1\|f_0)$; CUSUM, $u\leftarrow\max(0,u+\lambda)$, attains it [V] [tutorial](https://ar5iv.labs.arxiv.org/html/2210.05181). For hidden Markov models: $|\ln\alpha|/(D+c)$, $\alpha$ the false alarm probability, $c$ the prior's decay rate [V] [Fuh](https://ar5iv.labs.arxiv.org/html/1607.00624). For Gaussian spectra, with $\rho$ = power over noise [I]:

$$\lambda=K[\rho W-\ln(1+\xi)],\qquad D=K[\xi-\ln(1+\xi)]$$

Mean delay in ms, one false opening per minute (calc.; the method reproduces a [published table](https://ar5iv.labs.arxiv.org/html/1307.7126) [V] within 2 %):

|Voice|SNR|CUSUM|Smoothed power|Smoothed dB|Single hop|
|---|---|---|---|---|---|
|One band, 1.1 kHz|0 dB|115|119|267|686|
||5 dB|28|29|49|59|
||10 dB|10|10|13|12|
|Ten such bands pooled|0 dB|16|17|19|62|
||5 dB|4.5|4.7|4.9|5.1|

- Pooling bands matters more than the detector.
- A memoryless threshold needs $\gamma^{1/(1+\xi)}$ hops ($K=1$): poor below 5 dB, fine above 10.
- Our front end averages power over 11 ms first: there, smoothing dB costs only 12–24 %.
- Designing for 5 dB costs 38–51 % more delay at 0 dB, 3 % at 10 dB.
- Unknown voiced bands: pool with $\sum\ln(1-p_0+p_0e^{\cdot})$. Ten of 100 sensors affected: delay 6.7, against 9.6 (sum) and 12.6 (maximum) [V] [Xie](https://ar5iv.labs.arxiv.org/html/1207.2386).

## 2. Two-state cell

$$p_t=\ln\frac{a+(1-b)e^{p_{t-1}}}{1-a+b\,e^{p_{t-1}}}+\lambda_t,\qquad a=P(\text{off}\to\text{on}),\ b=P(\text{on}\to\text{off})$$

[V] [Tashev, after Sohn 1999](https://microsoft.com/en-us/research/wp-content/uploads/2017/04/Tashev-Mirsamadi_DNN-based-Causal-VAD.pdf). Its gradient, $(1-a-b)e^{p}/[(a+(1-b)e^{p})(1-a+be^{p})]$, stays below 1 [I]. It adds evidence between soft stops at $\operatorname{logit}a$ and $-\operatorname{logit}b$; $a,b\to0$ gives CUSUM. Neuroscience knows it as the normative accumulator [V] (PubMed, [DOI](https://doi.org/10.7554/eLife.08825)).

**It does not generalise the ballistic cell** [I]. Near zero it equals the case $\kappa=0$, but $h$ stays between its inputs: weak evidence never adds up. Ballistic cells track levels; this one counts evidence. Logistic loss for presence (calc., model-matched, so an upper bound): tuned ballistic on dB 0.378, ballistic on $\lambda$ 0.280, two-state 0.256 (0 dB); 0.211, 0.157, 0.120 (5 dB).

Measured:
- One causal layer with fixed transitions after four Li-GRU layers: phone errors 14.83 → 14.36 % for 0.2 M weights; a fifth Li-GRU layer: 13.99 % for 1.5 M [V] [Bittar](https://arxiv.org/pdf/2207.10486).
- Speech detection, offline Viterbi: 19.6 → 16.6 % frame errors [V] [Ryant](https://www.ldc.upenn.edu/sites/www.ldc.upenn.edu/files/interspeech2013-speech-activity-detection-youtube.pdf).
- Sound events, F1: raw 60.1, Markov 71.0, semi-Markov 71.9, simple median and gap rules 71.2 [V] [Hayashi](https://merl.com/publications/docs/TR2017-150.pdf).
- Transitions supplied by the network, speech recognition: 14.9 % word errors, against 14.0 % for fixed ones [V] [Mann](https://ar5iv.labs.arxiv.org/html/2310.02724). For voice activity: not found.

## 3. One estimate, all gain rules

|Rule|Gain||
|---|---|---|
|Wiener; residual noise weighted $\mu$|$\sigma(\ell)$; $\sigma(\ell-\ln\mu)$|[I]|
|Log-spectral cost, only $\xi$ known|$\sigma(\ell)^{1/2}$|[I]|
|$\beta$-order, only $\xi$ known|$\sqrt W\left[\frac{\Gamma(1+\beta/2)^2}{\Gamma(1+\beta)}\,{}_2F_1(-\tfrac\beta2,-\tfrac\beta2;1;W)\right]^{1/\beta}$|[I]|
|Log-spectral amplitude, $\gamma_p$ = instantaneous power over noise|$W\exp(\tfrac12E_1(W\gamma_p))$|[V]|
|Constrained Wiener|$\sigma(\ell/2)$|[V]|
|OM-LSA|$G_1^{P}G_{\min}^{1-P}$|[S]|

For voice-loss weights from 0.5 to 8, $\sigma(\ell+c)^\eta$ stays close to the minimum cost (section 6): $\eta$ and $c$ can be knobs.

The same trained network through different rules [V] ([results](https://raw.githubusercontent.com/anicolson/DeepXi/master/README.md), [code](https://raw.githubusercontent.com/anicolson/DeepXi/master/deepxi/gain.py)):

||Wiener|Square root|Constrained|Log-spectral|Binary|
|---|---|---|---|---|---|
|PESQ|1.69|1.79|1.83|1.85|1.30|
|COVL|2.12|2.41|2.44|2.46|1.26|

With ideal masks the best PESQ exponent was 0.53 in five of six conditions, with noise overweighted by 5–15 dB [V] [arXiv](https://arxiv.org/pdf/1809.07384).

Listening (P.835, 32 listeners): statistical estimators, log-spectral among them, were best overall; the Wiener-type method had the least speech distortion but high residual noise [V] ([copy](https://www.slideshare.net/slideshow/subjective-comparison-ofspeechenhancementalgori-1/250837715)). Its book code uses the *square root* [V] ([mirror](https://raw.githubusercontent.com/lyapple2008/SpeechEnhancement/master/Book_SpeechEnhancement_MATLAB/statistical_based/wiener_as.m)).

## 4. Steady residual noise

- A gate expands noise: line levels spread 5.6 dB before it, 17.8 after; 11.7 with the square root, 7.3 with a −15 dB floor (calc.).
- Cepstral smoothing of $\ln G$ (slow for fine structure, none for envelope): preferred overall 75 to 7 % in babble, 50 to 22 % in pink noise; 12 non-experts, against a classical rule [V] [Breithaupt](https://www.inf.uni-hamburg.de/en/inst/ab/sp/publications/paper-in-journals-pdf/2007-breithaupt-gerkmann-martin-ieee-signal-process-lett.pdf).
- Training towards noise at −20 dB instead of silence: preferred 70 to 22 % over MSE; 10 listeners [V] [Li](https://arxiv.org/pdf/1912.03679).
- Validation metric: improved log-kurtosis ratio, correlation 0.95 and 0.71 with two listening tests [V] [Torcoli](https://arxiv.org/pdf/2105.13079).
- Limits on the change of gain: no listening test found.

## 5. Filters without delay

Causal error is $\frac1{snr}\int\ln(1+snr\,S)$, non-causal $\int\frac{S}{1+snr\,S}$ [V] [Yovits–Jackson](https://ar5iv.labs.arxiv.org/html/cs/0412108). For whitened noise the optimal zero-latency filter follows from the odds alone [I]:

$$H_0(z)=1-\exp\Big(-\sum_{n\ge0}\hat s_nz^{-n}\Big),\quad \hat s=\text{cepstrum of }\ln(1+e^{\ell}),\quad \frac{\text{error}}{\text{noise}}=1-e^{-\hat s_0}$$

Waveform error against the noise, vowel at 10 dB SNR (calc.): non-causal −3.0 dB; optimum at 0 ms −1.3; optimum at 2.7 ms −3.0; **our minimum-phase filter +3.4 at every look-ahead**. Its phase shift harms the waveform more than the noise did. $H_0$ leaks noise (−11 dB where there is no voice): at 0 ms keep minimum phase, judged on magnitudes. From 2.7 ms on, latency should buy phase. Prior art: delay–error curves for microphone arrays [V] [Corey](https://arxiv.org/pdf/1808.00082).

- **Fades:** interpolating in dB splatters 7–11 dB more than our linear crossfade when a gate opens (calc.). Keep ours. Line-spectral against lattice interpolation: not found.
- **Recursive filters:** state correction cancels switching transients [S] [Välimäki](https://acnpsearch.tweb-dev.unibo.it/singlejournalindex/46560405); state-variable filters stay stable under modulation [S] [Wishnick](https://dafx.de/paper-archive/details/yfd4LbdXr2Cywsqxfby8ug).
- **Warped all-pass, 31 taps, 16 kHz:** 115 samples of delay at 0 Hz, 8.4 at 8 kHz [V] [patent](https://patents.google.com/patent/US7277554B2/en).
- **35 network-driven biquads:** PESQ 2.14, SI-SDR 13.7, against 2.12 and 14.6 for DeepFilterNet3 retrained on the same data; no listening test [V] [Rota](https://arxiv.org/html/2603.02794v1). No reason to leave FIR.

## 6. Probabilistic outputs

- Weighting voice by $w$ moves the logistic optimum by $\ln w$ [I]: our odds are calibrated after subtracting 0.35.
- Choosing the gain by expected cost under a predicted distribution (1–12 dB uncertainty) saves 1–2 % over $\sigma(\bar\ell+c)^\eta$ with the mean log ratio $\bar\ell$, 3–6 % with the logistic estimate (calc.). Not worth a histogram head.
- A network with a variance output reached PESQ 2.62, a plain one trained on SI-SDR 2.63; changing only the former's gain rule gave 2.69 at equal SI-SDR [V] [Fang](https://ar5iv.labs.arxiv.org/html/2305.08744). At average power that rule is $(W+\sqrt W)/2$ [I]: towards the square root again.

## 7. Learned Bayesian filters

- Unrolled NMF against LSTM, 2.5 M weights each: 12.2 against 13.3 dB SDR; with a tenth of the data 12.0 against 11.3 [V] [Wisdom](https://ar5iv.labs.arxiv.org/html/1709.07124).
- Factorised Kalman cell against GRU of similar size: log-likelihood 6.18 against 6.05 [V] [Becker](https://ar5iv.labs.arxiv.org/html/1905.07357).
- Echo canceller with learned Kalman gain: 5.3 k weights, PESQ 2.77; a 28 k rival 1.78 [V] [Yang](https://ar5iv.labs.arxiv.org/html/2207.11388).

Structure pays when weights or data are scarce [I]. In a noise-tracking toy a Kalman-variance cell only matched a fixed rate (2.41, 2.44 dB) and lost with 3 % wrong presence flags (3.79, 3.47).

## Layers to try

Pilots: 3 minutes each, same seed, against the current design.

**1. Power gate.** $G=\sigma(\ell+c)^{\eta_k}$ in band $k$, $\eta_k$ starting at ½.
- *Weights, cost:* 32; one multiplication per gate.
- *Why, evidence:* ends the conflict between the losses; section 3.
- *New:* the rule is old; a learned exponent reconciling both losses: not found.
- *Risk:* more noise under the voice; pauses need layer 3 or 5.
- *Pilot:* $\eta=1$, ½, learned; both LIVE losses must fall together. Beforehand, compare their gradients on the odds.

**2. Phase bought with latency.** With $c_n$ the cepstrum of $\ln G$ and $d\le256$ samples of latency:

$$\ln H=c_0+\sum_{n\ge1}c_n\big[(1+\beta_n)z^{-n}+(1-\beta_n)z^{n}\big],\qquad \beta_n=\min(1,(n/d)^2)$$

- *Weights, cost:* 0; the same three FFTs. Delay by $d$, fade in the first 16 taps.
- *Why, evidence:* $|H|=G$ before truncation, and open gates still give an exact impulse. At 2.7 ms, smooth gates: waveform error 0.1 dB above the non-causal limit instead of 6.5 (random gates: 4.2 instead of 10); response error 1.4 dB rms instead of 0.3 (calc.).
- *New:* for neural gates, not found.
- *Pilot:* compare the filters without training; then a phase-aware loss from 2.7 ms on.
- *Risk:* audible benefit unproven; surest for parallel mixing.

**3. Evidence cell.** The network gives $x$, the expected log ratio; $a_k,b_k$ are learned constants; $\rho$ clipped at 100:

$$\lambda=K_k[\rho\,\sigma(x)-\ln(1+e^{x})],\quad p_t\text{ as in 2},\quad \ln G=\sigma(p)\ln G_1+(1-\sigma(p))\ln G_{\min}$$

with $G_1$ from layer 1.
- *Weights, cost:* 160, replacing 512 (release outputs, `fall`); about ten elementary functions per gate and hop.
- *Why, evidence:* certainty grows with time, which a ratio cannot; pauses settle on a steady floor; section 2.
- *New:* as gate ballistics, not found.
- *Pilot:* onset delay at one false opening per minute, level spread in pauses. Then $a,b$ from the network (+128).
- *Risk:* on single STUDIO lines rare false openings become blips (calc.); use it on bands.

**4. Shared voice state.** $\Lambda=\sum_k\ln(1-p_0+p_0e^{\lambda_k})$ drives one more two-state cell; its probability $P$ sets $a_k=a_k^{0}+P(a_k^{1}-a_k^{0})$, likewise $b_k$.
- *Weights, cost:* 68 more; negligible.
- *Why, evidence:* pools bands every hop, before the trunk. Loss 19–24 % below separate cells, onsets 9–17 % sooner (calc.); the trunk already pools, so expect less.
- *New:* as a layer, not found.
- *Pilot:* layer 3 with and without it.

**5. Train at the chosen floor.** Target $S+10^{-R/20}N$, $R$ random in 6–40 dB per scene, also as the filter's floor.
- *Weights, cost:* 0.
- *Evidence:* 70 to 22 % preference (section 4).
- *New:* tying it to the Range knob: not found.
- *Pilot:* log-kurtosis ratio in pauses at three Ranges.

**6. Learned cepstral rates (STUDIO).** $q$ = DCT of $\ln G$ over the lines; $h_j\leftarrow h_j+\sigma(g_j+\kappa_je_j)e_j$, $e_j=q_j-h_j$; inverse DCT. 32 groups of $j$.
- *Weights, cost:* 64; two DCTs per frame.
- *Evidence:* section 4; the network may already do it.
- *New:* only the learned rates.
- *Pilot:* log-kurtosis ratio at equal voice loss.

**Rejected by calculation:** $H_0$ as the 0 ms filter, Kalman-variance cell, $|e|$ term in the ballistic cell, histogram head, fades in dB.
