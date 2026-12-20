# Analog Circuit Engineering of Classic Gates, Downward Expanders and Peak Limiters (engineering reference for ZYGOTE GATE)

Compiled 2026-12-20. The scope is how classic analog gates, expanders and limiters work at circuit level, and how they measurably behave, as **engineering references for an original digital design**. Nothing here is meant to be cloned.

**Claim labels**
- [ESTABLISHED]: textbook circuit theory or mathematics. Derivations are shown where they matter so they can be checked.
- [VENDOR DOC]: manufacturer documentation. "Emulation" marks documentation from a plug-in vendor describing hardware; "reissue" marks a manufacturer's modern re-creation.
- [PATENT], [PAPER: ...], [THIRD-PARTY ANALYSIS], [LORE]: as named.
- [HYPOTHESIS]: my own inference or calculation, which needs validation.
- "via search snippet": a claim seen only in a search-engine summary. The page itself was not opened, so treat it as weaker evidence.

The text is paraphrased throughout. Numbers, equations and control names are given as printed in the sources.

---

## 1. Drawmer DS201 dual gate: documented controls and behaviour

### Takeaway
The DS201 manual describes a feedforward VCA gate:
- a key-filtered side chain (high-pass 25 Hz–4 kHz, low-pass 250 Hz–35 kHz);
- a threshold driving an attack / hold / decay envelope generator that controls a VCA;
- range 0–90 dB, external key, key listen, gate/duck switching, stereo link, and a three-state status display.

The manual says nothing about hysteresis, detector law (peak, average or RMS) or circuit details. No public schematic or service manual was found.

### Cited Findings
- [VENDOR DOC] Control ranges as printed:
  - LF key filter 25 Hz–4 kHz, which strongly attenuates below the cut-off.
  - HF key filter 250 Hz–35 kHz.
  - Threshold "-50dBFs – infinate" (sic; this is an analog unit).
  - Attack 10 µs–1 s.
  - Hold 2 ms–2 s: how long the gate stays open after the signal falls below threshold.
  - Decay 2 ms–4 s: described as the *rate* of closing once hold has expired.
  - Range 0–90 dB.
  - Source: [Drawmer DS201 Operator's Manual (©2008)](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [VENDOR DOC] The manual justifies the fastest attack setting as preventing the gate from clipping the leading edge of very fast transients. — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [VENDOR DOC] Side-chain and output switching — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf):
  - The key filters affect only the side chain, not the output.
  - The Key Listen position sends the filtered key to the output; the manual notes the unit can also serve as a plain filter this way.
  - Ext/Int selects an external key input.
  - Gate/Duck turns the gate into a ducker, suggested for voice-over and for click/pop removal.
  - Stereo Link makes channel 1 the master trigger for both envelopes. Range stays active on each channel when linked.
- [VENDOR DOC] The "traffic light" display shows three states: Gate Closed / Hold Time / Gate Open. — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [VENDOR DOC] Block diagram (the page is titled "202 Block Diagram", apparently reused from a sibling model) — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf):
  - Audio path: input stage → VCA → Range control → Bypass / Normal / Key Listen switch → output stage.
  - Side chain: key source (INT/EXT) → key filter (LF/HF) → threshold → Attack/Hold/Decay → "gate circuit" (Gate/Duck switch and LEDs) → VCA control signal.
  - The stereo link taps the envelope-generator output.
- [VENDOR DOC] Specifications:
  - Maximum input and output +17 dB.
  - Bandwidth 23 Hz–31 kHz (−1 dB).
  - Distortion < 0.025% at 0 dB input (100 Hz, 1 kHz and 10 kHz).
  - Noise at unity gain with the gate open: −90 dB wideband on an average-reading meter, −88 dB RMS.
  - Source: [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [VENDOR DOC] Settings printed in the manual's application diagrams (LF filter / HF filter / attack / hold / decay) — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf):

  | Application | LF | HF | Attack | Hold | Decay |
  |---|---|---|---|---|---|
  | Kick | 35 Hz | 250 Hz | 0.1 ms | 50 ms | 50 ms |
  | Snare | 1 kHz | 2 kHz | 0.1 ms | 50 ms | 50 ms |
  | Bass keyed from kick | 35 Hz | 250 Hz | 0.1 ms | 0.2 s | 0.2 s |
  | Ducking music from voice | 25 Hz | 30 kHz | — | — | — |

- [LORE] Practitioner tip attributed to David Mellor: hold around 50 ms, or the shortest value that avoids "jitter"; attack and decay matter more. — via search snippet from [SOS DS201 tips](https://www.soundonsound.com/techniques/drawmer-ds201-dual-gate-tips) / [Audio Masterclass](https://www.audiomasterclass.com/blog/hands-on-drawmer-ds-201-dual-gate-part-2) (not opened)
- [THIRD-PARTY ANALYSIS] Sound On Sound uses the DS201 as its example of a good gate's typical control set. — [SOS, P. White, "Advanced Gating Techniques: Part 1" (Apr 2001)](https://www.soundonsound.com/techniques/advanced-gating-techniques-part-1)

### Inferences
- [HYPOTHESIS] **Envelope state machine.** The three display states imply a comparator-triggered open → hold → close state machine (the same structure THAT DN100 implements; see §5).
  - "Decay" is called a rate, but the manual does not say whether it is a time constant, a time-to-floor or a dB/s slope.
  - The DS201 ranges therefore cannot be compared numerically with SSL or dbx figures.
- [HYPOTHESIS] **Why 10 µs attack exists.** An analog gate cannot open before its detector crosses threshold. Near-instant attack is the only way it can avoid clipping onsets.
  - A digital gate with lookahead can use a millisecond-range, click-free ramp and still be fully open at the onset.
- [HYPOTHESIS] **Frequency-conscious gating.** The very wide key-filter ranges (HPF up to 4 kHz, LPF down to 250 Hz) show the principle of discriminating by spectral band as well as broadband level.
  - For vocals this helps reject rumble and HVAC noise.
  - It must not exclude the weak high-frequency fricatives that belong to the voice.
- **Cloning flag:** the exact set of ranges (10 µs–1 s / 2 ms–2 s / 2 ms–4 s / 0–90 dB), the three-LED "traffic light" display and the Key Listen/Duck panel together are Drawmer's product identity. ZYGOTE GATE should derive its own ranges and its own state visualisation.

### Gaps
- No hysteresis figure or statement; no detector law; no definition of attack time (to what fraction of the range).
- No public schematic or service manual located.
- From the block diagram alone, it is unclear whether depth is set by limiting the VCA control voltage or by a dry-signal floor.

---

## 2. Valley People Dyna-mite (one channel combining gate, expander and limiter)

### Takeaway
The original hardware manual was not found. The only usable documentation is Softube's manual for its emulation, which describes the hardware as follows:
- One detector and one VCA per channel.
- A mode switch (EXP / OUT / LIMIT) crossed with a detector-type switch (GATE / PEAK / AVG). Together they set the ratio and the attack.
- A detector-source switch: internal, DS-FM (high-frequency-boosted detector, used for de-essing) or external key.
- Release specified as **time per 20 dB**, which implies a constant-rate (dB/s) release.

### Cited Findings
- [VENDOR DOC — emulation] The unit is described as gate, expander, peak limiter and "RMS limiter" in one box. The same document calls the AVG detector "linear integration detection" and says PEAK uses a log-of-absolute-value method, so the RMS-versus-average question is unresolved within the source. — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite)
- [VENDOR DOC — emulation] Switches — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite):
  - Mode: EXP / OUT / LIMIT.
  - Detector Source: INT / DS-FM (an HF-boosting detector filter) / EXT (side-chain).
  - Detector Type: GATE / PEAK / AVG. This switch sets both ratio and attack.
- [VENDOR DOC — emulation] Attack: about 50 µs for GATE and PEAK; about 1–15 ms for AVG, described as slower and more complex. — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite)
- [VENDOR DOC — emulation] Ratios by mode — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite):

  | Mode + detector | Ratio | Described as |
  |---|---|---|
  | LIMIT + PEAK or AVG | ∞:1 | limiting |
  | LIMIT + GATE | 1:−20 | "negative limiting" |
  | EXP + PEAK or AVG | 1:2 | soft gating |
  | EXP + GATE | 1:20 | hard gating |
  | EXT ducking, AVG or PEAK | 1 dB gain drop per 1 dB key rise | ducking |
  | EXT ducking, GATE | 20 dB gain drop per 1 dB key rise | ducking |

- [VENDOR DOC — emulation] Hardware knob ranges — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite):
  - Threshold −40 to +20 dBv.
  - Release 50 ms to 5 s per 20 dB.
  - Range 0–60 dB.
  - Output −15 to +15 dBv.
  - The document is inconsistent about whether Range works in LIMIT mode.
- [VENDOR DOC — emulation] Two named circuits, with no circuit detail given — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite):
  - "VCA Gain Coupling" in internal-limit and DS-FM modes acts as automatic make-up gain.
  - "Anticipatory Release Computation (ARC)" is claimed to prevent waveform modulation and excessive pumping.
- [PATENT] Valley People appears as assignee of US 4,341,962, "Electronic gain control device" (1982). It is listed among patents citing Blackmer's VCA patent; its content was not reviewed. — [Google Patents US3714462A (citing list)](https://patents.google.com/patent/US3714462A/en)
- [THIRD-PARTY ANALYSIS] Model variants include 410-2, 430 and 440. The 440 is listed as a stereo limiter / gate / ducker / de-esser. — via search snippet, [Equipboard Dyna-mite 440](https://equipboard.com/items/valley-people-dyna-mite-440) (not opened)

### Inferences
- [HYPOTHESIS] **Same framework as THAT DN01A (§3).** The described structure is one detector, one VCA, and a switchable control-voltage gain G.
  - G > 0 gives compression or limiting; G < 0 gives expansion; G > 1 gives a negative ratio. LIMIT + GATE (1:−20) is that last case.
  - This is the analog precedent for a single shared control computer whose regions produce different processor behaviours.
- [HYPOTHESIS] **Release units.** 50 ms per 20 dB is 400 dB/s and 5 s per 20 dB is 4 dB/s.
  - A rate-type release makes closing time proportional to depth, which matches SSL's note that release interacts with range (§4).
- [HYPOTHESIS] **Expander and gate as one family.** "Soft gating" (1:2) and "hard gating" (1:20) are one downward-expansion law with different ratios.
  - ZYGOTE GATE can expose the ratio continuously.
  - It should keep gate-specific hysteresis and hold as a separate mechanism, because a very steep ratio alone gives no protection against chatter.
- [HYPOTHESIS] **DS-FM is the classic analog de-esser** (frequency-weighted detector driving broadband gain). It is outside the gate scope but relevant for future side-chain options.
- **Cloning flag:** the GATE/PEAK/AVG × EXP/LIMIT mode matrix, the DS-FM and ARC names and the 1:2 / 1:20 / ∞:1 / 1:−20 ratio set are specific to this product.

### Gaps
- Original hardware manual, schematic, designer and year not found.
- AVG detector law (true RMS or average) unresolved; the source contradicts itself.
- ARC mechanism undocumented; no hysteresis or hold information.

---

## 3. dbx 160 family, the Blackmer VCA and log-domain RMS detection (THAT Corporation)

### Takeaway
Blackmer's two expired patents (RMS detector, granted 1972; log/antilog VCA, granted 1973) and THAT Corporation's design notes define the "dB-linear" analog dynamics paradigm.
- Detector output and VCA gain are both linear in dB (about 6 mV/dB). A feedforward processor therefore reduces to algebra in dB: ratio = 1/(1 − G).
- The ideal log-domain RMS detector is mathematically a **one-pole mean-square averager whose state is stored in log form** (derived below).
- That single pole explains dbx's published program-dependent attack and its constant-rate (dB/s) release.

### Cited Findings
- [PATENT] **US 3,681,618**, "RMS circuits with bipolar logarithmic converter" — [Google Patents US3681618A](https://patents.google.com/patent/US3681618A/en):
  - Inventor D. E. Blackmer; filed 1971-03-29; granted 1972-08-01; expired (Google's anticipated expiration 1989-08-01).
  - An op-amp with opposite-polarity junction feedback gives a log output for both input polarities.
  - Scaling by ×2 and rectifying junctions produce currents that follow the square of the input.
  - These currents are summed into a capacitor with a constant-current source, so the capacitor voltage becomes a log measure of RMS.
  - It responds quickly to rising levels and more slowly to falling ones.
- [PATENT] **US 3,714,462**, "Multiplier circuits" — [Google Patents US3714462A](https://patents.google.com/patent/US3714462A/en):
  - Inventor D. E. Blackmer; filed 1971-06-14; granted 1973-01-30; expired (anticipated expiration 1990-01-30).
  - Each half-cycle is log-converted by opposite-polarity transistors and reconverted by antilog transistors.
  - The control voltage is added to the log signal at the transistor bases.
  - Stated aims: at least ±50 dB gain range with a constant dB-per-volt control law.
  - Variants are described with crossover bias and with neutralisation.
- [THIRD-PARTY ANALYSIS] Blackmer RMS detector — [Wikipedia: Blackmer RMS detector](https://en.wikipedia.org/wiki/Blackmer_RMS_detector):
  - It time-averages the logarithm of the signal rather than squaring it.
  - A junction with an idle current acts as the "resistor", so settling time is set by current: f_c = I_idle/(2π·φ_t·C). That formula was extracted from a garbled page render; it is re-derived below.
  - Attack is fast and decay slow, and the two cannot be set independently.
  - Behaviour drifts with temperature through the thermal voltage.
  - It was later analysed as a log-domain filter (Adams 1979; Frey 1993).
- [VENDOR DOC] VCA and detector laws — [THAT DN01A, "The Mathematics of Log-Based Dynamic Processors"](https://thatcorp.com/datashts/dn01A.pdf):
  - VCA: A_V = e^(−E_C/2V_T) (Eq. 1), or in dB A_dB = −166.7·E_C (Eq. 1a). The control sensitivity is about 6 mV/dB.
  - Detector: V_OUT = 2V_T·ln(V_irms) = 0.052·ln(V_irms) (Eq. 2), or in dB V_OUT = 0.006·dB_RMS (Eq. 2a).
- [VENDOR DOC] Ratio algebra — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf):
  - Feedforward: dB_OUT = (1 − G)·dB_IN, so the ratio dB_IN/dB_OUT = 1/(1 − G).
    - G = 0: unity. 0 < G < 1: compressor. G < 0: expander. G > 1: negative compression, which the note compares to tape played backwards.
  - Feedback: ratio = 1 + G. There is a singularity at G = −1 (infinite expansion, and the circuit is unstable). Infinite compression would need infinite G.
- [VENDOR DOC] Thresholds and knees come from nonlinear control-voltage processing — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf):
  - A plain diode gives a broad transition (the analog origin of the soft knee).
  - An op-amp precision half-wave rectifier gives a sharp transition (hard knee).
  - Amplifying the control voltage before the diode and attenuating it afterwards sets the transition width.
  - Several G regions in one processor can produce expansion or gating below one threshold and compression above another.
- [VENDOR DOC] Topology trade-offs — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf):
  - The 2252 detector is accurate over 60 dB, or 80 dB over a limited bandwidth.
  - A feedback compressor halves the dynamic range the detector sees (used in dbx Type I/II noise reduction).
  - Feedback expanders with high ratios, such as noise gates, are prone to instability; feedforward allows every ratio.
  - The output overshoots on transients unless the detector is instantaneous. In feedback, the detector sees that overshoot.
- [VENDOR DOC] The THAT2252 RMS detector is discontinued. — [THAT design-notes index](https://thatcorp.com/design-notes/)
- [THIRD-PARTY ANALYSIS] Blackmer gain cell — [Wikipedia: Blackmer gain cell](https://en.wikipedia.org/wiki/Blackmer_gain_cell), which cites [Hebert 1995, AES preprint 4055](http://www.thatcorp.com/datashts/AES4055_An_Improved_Monolithic_VCA.pdf):
  - Control slope: about 0.33 dB/mV (≈3.0 mV/dB) for the four-transistor core. The eight-transistor (Buff) core has half the dB/mV slope (≈0.17 dB/mV, i.e. ≈6 mV/dB, the same order as DN01A's figure for THAT VCAs).
  - Early cells ran class AB, some later ones class A.
  - THD of wafer-trimmed ICs: 0.01%–0.05% at 1 V RMS. In-circuit trim reaches 0.001%; the class-A dbx2001 is below 0.001%.
  - Noise is mainly collector shot noise. Raising idle current from 20 µA (class AB) to 750 µA (class A) raised the noise floor by 17 dB.
  - 1 mV of noise on the control port causes about 4% modulation (four-transistor) or 2% (eight-transistor).
  - Temperature drift at +70 mV control: +20 dB at 300 K, +19.3 dB at 310 K, +17.2 dB at 343 K. A PTAT control scale compensates this.
  - Control range 110 dB in early cells, 116 dB in the dbx202C.
- [THIRD-PARTY ANALYSIS] THAT2180-series THD is 0.01–0.05% depending on grade (2180A < 0.01%). 1 mV of control-voltage noise gives about 0.16 dB of gain modulation. — [ESP, R. Elliott, "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html)
- [VENDOR DOC] dbx 160XT specifications (an OCR-garbled scan) — [dbx 160XT manual p.18 (ManualsLib)](https://www.manualslib.com/manual/1392726/Dbx-160xt.html?page=18):
  - Threshold −40 to +20 dBu; ratio 1:1 to ∞:1.
  - Program-dependent attack: 15 ms for 10 dB, 5 ms for 20 dB, 3 ms for 30 dB.
  - Program-dependent release: 8 ms for 1 dB, 80 ms for 10 dB, 400 ms for 50 dB; a "125 dB/sec rate".
  - THD < 0.2% at any compression (1 kHz); IMD < 0.2% SMPTE; EIN −89 dBu; dynamic range 113 dB.
  - Stereo coupling by "True Power Summing".
  - The same release figures are reported for the 160A — via search snippet, [dbx 160A cut sheet](https://c3.zzounds.com/media/160ACutSheet-160ae9a0b6f5c925275ab71466c59d56.pdf) (not opened).
- [VENDOR DOC] dbx defines a dB/s release rate literally: 250 dB/s means gain reduction is released at 250 dB per second. — via search snippet, [dbx 160SWP manual](https://manualmachine.com/dbx/160swp/1430401-user-manual) (not opened)
- [VENDOR DOC] Adaptive timing with a non-linear capacitor — [THAT DN114](https://thatcorp.com/datashts/dn114.pdf):
  - The problem: single-band compressors must trade fast detector response against low-frequency distortion. The distortion arises because rectified audio left on the VCA control port is multiplied by the signal in the gain cell.
  - The fix: an op-amp Miller multiplier, clamped by LEDs, makes the timing capacitor large for slow signals and small for fast ones.
  - Effective capacitance: C_time = C3 + C5·(1 + C3/C6) for steady-state inputs; C3 + C5 for transients.
  - Worked example: 11 µF versus 1.1 µF, a 10:1 ratio. It switches to fast mode when short-term detector variation exceeds about 3 dB (A_v = 2 V / (0.0065 V/dB × 3 dB) ≈ 102).

### Inferences
- [ESTABLISHED — derivation] **The ideal log-domain RMS detector is a one-pole mean-square filter.**
  - Model of the patent topology: C_T·dV_C/dt = I_0·(x/X_0)²·e^(−V_C/V_T) − I_T.
  - Substitute m = (I_T·X_0²/I_0)·e^(V_C/V_T). Then dm/dt = (x² − m)/τ, with τ = V_T·C_T/I_T.
  - So m is an exact first-order low-pass of x². The capacitor holds it as V_C = V_T·ln(m) + const, which is about 5.95 mV/dB at 300 K (DN01A rounds this to 6 mV/dB).
  - The small-signal cutoff 1/(2πτ) = I_T/(2π·V_T·C_T) matches the Wikipedia formula.
  - Consequences:
    - (a) **Release after the signal stops:** m decays as e^(−t/τ), so the dB level falls **linearly** at 10/(ln10·τ) = **4.343/τ dB/s** (a constant-rate release).
    - (b) **Attack for a step of Δ dB:** L(t) = 10·log10[10^(Δ/10) − (10^(Δ/10) − 1)·e^(−t/τ)]. The initial slope is 4.343·(10^(Δ/10) − 1)/τ dB/s, so large jumps are tracked far faster (program-dependent attack).
    - (c) **Locked timing:** release slope and smoothing time constant are tied, τ = 4.343/R with R in dB/s. This matches the "locked attack/decay" remark on Wikipedia.
- [HYPOTHESIS — own calculation] **dbx 160XT figures fit one pole.**
  - 125 dB/s gives τ ≈ 4.343/125 ≈ 34.7 ms.
  - With that single τ, the ideal model reaches 63% of the final dB change in 15.6 ms (10 dB step), 6.6 ms (20 dB) and 2.8 ms (30 dB). Published: 15 / 5 / 3 ms.
  - The release figures (1 dB in 8 ms, 10 dB in 80 ms, 50 dB in 400 ms) are all exactly 125 dB/s.
  - The spec does not say how it defines attack, so the 63% criterion is my assumption. The fit suggests, but does not prove, that dbx's program-dependent timing comes from one mean-square pole and needs no extra heuristics.
- [HYPOTHESIS] The non-linear capacitor in DN114 and DN100 is a **switch between slow and fast smoothing, triggered by level deviation** (10:1 in the example, switching at about 3 dB of deviation). It translates cleanly to DSP (see Implications).
- [ESTABLISHED] With both gain and level in dB, any control-voltage processor (threshold, knee, several ratios) is a piecewise-linear map in the dB domain. That is exactly the structure of a digital gain computer.

### Gaps
- Original dbx 160 (1976) manual and schematic not reviewed; 160XT/160A figures (OCR-garbled) used as proxies.
- The 2252 datasheet's own timing equations were not read; the relation τ = V_T·C_T/I_T is derived here.
- DN114 uses 6.5 mV/dB where DN01A uses about 6 mV/dB; the difference is unexplained (perhaps temperature or device scaling).
- dbx "OverEasy" knee circuitry not documented here.

---

## 4. Console channel gate/expander sections (SSL E-series as documented reference)

### Takeaway
SSL's X-Rack E-series dynamics guide (the manufacturer's reissue of the E-series channel dynamics) specifies:
- a true-RMS side chain and a discrete class-A VCA;
- a gate (∞:1) or 2:1 expander switch, range 0–40 dB;
- a **linear attack of 1.5 ms per 40 dB** (fast: 100 µs per 40 dB);
- release 0.1–4 s that interacts with range;
- **variable hysteresis that grows as the threshold is lowered**, so that instruments can decay below the opening threshold before gating.

### Cited Findings
- [VENDOR DOC] The side chain uses a true RMS converter; the gain element is a discrete re-creation of the original class-A VCA chip. — [SSL X-Rack E Series Dynamics User's Guide, 82S6XR0L0A (2008)](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Gate/expander section — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf):
  - ∞:1 gate, or 2:1 expander with EXP pressed.
  - Range: inactive fully anticlockwise, 40 dB depth fully clockwise.
  - Threshold: the text says +10 dBu to −20 dBu, but the specification table says −30 dB to +10 dB (and the panel legend reads −30/+10). The document contradicts itself.
- [VENDOR DOC] Hysteresis is built into the threshold circuit and increases as the threshold is lowered. The stated purpose is to let instruments decay below the open threshold before gating or expansion starts. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Attack is a controlled linear 1.5 ms per 40 dB, or 100 µs per 40 dB with FST ATK. The guide warns that a slow attack can mask a drum's initial impact. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Release is variable from 0.1 to 4 s and is stated to interact with the Range control. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Linking: the control voltages of linked sections are combined so that the section with the most gain reduction controls the others. To have one signal open another gate, use the key input, not the link. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Compressor in the same module — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf):
  - RMS side chain with an "over-easy" curve by default; a button switches to peak sensing with a hard knee.
  - Attack 30 ms per 20 dB, or 3 ms per 20 dB with Fast Att.
  - Release 0.1–4 s, with a logarithmic or linear release curve. LIN REL also raises the threshold by 6 dB.
  - Ratio 1 to ∞; threshold +10 to −30 dB.
- [VENDOR DOC] Performance: THD+N < 0.05% at 1 kHz with +20 dBu applied; headroom > +26 dBu; ±0.25 dB from 20 Hz to 20 kHz; noise < −75 dBu. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Another SSL product document reportedly says that for any open threshold there is a lower close threshold, and that hysteresis grows as Range is turned up. This conflicts with the X-Rack's threshold-dependent wording, possibly because the designs differ. — via search snippet, [SSL MX4 manual page](https://auto.manualsonline.com/manuals/mfg/ssl/mx4.html?p=14) (not opened)
- [VENDOR DOC — emulation] Universal Audio describes the gate mode of its E-channel emulation as much more aggressive than expander mode, without the expander's smooth transition. — via search snippet, [UA SSL 4000 E manual](https://help.uaudio.com/hc/en-us/articles/30847477384212-SSL-4000-E-Channel-Strip-Manual) (not opened)

### Inferences
- [HYPOTHESIS] **"Linear ... per 40 dB" is a constant slope in dB.** Normal attack is 40/1.5 ≈ 26.7 dB/ms; fast is 400 dB/ms.
  - Ramp time therefore scales with the gain change, consistent with an integrator driving an exponential VCA (the DN100 structure, §5).
  - Compressor attack in the same module: about 0.67 dB/ms normal, 6.7 dB/ms fast.
- [HYPOTHESIS] **Release interacts with range because the release is a rate:** deeper range takes longer to close. This is a product decision for ZYGOTE GATE:
  - specify release as *time to reach the floor* (the rate scales with range), or
  - specify it as a dB/s slope (the time scales with range).
- [HYPOTHESIS] **Threshold-dependent hysteresis is a music-oriented heuristic** (low thresholds are used on decaying instruments). For vocals, a hysteresis control visible to the user in dB, with an optional documented "auto" coupling, is more transparent and easier to verify.
- [HYPOTHESIS] "Logarithmic vs linear release" is ambiguous without a reference domain. It most likely means an exponential approach versus a constant slope in dB; this is unverified.
- **Cloning flag:** reproducing the E-series combination as a set (2:1 / ∞:1 switch, 1.5 ms/40 dB linear attack, 0.1–4 s release, 40 dB range, threshold-dependent hysteresis, link behaviour) would amount to an E-series emulation.

### Gaps
- No numeric hysteresis values (in dB) found for any SSL design.
- G-series dynamics, the original 4000E console manual, Neve/API console gates and the Allison Research Kepex were not reviewed.
- The X-Rack is a reissue, so the original console may differ.

---

## 5. Generic building blocks and their equations

### Takeaway
Analog dynamics processors are built from a few blocks:
- a full-wave precision rectifier;
- a peak, average or RMS detector with diode-steered RC timing;
- a comparator with hysteresis;
- a hold timer and a ramp (integrator) generator;
- a gain element: VCA, JFET, LDR, vari-mu tube, diodes or PWM.

The detector, comparator and timing equations translate directly to DSP. Three things do not need translating: the gain element's nonlinearity, control-voltage feed-through and temperature drift. In DSP these simply disappear.

### Cited Findings
- [VENDOR DOC] An op-amp ("operational") half-wave rectifier puts the diode in the op-amp's feedback loop, which linearises and sharpens the diode characteristic. — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf)
- [THIRD-PARTY ANALYSIS] Detector guidance — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html):
  - Use a full-wave rectifier; a half-wave one sees only one polarity.
  - Prefer true RMS for compression. Peak detection is less accurate on music; average detection is usually acceptable.
  - An RMS-detecting *peak* limiter makes no sense.
  - Attack is typically 0.5–100 ms.
  - To avoid low-frequency distortion, release should be at least 10× the signal's cycle period (40 Hz has a 25 ms period). Low distortion at all frequencies may need about two seconds of release.
- [ESTABLISHED] Detector readings for a sine: peak = √2·RMS (+3.01 dB); full-wave average = (2/π)·peak ≈ 0.9003·RMS (−0.91 dB). For other waveforms the ratios depend on crest factor and form factor. (Mathematics.)
- [ESTABLISHED] RC peak detector (mathematics):
  - Charge through R_a and discharge through R_r: τ_a = R_a·C and τ_r = R_r·C.
  - The 10–90% rise time is τ·ln 9 ≈ 2.2τ.
  - Exact discrete equivalent of the RC step response: y[n] = y[n−1] + (1 − a)·(u[n] − y[n−1]), with a = e^(−1/(τ·f_s)). Choose the attack or release coefficient depending on whether u > y.
  - These choices (peak vs RMS, feedforward vs feedback, linear- vs log-domain detection) are systematically compared in [PAPER: D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design — A Tutorial and Analysis", J. Audio Eng. Soc. 60(6):399–408, 2012](https://aes2.org/publications/elibrary-page/?id=16354). Only the paper's scope was confirmed via search; its detailed recommendations were not re-read in this session.
- [ESTABLISHED] Comparator with hysteresis (Schmitt trigger):
  - Positive feedback through a divider R1/(R1 + R2) creates two trip points separated by ΔV = (V_OH − V_OL)·R1/(R1 + R2) (inverting form).
  - On a log-domain level scale with sensitivity S (V/dB), the hysteresis in dB is ΔV/S. For example, 30 mV at 6 mV/dB is 5 dB.
  - Reference: standard analysis, e.g. Horowitz & Hill, *The Art of Electronics*, 3rd ed., Cambridge University Press, 2015. The 6 mV/dB figure is from [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf).
- [VENDOR DOC] **Reference gate topology** — [THAT DN100, "A Fully Adjustable Noise Gate"](https://thatcorp.com/datashts/dn100.pdf):
  - A natural-sounding gate needs adjustable threshold, a hold that prevents gating during brief pauses, and a release that fades the gain down smoothly.
  - The design is feedforward.
  - Gates must react quickly, so the detector must be fast. A fast detector has ripple, and ripple causes false triggering when the level sits near the comparator's trip point. A non-linear capacitor (NLC) solves this.
  - Threshold is set by a comparator.
  - Hold: below threshold, a current source charges a capacitor until a second comparator trips.
  - Release: an integrator then ramps the VCA control voltage down at a rate proportional to a programmable current.
  - The current sources are logarithmically adjustable (×10 per 60 mV of V_BE).
  - There are trims for VCA symmetry (distortion) and unity gain. The schematic is annotated "Threshold at −10dBu".
- [VENDOR DOC] DN114 adaptive timing capacitor: equations and 3 dB switching criterion as in §3. — [THAT DN114](https://thatcorp.com/datashts/dn114.pdf)
- [THIRD-PARTY ANALYSIS] Gain-element comparison — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html):

  | Element | Distortion | Control-voltage feed-through | Speed |
  |---|---|---|---|
  | "True" VCA | low | low | fast |
  | Analog multiplier | low–medium | low | fast |
  | Long-tailed-pair transistors | medium–high | low | fast |
  | OTA | high | medium–low | fast |
  | LED/LDR (opto) | low | nil | slow–medium |
  | JFET | high | medium–nil | fast |
  | Diodes | high | high | fast |
  | PWM | low | nil | fast |
  | Variable-mu tube | low–medium | low–medium | medium |

- [THIRD-PARTY ANALYSIS] **JFET as a variable resistor** — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html):
  - The signal across the FET must stay around 30–50 mV at most.
  - The square-law characteristic gives strong second harmonic: up to about 25% THD at 50 mV on the drain and 6 dB attenuation, without correction.
  - Feeding about half the drain signal back to the gate is essential to cancel that second harmonic.
  - The divider ratio is critical: changing 9.52 kΩ to 10 kΩ tripled the distortion.
- [THIRD-PARTY ANALYSIS] **LDR (opto) cells** — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html):
  - Inherently slow; full recovery takes about 1 s, much slower than attack.
  - Recovery takes longer after high LED current (a memory effect).
  - Distortion depends on the current through the cell. Worst case measured: 0.15% at about 2.5 V RMS (VTL5C4).
  - Tracking between units is very poor.
- [THIRD-PARTY ANALYSIS] Other elements — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html):
  - Variable-mu tube: simulated distortion < 2%, mediocre linearity, about 30 dB maximum compression, attack limited by tube current.
  - Diodes: < 0.1% in simulation but worse on the bench.
  - PWM: < 0.1% with a good CMOS switch.
- [THIRD-PARTY ANALYSIS] Control-voltage feed-through is most audible with very fast attack, and any significant feed-through makes a compressor/limiter unusable (worse than some distortion). — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html)
- [THIRD-PARTY ANALYSIS] In one JFET circuit (Phil Allison's, ESP Project 67), distortion is worst near 6 dB attenuation, attack faster than about 20 ms can click, and typical distortion is < 0.5%. — via search snippet, [ESP Project 67](https://sound-au.com/project67.htm) (not opened)
- [VENDOR DOC] Feedforward versus feedback: stability, achievable ratios and overshoot as in §3. — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf)

### Inferences
- [HYPOTHESIS] **DN100 maps one-to-one onto DSP blocks:**
  1. fast detector;
  2. comparator protected against ripple (the NLC, or equivalently hysteresis plus smoothing);
  3. hold timer, which becomes a sample counter;
  4. constant-current release integrator feeding an exponential (dB-linear) gain element, which gives a **linear-in-dB fade** at constant dB/s.
- [HYPOTHESIS] DN100 says hold time is "directly proportional" to the charging current. Physically, a constant current I charging C up to a fixed trip voltage takes t = C·ΔV/I, which is *inversely* proportional. This is probably loose wording, and it does not matter for DSP.
- [HYPOTHESIS] **What disappears in DSP and what remains.**
  - Gain-element distortion, control-voltage feed-through and PTAT drift disappear, because the multiply is exact.
  - Gain-modulation distortion remains: a signal multiplied by a time-varying gain still produces sidebands.
  - So the ripple and low-frequency-distortion constraints from DN114 and ESP still apply to a digital gate and expander.

### Gaps
- Classic two-capacitor program-dependent release networks (for example Fairchild 670 time-constant positions 5–6, or the "auto" release of console bus compressors) and the dbx OverEasy circuit were not reviewed.
- THAT DN03 (the full NLC theory) was not read.
- No sources were gathered on analog soft-clipping circuits.

---

## 6. Measured or documented behaviour: timing ranges, ratios, depth and artefacts

### Takeaway
Across the documented units:

| Parameter | Documented values |
|---|---|
| Fastest gate attack | 10 µs (DS201), ≈50 µs (Dyna-mite), 100 µs per 40 dB (SSL fast) |
| Normal attack ramp | 1.5 ms per 40 dB (SSL) |
| Hold | 2 ms–2 s (DS201); fixed 20–30 ms on gates without a hold control |
| Release | 2 ms–4 s (DS201), 0.1–4 s (SSL), 50 ms–5 s per 20 dB (Dyna-mite); constant 125 dB/s (dbx 160XT) |
| Maximum depth | 40 dB (SSL), 60 dB (Dyna-mite), 90 dB (DS201) |
| Expansion ratios | 1:2 "soft" to 1:20 "hard" |

Documented artefacts and their remedies:
- Chatter near threshold: fixed by hysteresis plus hold.
- Clicks when the gate opens abruptly on slow-onset sounds: fixed by a slower attack.
- Clipped onsets with slow attack.
- False triggering and low-frequency distortion from fast detectors.
- Control-voltage feed-through thumps (analog only).

### Cited Findings
- [VENDOR DOC] DS201: attack 10 µs–1 s, hold 2 ms–2 s, decay 2 ms–4 s, range 0–90 dB. — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [VENDOR DOC] SSL E (X-Rack): attack 1.5 ms per 40 dB (fast 100 µs per 40 dB), release 0.1–4 s, range 0–40 dB, 2:1 expander or ∞:1 gate. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC — emulation] Dyna-mite: attack about 50 µs (GATE/PEAK) or 1–15 ms (AVG); release 50 ms–5 s per 20 dB; range 0–60 dB; ratios 1:2 and 1:20. — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite)
- [VENDOR DOC] dbx 160XT: constant release of 125 dB/s; attack 15 / 5 / 3 ms for 10 / 20 / 30 dB. — [dbx 160XT manual p.18](https://www.manualslib.com/manual/1392726/Dbx-160xt.html?page=18)
- [THIRD-PARTY ANALYSIS] From [SOS, P. White (Apr 2001)](https://www.soundonsound.com/techniques/advanced-gating-techniques-part-1):
  - **Hysteresis.** Opening and closing thresholds differ by "a few dB". The signal must fall that far below the open threshold before the gate closes, which prevents chatter. It works best together with correct hold and release, and some high-end units make it adjustable.
  - **Hold.** Gates without a hold control often have a fixed hold of about 20–30 ms. Hold stops fast attack/release settings from triggering on individual cycles of low-frequency material.
  - **Chatter.** It occurs when fast attack and release meet a signal hovering around the threshold.
  - **Attack.** Opening abruptly on a slow-onset sound causes an audible click; the remedy is a longer attack. Percussion needs the fastest attack, typically a few tens of µs. Slow-onset sources may need 10 ms or more.
  - **Release.** After threshold, release is the most important parameter; match it to the source's natural decay.
  - **Range.** A limited range lets ambience through at reduced level and avoids unnatural silence. It also makes the gate *seem* to open faster, because opening from −20 dB covers fewer dB than opening from −90 dB.
  - **Side chain.** Heavy high-frequency cut in the side chain slows its response and slightly delays opening.
  - **Stereo.** Linking keeps the stereo image from shifting.
- [VENDOR DOC] A fast detector's ripple causes false triggering near threshold. — [THAT DN100](https://thatcorp.com/datashts/dn100.pdf)
- [VENDOR DOC] Fast detector response trades against low-frequency distortion; the adaptive capacitor switches at about 3 dB of short-term variation. — [THAT DN114](https://thatcorp.com/datashts/dn114.pdf)
- [THIRD-PARTY ANALYSIS] Peak limiters can distort the first one to three cycles of a sharp transient. Commercial de-clickers intercepted the signal for under 1 ms. Release should be at least 10× the low-frequency period. — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html)
- [VENDOR DOC] A slow gate attack can mask the initial impact of drums; hysteresis lets sources decay below the open threshold. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] The fastest attack avoids clipping leading edges. — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)

### Inferences
- [HYPOTHESIS] **Cut word endings and truncated tails are the vocal form of the problem SSL describes for instruments** (decay below the opening threshold). The analog remedies are hysteresis (close below open), hold, and a slow release with limited range.
- [HYPOTHESIS] **Two click mechanisms must be kept apart.**
  - (a) A discontinuity in the gain trajectory or its slope. This affects DSP too, and is solved by ramp design and lookahead.
  - (b) Control-voltage feed-through. This is analog-only and needs no counterpart.
- [HYPOTHESIS — own calculation] **Detector ripple sets the minimum hysteresis.**
  - For a sine of frequency f, x² has a 2f component equal to its mean. A one-pole mean-square smoother attenuates it by r = 1/√(1 + (4πfτ)²).
  - Peak-to-peak ripple in dB ≈ 10·log10((1 + r)/(1 − r)).
  - At τ = 5 ms: about 1.4 dB p-p at 100 Hz and 1.7 dB p-p at 80 Hz.
  - So a hysteresis of 3 dB or more avoids chatter from detector ripple on voice fundamentals at 80 Hz and above, with a 5 ms detector.
  - This agrees with DN114's working tolerance of about 3 dB and with SOS's "a few dB".

### Gaps
- No quantitative psychoacoustic thresholds were found linking click audibility to ramp duration or shape.
- The analog literature reviewed has no measured data on speech-specific failures (for example truncated low-level fricatives or breaths).
- Drawmer, SSL and Valley People do not define their attack times (to what percentage of the range).

---

## 7. Which analog principles to translate into DSP for vocals, and which are hardware artefacts

### Takeaway
**Translate** these principles:
- mean-square (RMS-like) detection in dB, which gives program-dependent attack and a constant-dB/s release;
- hysteresis and hold;
- dB-linear fades;
- smoothing that adapts to level deviation (the NLC idea);
- key filtering, key listen and external key;
- stereo-linked gain;
- a feedforward topology;
- a separate peak detector for the limiter.

**Do not copy** these hardware artefacts:
- gain-element nonlinearity (JFET, LDR, vari-mu, diodes);
- control-voltage feed-through and PTAT/temperature drift;
- the 60–80 dB limit on detector dynamic range;
- the instability of feedback expanders;
- poor unit-to-unit tracking of LDRs;
- µs-scale attack used as a substitute for lookahead.

### Cited Findings
- [VENDOR DOC] Feedforward allows every ratio; feedback gates and expanders are prone to instability; feedforward detectors see only the input. — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf)
- [VENDOR DOC] RMS side chain in a console gate/expander; hysteresis to protect decays; a linear attack ramp. — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] Threshold, hold and smooth release identified as the parameters for a natural-sounding gate; ripple management. — [THAT DN100](https://thatcorp.com/datashts/dn100.pdf)
- [VENDOR DOC] Adaptive time constant resolving the speed-versus-low-frequency-distortion trade-off. — [THAT DN114](https://thatcorp.com/datashts/dn114.pdf)
- [VENDOR DOC] Side-chain-only key filters and Key Listen; external key; stereo link. — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [VENDOR DOC] Program-dependent attack with a constant 125 dB/s release; True Power Summing for stereo. — [dbx 160XT manual p.18](https://www.manualslib.com/manual/1392726/Dbx-160xt.html?page=18)
- [THIRD-PARTY ANALYSIS] Gain-element distortion, feed-through and LDR tracking problems; peak detection for limiters; release ≥ 10× the low-frequency period. — [ESP "VCA Techniques"](https://sound-au.com/articles/vca-techniques.html)
- [THIRD-PARTY ANALYSIS] Temperature dependence of gain-cell gain and noise modulation from the control port. — [Wikipedia: Blackmer gain cell](https://en.wikipedia.org/wiki/Blackmer_gain_cell)
- [VENDOR DOC] The 2252 detector's dynamic range is 60 dB, or 80 dB over a limited band. — [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf)

### Inferences
- [HYPOTHESIS] Translation map:

  | Analog principle | Source | Keep? | DSP form |
  |---|---|---|---|
  | Log-domain RMS detector | Blackmer US 3,681,618; DN01A | **Keep** | One-pole IIR on x², then 10·log10. Release = 4.343/τ dB/s; attack is automatically program-dependent |
  | dB-linear VCA law | Blackmer US 3,714,462; DN01A | **Keep (as math)** | Compute all gains in dB, sum the modules' dB contributions, one exp/pow per sample |
  | Hysteresis comparator | SSL; SOS; DN100 | **Keep** | Two thresholds, T_open and T_close = T_open − H |
  | Hold timer | DS201; DN100; SOS | **Keep** | Sample counter, reset while level ≥ T_close |
  | Constant-rate release integrator | DN100; dbx; Dyna-mite "per 20 dB" | **Keep (option)** | Slew limit in dB/s, or time-to-floor |
  | Linear attack "per 40 dB" | SSL | **Keep the idea, not the values** | Slope-limited opening in dB/ms, plus lookahead |
  | Non-linear capacitor | DN100; DN114 | **Keep the idea** | Dual-rate smoother switched by deviation (≈3 dB) |
  | Key filters / key listen / external key | DS201; SSL; Dyna-mite | **Keep** | Side-chain HPF/LPF (optionally a band filter) with audition |
  | Stereo link (max or power sum) | DS201; SSL; dbx | **Keep** | One shared gain for both channels |
  | µs attack without lookahead | DS201; Dyna-mite | **Replace** | Lookahead with a ms-range smooth ramp |
  | Gain-element colouration (FET, opto, vari-mu, diode) | ESP | **Drop** (optional colour stage only if explicitly wanted) | — |
  | Control-voltage feed-through, PTAT drift, symmetry trims | ESP; Wikipedia; DN100 | **Drop** | — |
  | Feedback gate topology | DN01A | **Drop** | Feedforward only |
  | LDR "memory" | ESP | **Maybe** (limiter release only) | Release slowing with accumulated gain reduction, documented as a heuristic |

### Gaps
- No analog-literature evidence was found on vocal-specific gating failures; this needs the ZYGOTE GATE corpus and listening tests.
- The program-dependent release networks of classic opto and FET units were not documented from primary sources in this session.

---

## Implications for ZYGOTE GATE

### Takeaway
A defensible and original architecture follows directly from the analog record:
- a **feedforward** design with **separate detectors**: mean-square in dB for the gate and expander, lookahead peak for the limiter;
- a **gate state machine** with hysteresis, hold and slope-limited dB ramps;
- an expander as a piecewise-linear dB curve with an optional quadratic knee;
- **all module gains summed in dB** into one linked gain.

All numbers below are starting points ([HYPOTHESIS]) to be validated by measurement and listening.

### Cited Findings
- [VENDOR DOC] Design basis:
  - Gains and levels in dB make the processor piecewise-linear algebra.
  - One control processor can expand below one threshold and compress above another.
  - Feedforward is required for steep expansion.
  - Source: [THAT DN01A](https://thatcorp.com/datashts/dn01A.pdf)
- [VENDOR DOC] Gate decomposition (detector → comparator with ripple immunity → hold → constant-rate release). — [THAT DN100](https://thatcorp.com/datashts/dn100.pdf)
- [VENDOR DOC] Adaptive dual time constant, switching at about 3 dB. — [THAT DN114](https://thatcorp.com/datashts/dn114.pdf)
- [VENDOR DOC] / [THIRD-PARTY ANALYSIS] Parameter landscapes:
  - [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
  - [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
  - [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite)
  - [SOS, P. White (2001)](https://www.soundonsound.com/techniques/advanced-gating-techniques-part-1)

### Inferences
All items below are [HYPOTHESIS]: concrete DSP translations.

**A. Gate/expander detector, the "Blackmer-equivalent" mean-square detector**
- Side-chain source: internal (pre-processing input) or external key, passed through key filters (HPF and LPF, ranges chosen originally). Key Listen auditions it.
- Stereo combination: p[n] = ½(x_L²[n] + x_R²[n]) (power sum) or max(x_L², x_R²).
- Mean-square smoothing: m[n] = m[n−1] + (1 − a)·(p[n] − m[n−1]), with a = e^(−1/(τ_d·f_s)).
- Level in dB: L[n] = 10·log10(m[n] + ε).
- Properties (derived in §3):
  - release after silence is 4.343/τ_d dB/s (τ_d = 5 ms gives ≈ 869 dB/s; 20 ms gives ≈ 217 dB/s);
  - attack automatically accelerates with step size;
  - the reading is independent of phase or waveform shape for steady signals.
- Suggested τ_d for gate decisions: about 2–10 ms. Ripple near threshold is handled by hysteresis plus hold plus item B, not by slowing the detector.

**B. NLC translation (adaptive smoothing)**
- Run a fast detector L_f (τ_f) and a slow one L_s (τ_s ≈ 10·τ_f, the DN114 ratio).
- Output L = L_s while |L_f − L_s| ≤ D (D ≈ 3 dB, the DN114 tolerance).
- When the deviation exceeds D, switch to L_f and re-seed L_s ← L_f. A smooth blend w = clamp((|L_f − L_s| − D/2)/D, 0, 1) avoids switching discontinuities.
- Result: low ripple during steady speech, with fast response to real onsets and offsets.

**C. Gate decision: hysteresis plus hold state machine (DN100/DS201 structure, original parameters)**
- Thresholds: T_open = T and T_close = T − H.
- H should exceed the worst-case peak-to-peak detector ripple at the lowest expected key frequency (§6 calculation; ≥ 3 dB for τ_d = 5 ms at 80 Hz).
- An optional "auto-H" may grow with low thresholds, inspired by the SSL idea but user-visible and documented.
- States: CLOSED → (L ≥ T_open) → OPENING → OPEN.
  - In OPEN, (L < T_close) moves to HOLD, which counts N_hold samples.
  - In HOLD, (L ≥ T_close) returns to OPEN; when the counter expires, go to CLOSING.
  - In CLOSING, (L ≥ T_open) goes back to OPENING; otherwise reach the floor and enter CLOSED.
- Expose the state for metering, but do not copy the three-LED traffic light; use an original visualisation, for example a continuous gain-state band.

**D. Gain trajectory and ramp shapes**
- Gate target: 0 dB when open, −Range when closed.
- Slope limits in dB:
  - opening at Range/T_att (dB/ms);
  - closing as time-to-floor (Range/T_rel) or as a fixed dB/s rate. Pick one and document it; this is the SSL "release interacts with range" decision.
- Follow with a short final smoother on the *linear* gain (≈0.3–1 ms one-pole, or raised-cosine segments) so that the gain and its slope are continuous. This targets the trajectory-click mechanism of §6.
- Lookahead N_la ≥ T_att·f_s, so the gate is fully open when the onset arrives. This replaces the analog 10–50 µs attack with a smoother ramp; report latency to the host.
- Ramp-shape choice, to be decided by listening:
  - A dB-linear ramp gives equal loudness steps per unit time, but most of the amplitude rise comes late in an opening from deep range.
  - A raised-cosine in linear amplitude gives the narrowest spectral splatter, but sounds "late" near the floor.

**E. Downward expander static curve**
- With L the level, T the threshold, E ≥ 1 the expansion ratio (1:E) and R the range: g_e(L) = max(−R, (E − 1)·(L − T)) for L < T, and 0 otherwise.
- Quadratic knee of width W (for T − W/2 ≤ L ≤ T + W/2): g_e = −(E − 1)·(L − T − W/2)²/(2W). This matches value and slope at both knee edges (my derivation).
- A diode-based knee is the analog origin of this (DN01A).
- E is continuous, about 1 to 8. A default of 2 (1:2) is common in documented hardware: the SSL expander and the Dyna-mite's soft gating.
- "Gate" is not E → ∞. It is the state machine of item C, because only that provides hysteresis and hold.

**F. Peak limiter (feedforward, lookahead)**
- Peak detector on |x|, ideally oversampled or true-peak; RMS would be wrong for a limiter (ESP).
- Required gain over the lookahead window: g_req[n] = min(1, 10^(C/20) / max_{k∈[0, N_la]} |x̂[n + k]|), where x̂ is the signal *after* the gate and expander gains are applied.
- Smoothing must never exceed the required gain at the peak instant; for example, a sliding minimum followed by a moving average of length N_la.
- Release options:
  - (i) constant dB/s, dbx-like (for example 50–250 dB/s);
  - (ii) two-stage NLC-like (fast for isolated peaks, slow under sustained limiting);
  - (iii) an LDR-memory-inspired slowdown with accumulated gain reduction, documented as a heuristic.
- Analog-style soft saturation is not a ceiling guarantee. At most it can be an optional final safety stage, and it needs oversampling to avoid aliasing.

**G. Shared control (ZSCA) combination**
- Total gain g_tot[n] = g_gate + g_exp + g_lim (dB), floored at −Range_max, giving one linked multiply per sample per channel.
- Gate and expander detectors read the (key-filtered) input, never the limiter output (feedforward rationale, DN01A). The limiter evaluates the post-gate/expander level so that the ceiling holds on the final output.
- Each module's contribution in dB stays individually meterable and bypassable.
- Both channels always receive the same g_tot, for stereo image stability (as in DS201 and SSL linking).

**H. Starting parameter ranges and defaults (vocal-oriented; to be validated)**

| Parameter | Range | Default | Reference points from the analog record |
|---|---|---|---|
| Threshold | −90…0 dBFS | auto-suggested from a noise-floor estimate plus margin | SSL −30…+10 dBu; Dyna-mite −40…+20 dBv; DS201 −50 dB…∞ |
| Hysteresis H | 0–12 dB | 4–6 dB | SOS "a few dB"; DN114 3 dB; ripple calculation in §6 |
| Hold | 0–500 ms | 30–60 ms | SOS fixed 20–30 ms; Mellor ≈ 50 ms; DS201 presets 50 ms |
| Attack (opening ramp) | 0.05–50 ms | 0.5–2 ms, with lookahead ≥ ramp | SSL 1.5 ms/40 dB; SOS ≥ 10 ms for slow onsets |
| Release (closing) | 10 ms–4 s | 100–300 ms (speech) | SSL 0.1–4 s; DS201 2 ms–4 s; Dyna-mite 50 ms–5 s per 20 dB |
| Range (depth) | 0–80 dB | 12–20 dB (natural); full depth on demand | SSL 40; Dyna-mite 60; DS201 90; SOS on natural ambience |
| Expander ratio | 1:1–1:8 | 1:2 | SSL 2:1; Dyna-mite 1:2 / 1:20 |
| Detector τ_d | 1–20 ms | 5 ms (≈ 869 dB/s inherent release) | Blackmer and dbx equivalence (§3) |
| Limiter release | 10 ms–1 s, or 25–500 dB/s | program-dependent | dbx 125 dB/s |

**I. Originality safeguards**
- Do not reproduce any single unit's full parameter set, legends, mode matrix or display:
  - DS201 ranges together with the traffic light;
  - the SSL E-series combination;
  - the Dyna-mite GATE/PEAK/AVG × EXP/LIMIT matrix and its DS-FM and ARC names;
  - dbx's fixed 125 dB/s release and the "OverEasy" name.
- The underlying mathematics is generic or expired-patent public knowledge: one-pole mean-square detection, dB-domain gain algebra, hysteresis, hold, slope-limited ramps.
- Credit the THAT design notes as conceptual inspiration for the adaptive smoothing (DN114) in the design documentation.

### Gaps
- The defaults above have not been validated on a vocal corpus.
- Ramp-shape audibility needs listening tests and/or psychoacoustic literature (not covered here).
- True-peak and oversampling requirements for the limiter are outside this analog survey.

---

## Limitations and risks

### Takeaway
The analog record is partly second-hand: reissue and emulation manuals, OCR scans and search snippets. Attack and release definitions differ between vendors, and several conclusions here are my own derivations. Treat the numbers as orientation, not ground truth, and verify ZYGOTE GATE's behaviour by its own measurements.

### Cited Findings
- [VENDOR DOC — emulation] The Dyna-mite data comes from Softube's emulation manual, which contradicts itself (RMS vs average; range in LIMIT mode). — [Softube Dyna-mite manual](https://softube.com/user-manuals/Valley-People-Dyna-mite)
- [VENDOR DOC — reissue] The SSL data comes from the 2008 X-Rack reissue guide, which contradicts itself on threshold range (−20 vs −30 dBu). — [SSL X-Rack E guide](https://support.download.solidstatelogic.com/Legacy/User%20Manuals/82S6XR0L0A%20-%20X-Rack%20E%20Series%20Dynamics.pdf)
- [VENDOR DOC] The dbx figures come from a garbled OCR scan of the 160XT manual, not the original 160. — [dbx 160XT manual p.18](https://www.manualslib.com/manual/1392726/Dbx-160xt.html?page=18)
- [VENDOR DOC] The DS201 manual is a 2008 edition and its block-diagram page is labelled for the 202. — [Drawmer DS201 manual](https://vintageking.com/cdn/shop/files/drawmer-ds201-manual.pdf)
- [THIRD-PARTY ANALYSIS] The Wikipedia f_c formula was extracted from a garbled render; it is consistent with the derivation in §3. — [Wikipedia: Blackmer RMS detector](https://en.wikipedia.org/wiki/Blackmer_RMS_detector)

### Inferences
- [HYPOTHESIS] **Definition risk.** "Attack", "decay" and "release" are defined differently, or not at all: time constant, time-to-X%, time per N dB, dB/s. Never map a hardware value directly onto a ZYGOTE GATE parameter. Define ZYGOTE GATE's own units precisely (for example "dB/s" or "ms to floor") and measure them.
- [HYPOTHESIS] **Model-fit risk.** The agreement between the dbx 160XT spec and the single-pole model in §3 is my calculation under an assumed 63% criterion. It needs confirmation by measurement before it is cited as fact.
- [HYPOTHESIS] **Vocal-content risk.** Analog gate practice comes mostly from drums and instruments. Low-level wanted speech content can be removed by a gate tuned for noise: unvoiced fricatives, breaths, word-final consonants, reverb tails. Key filters must not treat all high-frequency energy as noise, and range should default to partial attenuation. This follows ZYGOTE GATE engineering rules 9–11.
- [HYPOTHESIS] **Gain-modulation risk.** Fast gate, expander or limiter gain changes create gain-modulation sidebands and low-frequency distortion in DSP too (DN114 and ESP mechanism). Fast detector settings need hysteresis, hold and adaptive smoothing, not merely faster time constants.
- [HYPOTHESIS] **Interaction risk.** Stacking gate depth and expander depth can multiply attenuation unexpectedly. A global floor (−Range_max) and separate per-module metering are needed, and every activation combination should be tested (rule 15).
- [HYPOTHESIS] **Originality and IP risk.** The cited patents are expired, but trademarks (dbx/OverEasy, Dyna-mite, product names) and trade dress (DS201 traffic light) are not patents. Avoid naming and UI resemblance. Emulating any unit's full parameter set would contradict the "original design" requirement.
- [HYPOTHESIS] **Evidence-quality risk.** Several statements are marked "via search snippet" (SSL MX4 hysteresis-versus-range, the Mellor hold tip, the dbx 160A cut sheet and 160SWP definition, ESP Project 67). They should be confirmed before being cited in public documentation.

### Gaps
- Unavailable this session:
  - original hardware manuals or schematics for the Dyna-mite, dbx 160 (1976) and SSL 4000E console;
  - the THAT 2252 datasheet timing equations;
  - THAT DN03 (non-linear capacitor theory);
  - the full text of Giannoulis et al. (2012);
  - documentation of FET and opto limiters (e.g. 1176/LA-2A timings). Commonly quoted figures for those exist but were not verified, so none are cited here.
- No numeric hysteresis specification was found for any reference unit.
