# Digital Noise Gates, Downward Expanders, Noise-Floor Estimation and Voice-Activity Cues: Research Notes for ZYGOTE GATE ("Vocal Tail Preservation" and "Dynamic Floor Management")

Research date: 2026-12-20. Scope: deterministic, real-time, no machine learning in the design (ML products appear only as references).

Labels: [ESTABLISHED] textbook or consensus knowledge; [STANDARD] ITU/EBU-type standard; [PAPER: ...] peer-reviewed paper, thesis or technical report; [VENDOR DOC] official product documentation; [HYPOTHESIS] our own inference or design proposal, not validated; [LORE] informal practice. Two more qualifiers: "(snippet)" means the fact was seen only in a search-engine summary of the cited page, not in a full fetch of that page. "(not re-verified)" means the item is recalled from the literature with a full bibliographic reference but was not re-checked in this session. Vendor and paper statements are paraphrased, not quoted. "Derived" marks arithmetic done here from cited inputs.

---

## 1. Digital gate design: threshold and hysteresis, hold, attack/release, range, lookahead, ramp shapes, click audibility

### Takeaway
A digital gate is built from five parts: a level detector, a comparator with two thresholds (hysteresis), a hold timer, an attack/release gain smoother with a range (floor), and an optional lookahead delay. Documented vendor ranges agree closely: lookahead up to 10 ms, hold from 0 up to 2 to 10 s, release from about 8 ms to 1 s, floor from 0 dB down to -80 dB or minus infinity. Fast gain changes cause clicks through spectral splatter, and smooth ramp shapes plus lookahead reduce them. One psychoacoustic source suggests offset (closing) transients are less audible than onset transients. For speech, the more important limit on release is truncation of tails, not clicks.

### Cited Findings
- [PAPER: Terrell, Reiss & Sandler 2010] The gate model has five parameters: threshold T (dB); attack A, release R and hold H (seconds); gain G (dB), the attenuation applied when the gate is closed. Attack and release are time constants for opening and closing. Hold is the minimum time the gate must stay open, and it exists to stop fast state switching that produces modulation artefacts. — [Terrell, Reiss & Sandler, "Automatic Noise Gate Settings for Drum Recordings Containing Bleed from Secondary Sources", EURASIP J. Adv. Signal Process. 2010, art. 465417 (author PDF)](https://joshreiss.github.io/documents/2010/TerrellReissSandler-AutomaticNoiseGateSettingsforDrumRecordingsContainingBleed.pdf); [publisher page](https://link.springer.com/article/10.1155/2010/465417)
- [PAPER: Terrell et al. 2010] On kick-drum recordings with bleed, the optimiser always set attack to its minimum allowed value of 1 ms. Hold was set to the smallest value that allowed exactly one attack phase and one release phase per hit. Threshold and release were then chosen to maximise a signal-to-artefact ratio (SAR) while meeting a bleed-reduction target, here -60 dB. The authors note the gated kick's decay was shortened until the signal was roughly zero where the bleed region began. — [Terrell et al. 2010](https://joshreiss.github.io/documents/2010/TerrellReissSandler-AutomaticNoiseGateSettingsforDrumRecordingsContainingBleed.pdf)
- [PAPER: Terrell, Reiss & Sandler, DAFx-09] The optimal threshold sat slightly above the peak level of the noise (bleed) component (snippet). — [DAFx-09, "Automatic Noise Gate Settings for Multitrack Drum Recordings"](https://www.dafx.de/paper-archive/2009/papers/paper_60.pdf)
- [VENDOR DOC] Apple Logic Pro Noise Gate:
  - Hysteresis is the dB difference between the opening and closing thresholds; it stops the gate cycling rapidly when the level hovers near threshold.
  - Attack is the time to open fully after the signal exceeds the threshold.
  - Hold is how long the gate stays open after the signal falls below the threshold.
  - Release is the time to reach maximum attenuation after the signal falls below the threshold.
  - Lookahead sets how far ahead the gate analyses the input.
  - The side chain has High Cut and Low Cut filters and a Monitor switch. The input is used as the side chain when no external key is selected.
  - The page gives no numeric ranges.
  — [Apple, Logic Pro Effects: Noise Gate controls](https://help.apple.com/logicpro-effects/mac/10.2/en.lproj/lgcef1bececd.html)
- [VENDOR DOC] Ableton Live 12 Gate:
  - Return, also called hysteresis, is the difference between the opening and closing levels.
  - Very short attack times can click.
  - Hold starts when the signal falls below threshold, and Release follows once Hold expires.
  - Floor runs from -inf dB (closed gate mutes) to 0 dB (no effect).
  - Lookahead has three fixed values: 0, 1 and 10 ms.
  - Flip inverts the gate, so signal passes only below threshold.
  - An external sidechain and a sidechain EQ can make one frequency band trigger the gate.
  — [Ableton Live 12 Manual, Live Audio Effect Reference, Gate](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/)
- [VENDOR DOC] FabFilter Pro-G: lookahead opens the gate up to 10 ms before the audio exceeds the threshold. Enabling it adds 10 ms of latency (a little more with oversampling); with lookahead and oversampling off, latency is zero. Hold is the minimum time the gate stays fully open. Attack and release are described as program-dependent. — [FabFilter Pro-G help, Time controls](https://www.fabfilter.com/help/pro-g/using/timecontrols)
- [VENDOR DOC] (snippet) Pro-G hold goes up to 250 ms. The manual says each style has built-in, tuned hysteresis where needed; there is no separate user hysteresis control. — [FabFilter Pro-G manual (PDF)](https://www.fabfilter.com/help/ffprog-manual.pdf)
- [VENDOR DOC] (snippet) Steinberg Gate (Cubase/Nuendo/WaveLab):
  - Hold runs from 0 to 2000 ms.
  - Release runs from 10 to 1000 ms, or Auto, where the plug-in picks a release to suit the material.
  - Live mode disables look-ahead. This gives zero latency, at the cost of the extra accuracy look-ahead provides.
  - Analysis blends detection from 0 (pure peak) to 100 (pure RMS). Peak suits transients and RMS suits sustained sounds.
  - Range sets attenuation when shut; minus infinity closes the gate completely.
  — [Steinberg Plug-in Reference, Gate](https://steinberg.help/nuendo_plugin_reference/v11/en/_shared/topics/plug_ref/gate_r.html)
- [VENDOR DOC] Sonnox Oxford Dynamics, Gate section control ranges:
  - Threshold -80 to 0 dB; range 0 to -80 dB.
  - Attack from 5 µs to 26 ms. The 5 µs figure is a calculated value for a 10 dB gain change; the manual says the true figure is 40 dB in 20.8 µs, one sample at 48 kHz. Part of this table cell is garbled in the online copy.
  - Hold 10 ms to 10 s; release 7.8 to 519 ms.
  — [Sonnox Oxford Dynamics manual, control ranges p. 47](https://www.manualsdir.com/manuals/741872/sonnox-oxford-dynamics.html?page=47)
- [VENDOR DOC] (snippet) The same manual describes HOLD as a form of time hysteresis, a delay before closing after the signal goes below threshold. — [Sonnox manual p. 32](https://www.manualsdir.com/manuals/741872/sonnox-oxford-dynamics.html?page=32)
- [LORE] (snippet) Hold suppresses state changes for a span of time, while hysteresis suppresses them within a band of levels. — [Sonarworks blog, gating and expansion techniques](https://www.sonarworks.com/blog/learn/gating-and-expansion-techniques)
- [PAPER: Zölzer (ed.), DAFX] (not re-verified) The nonlinear-processing chapter presents a noise gate with separate upper and lower thresholds (hysteresis) and a hold counter. — U. Zölzer (ed.), *DAFX: Digital Audio Effects*, Wiley, 2002 (2nd ed. 2011).
- [LORE, informal but consistent with Fourier theory] (snippet) Rectangular on/off switching creates waveform discontinuities that are heard as clicks. A finite gating window spreads power outside the signal's band ("spectral splatter"). Raised-cosine ramps reduce splatter without removing it, and the result depends on ramp duration. — [The Cracked Bassoon, "Spectral splatter"](https://sammosummo.github.io/writing/spectral-splatter)
- [PAPER — bibliographic details unverified] (snippet) A study in *J. Acoust. Soc. Jpn.* vol. 36 no. 5 measured click detectability at 30 to 70 dB SL. The critical rise or decay time for a click-free signal depended on level, slope and frequency, and lower sensation levels needed gentler slopes. The critical decay time was about one third of the critical rise time, so offset transients were less audible than onset transients. Title and authors were not verified. — [J-STAGE, J. Acoust. Soc. Jpn. 36(5)](https://www.jstage.jst.go.jp/browse/jasj/36/5/_contents)
- [PAPER] (snippet) Psychoacoustic practice example: Grassi & Darwin used 7.5 ms raised-cosine onset and offset ramps on their stimuli. — [Grassi (Leipzig PDF)](https://psychologie.lw.uni-leipzig.de/fechner/generalinfo/PDFs/MGrassi.pdf)
- [ESTABLISHED; PAPER: Harris 1978] (not re-verified) Window edge shape sets the asymptotic fall-off of spectral leakage. Rectangular: about -6 dB/octave, highest sidelobe about -13 dB. Triangular (linear ramps): about -12 dB/octave, about -27 dB. Hann (raised cosine): about -18 dB/octave, about -32 dB. — F. J. Harris, "On the use of windows for harmonic analysis with the discrete Fourier transform," *Proc. IEEE* 66(1):51–83, 1978.

### Inferences
- [HYPOTHESIS] Hysteresis and hold fix different chatter mechanisms, so ZYGOTE needs both.
  - Hysteresis (a level band) absorbs detector ripple and slow wobble around threshold, such as a sustained note decaying through T, or low-frequency ripple on a fast peak detector.
  - Hold (a time span) absorbs short dips: structural pauses, stop closures, and the gap before a word-final release burst.
- [Derived] The detector sees the undelayed sidechain and the audio is delayed by L. The gain therefore reaches unity at the onset only if the opening ramp A satisfies A ≤ L. Vendors cap L at 10 ms (Ableton, FabFilter), which suggests a common latency budget.
- [Derived] A ramp that is linear in dB, from -80 dB to 0 dB over a duration A, has amplitude 10^(-4(1 - t/A)). The last 20 dB of that ramp, amplitude 0.1 to 1 and so 90% of the amplitude swing, happens in the final 25% of A. A "1 ms" dB-linear opening from a deep floor therefore behaves like a roughly 0.25 ms linear-amplitude edge, with more splatter. Opening ramps from deep floors should be shaped in linear amplitude (raised cosine). Closing ramps can be dB-linear (exponential decay), which resembles natural acoustic decay.
- [HYPOTHESIS] If the J. Acoust. Soc. Jpn. ratio holds (critical decay ≈ rise/3), click audibility puts a weaker limit on closing than on opening. For voice, the binding limits on release are tail truncation and audible noise "pumping".
- [Derived] Typical documented ranges:
  - attack: microseconds to tens of ms;
  - hold: 0 to 2000 ms (Steinberg), 10 ms to 10 s (Sonnox), up to 250 ms (FabFilter, snippet);
  - release: 7.8 to 519 ms (Sonnox), 10 to 1000 ms (Steinberg);
  - lookahead: 0 to 10 ms;
  - floor: 0 to -80 dB or -inf.

### Gaps
- No primary study was found that relates gate ramp duration and shape to click thresholds for speech or music. Evidence is one Japanese journal abstract seen through a search index, informal sources, and general window theory.
- Waves C1, DMG Audio and Drawmer gate documentation were not checked.
- FabFilter Pro-G's style list and what each style changes were not verified; the fetched pages did not describe them.
- A search summary attributed a "-6 dB starting hysteresis" recommendation to a Logic-oriented guide, but the source page could not be identified. Treat that value as unsourced practice lore. It is used below only as a placeholder default.

---

## 2. Downward expander gain computers: knee equations, ratio conventions, range, attack/release conventions, detector choices

### Takeaway
The reference design is Giannoulis, Massberg & Reiss (JAES 2012). It uses a static gain computer in dB with threshold, ratio and knee width, then smoothing of the gain in the log domain, placed after the gain computer. A downward expander mirrors this below threshold, with an extra clamp for range. Vendors consistently use "attack" for opening (gain rising) and "release" for closing (gain falling). Ratio notation for expanders is not standardised across vendors.

### Cited Findings
- [PAPER: Giannoulis, Massberg & Reiss 2012] Soft-knee compressor gain computer (Eq. 4), with level x_G in dB, threshold T, ratio R and knee width W:
  `y_G = x_G` if 2(x_G - T) < -W;
  `y_G = x_G + (1/R - 1)(x_G - T + W/2)^2 / (2W)` if 2|x_G - T| ≤ W;
  `y_G = T + (x_G - T)/R` if 2(x_G - T) > W.
  With W = 0 the soft knee becomes the hard knee. — [Giannoulis, Massberg & Reiss, "Digital Dynamic Range Compressor Design—A Tutorial and Analysis", J. Audio Eng. Soc. 60(6):399–408, 2012 (author PDF)](https://joshreiss.github.io/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf)
- [PAPER: Giannoulis 2012] Time constant definition: τ is the time a one-pole smoother takes to reach 1 - 1/e of a step, giving α = exp(-1/(τ·f_s)). An alternative 10–90% rise-time definition gives t2 - t1 = τ·ln 9. — same source.
- [PAPER: Giannoulis 2012] Peak detector variants:
  - A decoupled peak detector gives a measured release of about R + A, while a branching detector gives the intended release.
  - The simple analog-style peak detector estimates correctly only when release is much longer than attack.
  - Some analog compressors get program-dependent ("auto") release by combining two release time constants; an SSL bus compressor is cited.
  — same source.
- [PAPER: Giannoulis 2012] Conclusions: use a feedforward topology. Place the detector in the log domain after the gain computer, which gives a smooth envelope, no attack lag and easy variable knee width. Use the smooth decoupled peak detector for minimal artefacts. The smooth branching detector makes the time constants easier to interpret but can put slope discontinuities in the gain curve at attack/release switches. — same source.
- [PAPER: Giannoulis 2012] RMS detection relates more closely to perceived loudness. Real-time versions approximate it by first-order smoothing of x². — same source.
- [VENDOR DOC] FabFilter Pro-G:
  - Ratio sets the amount of expansion below threshold; its 4:1 example is worded so that each dB under threshold gives a -4 dB target reduction.
  - That wording does not make clear whether -4 dB is the output slope or the gain change.
  - 1:1 means no expansion, and ratios above about 5:1 behave more like a gate.
  - Range ("floor") caps the maximum reduction; the example is 20 dB.
  — [FabFilter Pro-G help, Dynamics controls](https://www.fabfilter.com/help/pro-g/using/dynamiccontrols)
- [VENDOR DOC] Ableton's Compressor Expand mode uses ratios such as 1:2, meaning +2 dB of output per dB above threshold: upward expansion. Ableton's Multiband Dynamics calls lowering signals below a threshold downward expansion. The same word "expander" therefore covers opposite curves in different products. — [Ableton Live 12 Manual](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/)
- [VENDOR DOC] Sonnox Oxford Dynamics:
  - The gate controls mirror the expander's but have no Ratio control; Range sets the floor (snippet).
  - Expander ranges: threshold -60 to 0 dB, range 0 to -80 dB, attack 0.26 to 104 ms, hold 10 ms to 10 s, release 7.8 to 519 ms.
  — [Sonnox manual p. 47](https://www.manualsdir.com/manuals/741872/sonnox-oxford-dynamics.html?page=47), [p. 32](https://www.manualsdir.com/manuals/741872/sonnox-oxford-dynamics.html?page=32)
- [VENDOR DOC] Attack and release mean the same thing across vendors and the Terrell paper: attack is how fast the gate or expander opens when level rises past threshold, and release is how fast it closes to maximum reduction. — [FabFilter Time controls](https://www.fabfilter.com/help/pro-g/using/timecontrols); [Apple Logic](https://help.apple.com/logicpro-effects/mac/10.2/en.lproj/lgcef1bececd.html); [Ableton](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/); [Terrell 2010](https://joshreiss.github.io/documents/2010/TerrellReissSandler-AutomaticNoiseGateSettingsforDrumRecordingsContainingBleed.pdf)
- [VENDOR DOC] (snippet) Steinberg exposes the detector type as a 0–100 peak-to-RMS blend. — [Steinberg Gate](https://steinberg.help/nuendo_plugin_reference/v11/en/_shared/topics/plug_ref/gate_r.html)

### Inferences
- [Derived; HYPOTHESIS until measured] Downward-expander soft knee, mirroring Giannoulis Eq. (4). Let x be the detector level in dB, T_e the threshold, R_e ≥ 1 the expansion slope ("1:R_e", R_e dB of output change per dB of input below threshold), W the knee width and g the gain in dB:
  ```
  g(x) = 0                                       if x >= T_e + W/2
  g(x) = (1 - R_e) * (x - T_e - W/2)^2 / (2W)    if |x - T_e| < W/2
  g(x) = (R_e - 1) * (x - T_e)                   if x <= T_e - W/2
  ```
  Check: g and dg/dx are continuous. At x = T_e + W/2, g = 0 and the output slope is 1. At x = T_e - W/2, g = -(R_e - 1)W/2, matching the hard-knee line, and the output slope is R_e. Below the knee, the gain reduction is (R_e - 1)(T_e - x).
- [Derived] A smooth range clamp avoids a second hard corner at the floor -Rg. Let u = g + Rg, the distance above the floor, with clamp knee width K:
  ```
  f(u) = u                    if u >= K/2
  f(u) = (u + K/2)^2 / (2K)   if |u| < K/2
  f(u) = 0                    if u <= -K/2
  g_clamped = -Rg + f(g + Rg)
  ```
  The value and first derivative are continuous at both joins.
- [HYPOTHESIS] ZYGOTE should document "1:R" as output slope below threshold, and should show the resulting gain reduction (R - 1)(T - x) in the UI, because vendor wording varies.
- [HYPOTHESIS] For the expander, "attack" is gain recovery as level rises (protects onsets) and should be fast, about 0.5 to 5 ms. "Release" is gain reduction as level falls (shapes tails) and should be slow, 50 to 300 ms. Smoothing the gain in dB after the gain computer (Giannoulis) keeps knee and range exactly as drawn and makes the time constants interpretable.

### Gaps
- No published perceptual study of expander ratio, knee or range choices for voice was found.
- Reiss & McPherson, *Audio Effects: Theory, Implementation and Application* (CRC Press, 2014), was not consulted directly.

---

## 3. Noise-floor estimation: minimum statistics, MCRA/IMCRA, VAD-gated averaging, ITU-T P.56; time constants, bias, behaviour during speech, confidence, freeze

### Takeaway
There are two families of noise-floor estimator.
- Minimum tracking (Martin's minimum statistics; Cohen's MCRA and IMCRA, which add recursive averaging controlled by speech-presence probability) needs no VAD. Its estimate lags by about the minimum-search window when noise rises, and it needs bias compensation, whose value depends on window length and smoothing.
- VAD-gated recursive averaging (WebRTC VAD, G.729 Annex B) updates noise statistics only in frames classified as non-speech. It freezes during speech, but it can deadlock if the floor rises while the VAD still calls everything speech.

ITU-T P.56 Method B measures active speech level with a 30 ms double-exponential envelope, a 0.2 s hangover and a 15.9 dB margin. It is a useful anchor for "speech level versus floor", but it is computed over a whole file after the fact.

### Cited Findings
- [PAPER: Martin 2001] R. Martin, "Noise power spectral density estimation based on optimal smoothing and minimum statistics," *IEEE Trans. Speech Audio Process.* 9(5):504–512, July 2001. It builds an unbiased noise estimator from an optimally smoothed power spectrum and the statistics of spectral minima, and it speeds up minimum tracking for non-stationary noise. — [RWTH publication record](https://www.iks.rwth-aachen.de/publikationen/publications-detail//martin01c/); [Ruhr-Uni Bochum, Noise Power Estimation](https://ruhr-uni-bochum.de/ika/forschung/forschungsbereich_martin/speech_audio_processing/noise_power_engl.htm) (snippet)
- [PAPER] (snippet) The 2001 bias compensation factor depends on the length of the minimum-search window. — [EURASIP J. Appl. Signal Process. 2005 (doi 10.1155/ASP.2005.2954)](https://link.springer.com/content/pdf/10.1155/ASP.2005.2954.pdf)
- [PAPER] (snippet) R. Martin, "Bias compensation methods for minimum statistics noise power spectral density estimation," *Signal Processing* 86(6), 2006. It gives closed-form approximations of the bias factor for real-time use. Unbiased minimum-statistics estimates depend on the input distribution and the smoothing method. Compensation for non-overlapping windows can be used when windows overlap by 50% or less. — [paper record](https://www.bohrium.com/paper-details/bias-compensation-methods-for-minimum-statistics-noise-power-spectral-density-estimation/812131837462708225-3865)
- [PAPER: Cohen 2003] I. Cohen, "Noise spectrum estimation in adverse environments: improved minima controlled recursive averaging," *IEEE Trans. Speech Audio Process.* 11(5):466–475, Sept. 2003. Full text extracted.
  - Speech-presence probability is controlled by minima of a smoothed periodogram, with two passes of smoothing and minimum tracking.
  - Recursive averaging uses a time-varying, frequency-dependent smoothing parameter adapted under speech-presence uncertainty.
  - The reference implementation runs at 16 kHz with 512-sample (32 ms) Hamming windows and a 128-sample (8 ms) frame step.
  - Compared with minimum statistics (MS), IMCRA responds much faster to both rising and falling noise.
  - For rising noise, the MS estimate lags by a delay of the order of the minimum-search window. For falling noise, MS lags because the search window becomes effectively shorter, so its bias factor is too large.
  - The parameter values in Table I could not be extracted (image or symbol loss).
  — [Cohen 2003 (PDF)](https://numana.uni-koeln.de/sites/kunoth/user_upload/Mathematical_Foundations_Data_Analysis/SS19/Materials/IMCRA.pdf); [dblp](https://dblp.org/rec/journals/taslp/Cohen03)
- [PAPER] (not re-verified; the author's server timed out) I. Cohen and B. Berdugo, "Noise estimation by minima controlled recursive averaging for robust speech enhancement," *IEEE Signal Process. Lett.* 9(1):12–15, 2002. This is the original MCRA; its parameter values are not verified here.
- [STANDARD via PAPER: Kabal 1999] ITU-T P.56 Method B, as analysed in P. Kabal, "Measuring Speech Activity," McGill University technical report, Aug. 1997, revised Aug. 1999:
  - Envelope: double first-order smoothing of |x|, p_i = g·p_{i-1} + (1-g)|x_i| and q_i = g·q_{i-1} + (1-g)·p_i, with g = e^(-t/T) and T = 0.03 s.
  - Activity: each threshold c_j has an activity count, incremented when q ≥ c_j and also during a hangover of H = 0.2 s. The effective hangover is a little longer than H because of the smoothing. The smoothing keeps brief noise pulses from triggering the hangover, and the hangover counts short structural pauses as active speech.
  - Thresholds: successive thresholds should step by no more than a factor of 2; Kabal's examples use 1, 2, ..., 16384. Interpolation is linear on a log-log scale.
  - Margin: M = 15.9 dB (m = 38.9). This is a 15 dB speech/noise rule of thumb plus 0.9 dB for the mean-absolute versus RMS difference of a sinusoid.
  - Listeners perceive a pause for gaps of about 350–400 ms or longer.
  - The method is computed retrospectively; the activity function for the whole signal must exist first.
  - Smoothed envelope values average about 5–6 dB below the RMS level.
  — [Kabal 1999](https://www.mmsp.ece.mcgill.ca/Documents/Reports/1999/KabalR1999.pdf); [ITU-T P.56 (in force, 12/2011)](https://www.itu.int/rec/T-REC-P.56)
- [PAPER] (snippet) P.56 active-level estimation is accurate above roughly 15 dB SNR, with larger errors in noisier conditions. — [Dionelis, Imperial College, 2016](https://spiral.imperial.ac.uk/bitstream/10044/1/41396/2/Dionelis2016.pdf)
- [PAPER/source code: WebRTC VAD] Noise model means and variances are updated only on frames the likelihood test classifies as non-speech, with update constant kNoiseUpdateConst = 655 (Q15) and a long-term correction kBackEta = 154 (Q8). Speech model parameters are updated only on speech frames, with kSpeechUpdateConst = 6554 (Q15). No update or scoring happens unless total frame power exceeds kMinEnergy. — [WebRTC vad_core.c (Debian mirror)](https://sources.debian.org/src/webrtc-audio-processing/1.3-3/webrtc/common_audio/vad/vad_core.c)
- [STANDARD via secondary] (snippet) G.729 Annex B keeps running averages of the background-noise characteristics and updates them only in background noise, not during speech. While the frame count is below 32, the long-term averages are initialised and the VAD decision is forced to 1 if frame energy exceeds 21 dB. — [US patent 7031916 text](https://patents.google.com/patent/US7031916); [MathWorks G.729 VAD example](https://www.mathworks.com/help/dsp/ug/g-729-voice-activity-detection.html). Primary description (not re-verified): A. Benyassine et al., "ITU-T Recommendation G.729 Annex B: a silence compression scheme...," *IEEE Communications Magazine* 35(9):64–73, 1997.
- [PAPER: Moattar & Homayounpour 2009] The minimum energy is initialised from the first 30 frames and then updated as a running average over frames classified as silence; the energy threshold is recomputed from it. — [EUSIPCO 2009 PDF](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2009/contents/papers/1569192958.pdf)
- [VENDOR DOC] Q-SYS Gating Automatic Mic Mixer:
  - Noise-floor tracking follows steady or slowly changing noise such as equipment fans and HVAC.
  - A channel opens only when its signal exceeds the tracked floor by "Threshold Level Above Noise", adjustable 0–50 dB.
  - Hold is 0–10 s and depth 0–20 dB.
  - No tracker time constants are documented.
  — [Q-SYS Help, Gating Automatic Mic Mixer](https://help.qsys.com/content/Schematic_Library/auto_mixer_gating_adaptive.htm)
- [PAPER] (not re-verified; bibliographic pointers only) Other trackers worth knowing:
  - G. Doblinger, "Computationally efficient speech enhancement by spectral minima tracking in subbands," Proc. EUROSPEECH 1995: continuous minimum tracking with no window buffer.
  - H. G. Hirsch & C. Ehrlicher, "Noise estimation techniques for robust speech recognition," Proc. IEEE ICASSP 1995: histogram and threshold-weighted averaging.
  - V. Stahl, A. Fischer & R. Bippus, "Quantile based noise estimation for spectral subtraction and Wiener filtering," Proc. IEEE ICASSP 2000.
  - S. Rangachari & P. Loizou, "A noise-estimation algorithm for highly non-stationary environments," *Speech Communication* 48(2):220–231, 2006.
  - T. Gerkmann & R. C. Hendriks, "Unbiased MMSE-based noise power estimation with low complexity and low tracking delay," *IEEE Trans. Audio Speech Lang. Process.* 20(4):1383–1393, 2012 ([record](https://www.inf.uni-hamburg.de/en/inst/ab/sp/publications/taslp12noisepsd.html)).
  - Survey: P. C. Loizou, *Speech Enhancement: Theory and Practice*, CRC Press, 2nd ed. 2013, noise-estimation chapter.
- [ESTABLISHED] The short-term energy of band-limited Gaussian noise (bandwidth B, integration time T) follows a scaled chi-square distribution with ν ≈ 2BT degrees of freedom. Its standard deviation in dB is about 4.34·sqrt(2/ν). Example (derived): a 1 kHz band with 10 ms frames has ν ≈ 20, giving σ ≈ 1.4 dB. Wider bands and longer frames give lower spread.

### Inferences
- [HYPOTHESIS] ZYGOTE should not run a full per-bin spectral MS or IMCRA in the audio thread. A small-band hybrid (6 to 8 IIR bands, 10 ms frames) is enough:
  1. A minimum-statistics-lite sub-window minimum buffer (no VAD needed).
  2. VAD-gated slow averaging that freezes during speech, holdover and tails, following the WebRTC and G.729B precedent.
  3. A stale-timeout rule that falls back to the bias-compensated minimum, so the frozen estimate cannot deadlock.
- [Derived] Trouvain et al. 2020 (Section 5) report 16.4–22.4 pauses per minute in read and spontaneous German speech, a mean pause spacing of about 2.7–3.7 s. A 1.5–2 s minimum-search window can therefore fall entirely inside continuous speech, where the minimum reflects stop closures and short pauses, biased upward by speech and reverberation. This supports freezing the noise update during speech and capping how much the minimum may raise the floor.
- [Derived, order of magnitude only] WebRTC's noise update constant 655/32768 ≈ 0.02 per frame implies an adaptation scale of about 50 frames, about 0.5 s at 10 ms frames. The real update is a GMM mean update, not a pure one-pole filter. The speech-model constant (≈0.2) adapts about 10 times faster.
- [HYPOTHESIS] A causal P.56-like "active speech level" A can be approximated over a sliding window, for example the last 10–30 s. Use the 30 ms double-exponential envelope with a 0.2 s hangover, and find the level where activity-weighted level minus threshold equals 15.9 dB. Even simpler: take the energy average of VAD-active frames. The gap between A and the floor N gives an SNR estimate for confidence and for automatic threshold limits.
- [HYPOTHESIS] Calibrate the bias factor B offline for ZYGOTE's own smoothing constant and window length. Run stationary white and pink noise through the tracker, store the mean ratio of true power to tracked minimum, and document it as a measured constant (Martin 2006: bias depends on smoothing and window).
- [HYPOTHESIS] A confidence measure can combine three factors:
  - age since the last valid noise update;
  - stationarity: the measured dB spread of noise frames compared with the chi-square expectation σ ≈ 4.34·sqrt(2/ν);
  - separation: the active-level-to-floor distance compared with the P.56 margin of 15.9 dB.

### Gaps
- The specific parameters in Martin 2001 were not verified: window length D, sub-window count U and length V, maximum smoothing α_max, and the bias table. The full paper is paywalled and the search snippets did not include them.
- IMCRA Table I values (smoothing constants, β, thresholds) were not extractable.
- MCRA parameters were not verified; the server timed out.
- No public documentation of time constants was found for any commercial noise-floor-relative gate. Q-SYS documents behaviour but not the tracker design.

---

## 4. Cheap deterministic speech/activity cues and classic VADs; failure modes

### Takeaway
Every classic VAD (Rabiner–Sambur 1975, P.56, G.729B, WebRTC) is built on energy relative to an adaptive floor, with hysteresis and hangover. Cheap secondary cues add robustness:
- zero-crossing rate or high-band energy, for weak fricatives;
- spectral flatness, for noisiness;
- per-band energy and likelihood ratios;
- envelope modulation at syllable rate, where speech peaks near 4–5 Hz and music near 1–2 Hz.

All of these fail in predictable conditions: low SNR, whisper and breath (both noise-like), music, reverberation (smears modulation) and background talkers (speech-like).

### Cited Findings
- [PAPER: Rabiner & Sambur 1975] (secondary sources) L. R. Rabiner & M. R. Sambur, "An algorithm for determining the endpoints of isolated utterances," *Bell Syst. Tech. J.* 54(2):297–315, 1975. The method uses short-time energy and zero-crossing rate (ZCR) with adaptive thresholds.
  - IMN is the mean silence energy and IMX the peak energy.
  - I1 = IMN + 0.03·(IMX - IMN), I2 = 4·IMN, ITL = min(I1, I2), ITU = 5·ITL.
  - ZCR threshold IZCT: a fixed 25 crossings per 10 ms at 10 kHz in a MATLAB implementation.
  - Energy gives coarse endpoints. ZCR is then checked over the 250 ms before the start point and after the end point, to capture weak unvoiced sounds. An endpoint moves outward when ZCR exceeds IZCT in at least 3 intervals.
  — [Columbia/Sheffield MAD endpoint-detection notes](https://www.ee.columbia.edu/~dpwe/classes/e6820-2001-01/matlab/MAD/epd/epd.htm); [epdStats.m](https://www.ee.columbia.edu/~dpwe/classes/e6820-2001-01/matlab/MAD/epd/epdStats.m) (snippets)
- [Derived] 25 crossings per 10 ms is 2500 crossings per second, the ZCR of a 1250 Hz sinusoid. Frames above it are dominated by high-frequency, noise-like energy such as fricatives.
- [PAPER/source code: WebRTC VAD] (verified in source)
  - Features: log energy (10·log10, Q4) in six bands: 80–250, 250–500, 500–1000, 1000–2000, 2000–3000 and 3000–4000 Hz.
  - Models: two-Gaussian mixtures per band for speech and for noise.
  - Decision: per-band (local) and weighted global log-likelihood-ratio tests, with band weights 6, 8, 10, 12, 14, 16.
  - Frames: 10, 20 or 30 ms. Input at 16, 32 or 48 kHz is resampled to 8 kHz.
  - Modes: 0 to 3. Mode 0 thresholds are local {24, 21, 24} and global {57, 48, 57}; mode 3 thresholds are local {94, 94, 94} and global {1100, 1050, 1100}.
  - Hangover: after more than 6 consecutive speech frames, the overhang uses kOverHangMax2, otherwise kOverHangMax1. In mode 0 these are {14, 7, 5} and {8, 4, 3} frames for 10/20/30 ms frames; in modes 2–3 they are {9, 5, 3} and {6, 3, 2}.
  — [vad_filterbank.h](https://sources.debian.org/src/webrtc-audio-processing/1.3-3/webrtc/common_audio/vad/vad_filterbank.h); [vad_core.c](https://sources.debian.org/src/webrtc-audio-processing/1.3-3/webrtc/common_audio/vad/vad_core.c)
- [Derived] WebRTC hangover in time, mode 0: 80 ms (short runs) or 140 ms (runs over 60 ms) with 10 ms frames; 80 or 140 ms with 20 ms frames; 90 or 150 ms with 30 ms frames. In aggressive modes: 60 or 90 ms, 60 or 100 ms, and 60 or 90 ms. The hangover is longer after longer speech runs.
- [STANDARD via secondary] (snippet) The G.729 Annex B VAD runs on 10 ms frames (80 samples at 8 kHz).
  - Features: full-band energy, low-band energy, line spectral frequencies and zero-crossing rate.
  - Each is turned into a difference from running background-noise averages: spectral distortion, energy difference, low-band energy difference and ZCR difference.
  - The decision is smoothed using energy and the decisions of neighbouring past frames.
  — [MathWorks G.729 VAD](https://www.mathworks.com/help/dsp/ug/g-729-voice-activity-detection.html); [US7031916](https://patents.google.com/patent/US7031916)
- [PAPER: Sohn, Kim & Sung 1999] (not re-verified) A likelihood-ratio test on DFT bins under a Gaussian statistical model, with decision-directed a-priori SNR estimation and a hangover scheme based on a hidden Markov model. J. Sohn, N. S. Kim & W. Sung, "A statistical model-based voice activity detection," *IEEE Signal Process. Lett.* 6(1):1–3, 1999.
- [PAPER: Moattar & Homayounpour 2009] M. H. Moattar & M. M. Homayounpour, "A simple but efficient real-time voice activity detection algorithm," Proc. 17th EUSIPCO, Glasgow, 2009. Full text extracted.
  - Frames: 10 ms, no overlap.
  - Features: short-term energy E, most dominant frequency F, and spectral flatness SFM_dB = 10·log10(Gm/Am), the geometric over the arithmetic mean of the magnitude spectrum.
  - Primary thresholds: energy 40, F 185 Hz, SFM 5. Feature minima come from the first 30 frames, which are assumed to include silence.
  - A frame counts as speech when more than one feature passes its test.
  - Silence runs shorter than 10 frames and speech runs shorter than 5 frames are ignored.
  - Reported accuracy: 97.45% on clean speech, 84.74% averaged over the noisy test set, and 70.49% in one -5 dB SNR condition.
  — [EUSIPCO 2009 PDF](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2009/contents/papers/1569192958.pdf)
- [PAPER: Ding et al. 2017] The temporal modulation spectrum of speech peaks near 5 Hz; the preprint reports 4–5 Hz, consistent across 9 languages. Music peaks near 2 Hz, with a broad 1–2 Hz peak (rock nearer 2–3 Hz). Modulation alone separated speech from music with high accuracy in the preprint. — [Ding et al., "Temporal modulations in speech and music," Neurosci. Biobehav. Rev. 2017 (PubMed 28212857)](https://read.qxmd.com/read/28212857/temporal-modulations-in-speech-and-music); [bioRxiv preprint 059683](https://www.biorxiv.org/content/10.1101/059683v1.full-text)
- [PAPER] (secondary) Ruinskiy & Lavner's breath detector combines MFCCs, short-time energy, ZCR, spectral slope and duration. It reports 97.6% precision and 95.7% recall, and a minimum breath duration of about 75 ms. Primary reference (not re-verified): D. Ruinskiy & Y. Lavner, "An effective algorithm for automatic detection and exact demarcation of breath sounds in speech and song signals," *IEEE Trans. Audio Speech Lang. Process.* 15(3):838–850, 2007. — [arXiv 1602.07767 (review citing it)](https://arxiv.org/pdf/1602.07767)
- [VENDOR DOC] iZotope RX Breath Control:
  - RX 9 docs say it analyses breaths regardless of level, unlike a threshold-based process.
  - Target mode (RX 6 docs) reduces detected breaths only down to a target level, so quiet breaths may be left alone. Gain mode reduces every detected breath by a fixed amount.
  - Secondary coverage says RX 12 rebuilt the module with neural networks. That is ML, so it is a reference only.
  — [RX 9 Breath Control](https://s3.amazonaws.com/izotopedownloads/docs/rx9/en/breath-control/index.html); [RX 6 Breath Control](https://s3.amazonaws.com/izotopedownloads/docs/rx6/18-breath-control/index.html); [RX 12 article (secondary)](https://www.podcastvideos.com/articles/izotope-rx-12-breath-control-module-update/)
- [ESTABLISHED; PAPER: Houtgast & Steeneken] (not re-verified) Exponential reverberation reduces envelope modulation depth by m(F) = [1 + (2πF·T60/13.8)^2]^(-1/2). Derived examples at F = 4 Hz: m ≈ 0.74 for T60 = 0.5 s and m ≈ 0.48 for T60 = 1 s. — T. Houtgast & H. J. M. Steeneken, "A review of the MTF concept in room acoustics and its use for estimating speech intelligibility in auditoria," *J. Acoust. Soc. Am.* 77(3):1069–1077, 1985.
- [PAPER] P.56 accuracy degrades below about 15 dB SNR (snippet); see Section 3. — [Dionelis 2016](https://spiral.imperial.ac.uk/bitstream/10044/1/41396/2/Dionelis2016.pdf)

### Inferences
- [HYPOTHESIS] Use frame-level cues (10 ms) to modulate confidence, freeze the floor tracker and validate tails. Do not use them for sample-accurate gate opening, which needs the fast detector plus lookahead. Syllable-rate modulation needs at least about 0.5 s of history, so it is useless for onsets but fine for slow decisions such as "this stretch is speech-like, so freeze the floor".
- [HYPOTHESIS] Singing and sustained notes have weaker syllable-rate modulation and look more like music (around 2 Hz). In a "Singing" or "Instrument" preset, a missing 4–5 Hz modulation must never count as evidence of noise.
- [HYPOTHESIS] Breath, whisper and voiceless fricatives are all noise-like (high spectral flatness, high-frequency energy, high ZCR). They are better separated by context than by spectrum:
  - Breaths occur in pauses, last about 200–600 ms and sit about 16–29 dB below speech (Section 5).
  - Fricatives are attached to voiced segments and are shorter.
  - Whisper is long and modulated at syllable rate, but has no voicing.
  - None of these rules has been validated.
- [HYPOTHESIS] Babble and background talkers defeat every cue listed here, since they are speech-like in modulation, spectrum and ZCR. Only level separation (threshold relative to the main talker's active level) or a user key filter can help.

### Gaps
- No quantitative comparison of these cheap cues on podcast or home-studio material was found.
- No acoustic data on whisper levels or durations was collected.
- No published deterministic breath-versus-fricative classifier with reported accuracy was found beyond Ruinskiy & Lavner, which was seen only through secondary sources.

---

## 5. Acoustics relevant to tails: weak consonants, speech offsets, breaths, reverberation, instrument decays

### Takeaway
- Weak speech sounds sit about 30–33 dB below the strongest vowels (Sacia & Beck 1926).
- Inbreath noises mostly last 200–600 ms and sit 16–29 dB below the surrounding speech (Trouvain et al. 2020).
- Reverberant energy decays at 60/T60 dB/s. Furnished domestic rooms were long taken to average about 0.5 s and are now lower; a treated room can measure about 0.16 s.

A gate threshold placed just above the noise floor can therefore sit above weak final consonants and breaths in a 30–40 dB SNR recording. A release faster than the room decay truncates audible tails.

### Cited Findings
- [PAPER: Sacia & Beck 1926] Relative power of English speech sounds, in arbitrary units:
  - Conversational mean power: strongest "aw" (talk) 1870, weakest "v" (vat) 1, a ratio of about 1870:1, or about 32.7 dB (derived).
  - Normal peak power: strongest "a" (tap) 2170, weakest "th" (thin) 1, about 33.4 dB (derived).
  - The source is OCR text: the phonetic-symbol column is partly garbled, but the key words are legible.
  — [C. F. Sacia & C. J. Beck, "The Power of Fundamental Speech Sounds," Bell Syst. Tech. J. 5(3):393–403, 1926 (OCR text)](https://archive.org/stream/bstj5-3-393/bstj5-3-393_djvu.txt)
- [PAPER: Trouvain, Werner & Möbius 2020] "An acoustic analysis of inbreath noises in read and spontaneous speech," Proc. Speech Prosody 2020, Tokyo. Four German corpora (two read, two spontaneous), 20 speakers, 60 s samples. Full text extracted.
  - Mean inbreath-noise duration (SD): 291 (112), 418 (89), 408 (114) and 441 (229) ms. Most fall between 200 and 600 ms, with a weak correlation to pause duration.
  - Mean intensity of the inbreath relative to speech in the 2 s before and after: 29 (5), 28 (2), 28 (4) and 16 (8) dB lower. Aspiration noise of voiceless stops is 13, 9, 10 and 7 dB lower.
  - Pauses per minute: 16.4, 22.4, 19.0 and 16.6, with extremes of 10 and 32. Breath noises per minute: 13.6, 16.8, 9.0 and 10.8.
  - Most so-called "silent" pauses actually contain breath noises.
  - The silent edges around a breath vary between about 23 and 96 ms.
  — [Trouvain et al. 2020 (PDF)](https://www.coli.uni-saarland.de/~moebius/documents/trouvain_etal_sp2020.pdf)
- [PAPER] Trouvain et al. 2020 also summarise earlier work: the aspiration phase of voiceless stop releases is short, rarely over about 60 ms, and much more intense than breath noise. — same source.
- [STANDARD via PAPER: Kabal 1999] Gaps of about 350–400 ms or longer are heard as pauses. Shorter structural pauses count as part of active speech. — [Kabal 1999](https://www.mmsp.ece.mcgill.ca/Documents/Reports/1999/KabalR1999.pdf)
- [PAPER] (snippet) British living rooms were long assumed to average about 0.5 s reverberation, based on early-1960s measurements (Perkin et al.). Current furnished rooms measure well below that. Carpets, curtains and upholstered chairs dominate mid- and high-frequency absorption. A full fetch of this paper failed (HTTP 404). — [M. Burgess, IOA paper on reverberation times in British living rooms](https://www.ioa.org.uk/system/files/publications/M%20BURGESS%20THE%20EFFECTS%20OF%20CURRENT%20REVERBERATION%20TIMES%20IN%20BRITISH%20LIVING%20ROOMS.pdf)
- [PAPER] (snippet) The SoundCam dataset measured a mean RT60 of 1.121 s for one living room and 0.158 s for an acoustically treated room. Room dimensions are not given in the snippet. — [SoundCam, arXiv 2311.03517](https://arxiv.org/pdf/2311.03517)
- [PAPER] (snippet) In domestic rooms, reverberation time rises at low frequencies because of standing waves (room modes). — [P. Mapp, IOA, acoustics of domestic listening rooms](https://www.ioa.org.uk/system/files/publications/P%20MAPP%20THE%20ACOUSTICS%20OF%20DOMESTIC%20LISTENING%20ROOMS%20AND%20THEIR%20INFLUENCE%20ON%20SOUND%20REPRODUCTION.pdf)
- [STANDARD] (not re-verified) EBU Tech 3276 (also ITU-R BS.1116) sets a nominal reverberation time for reference listening rooms of T_m = 0.25·(V/V0)^(1/3) s, with V0 = 100 m³. — [EBU Tech 3276](https://tech.ebu.ch/docs/tech/tech3276.pdf)
- [ESTABLISHED] By definition, T60 is the time for a 60 dB decay, so the decay rate is 60/T60 dB/s.
- [PAPER: Terrell et al. 2010] Gating with fast settings visibly shortens a kick drum's natural decay; this is an instrument example of tail truncation. — [Terrell 2010](https://joshreiss.github.io/documents/2010/TerrellReissSandler-AutomaticNoiseGateSettingsforDrumRecordingsContainingBleed.pdf)
- [PAPER] (not re-verified; reading pointer) D. H. Klatt, "Linguistic uses of segmental duration in English: acoustic and perceptual evidence," *J. Acoust. Soc. Am.* 59(5):1208–1221, 1976. Covers phrase-final lengthening and segment durations.

### Inferences
- [Derived] A reverberant tail starting ΔL dB above the noise floor stays above the floor for t = T60·ΔL/60.
  - With ΔL = 40 dB: 0.067 s for T60 = 0.1 s; 0.2 s for 0.3 s; 0.33 s for 0.5 s; 0.75 s for 1.12 s.
  - Equivalent decay rates: 600, 200, 120 and 54 dB/s.
  - A gate release faster than these rates truncates audible tail. A release slower than these rates lets noise trail after the tail.
- [Derived, approximate because peak and mean power measures are mixed] Suppose the strongest vowels peak around -20 dBFS and the weakest consonants sit about 30–33 dB below them, around -50 to -53 dBFS.
  - With a floor at -65 dBFS, weak consonants are about 12–15 dB above the floor. They survive a threshold at floor + 10 dB, but only barely, and they disappear once hysteresis lowers the closing threshold relative to opening.
  - With a floor at -55 dBFS (a typical home-studio situation), weak consonants sit at or below floor + 10 dB, so a plain gate cuts them. This is why ZYGOTE needs Vocal Tail Preservation logic rather than a fixed threshold.
- [Derived] Breaths at 16–29 dB below speech lie between the floor and speech in any recording with more than about 30 dB SNR. A fixed-threshold gate opens on loud breaths and cuts quiet ones unpredictably. Treat breaths as a separate class with their own depth setting.
- [HYPOTHESIS] Inbreath durations (means 291–441 ms) exceed typical gate hold times (Section 1). Without breath logic, a breath causes a full open-hold-close cycle, heard as pumping noise. A cap of about 400 ms on tail preservation is roughly the perceived-pause threshold (350–400 ms).

### Gaps
- No verified quantitative data was found on word-final consonant duration and level relative to the preceding vowel (final /f/, /θ/, /s/, /t/ releases, final creak). Suggested sources: Klatt 1976; Jongman, Wayland & Wong 2000 (*J. Acoust. Soc. Am.* 108(3), fricative acoustics; not consulted).
- No reliable published T60 figure for vocal booths or home studios was found. Only one dataset's treated room (0.158 s) and living-room data are available.
- No instrument decay data (drums, guitar, piano) with sources was collected.

---

## 6. Adaptive hold and release strategies; published evaluations of gating artefacts

### Takeaway
Documented precedents exist for:
- program-dependent release (two release time constants; vendor "Auto" release);
- hangover that depends on how long speech lasted (WebRTC);
- fixed hangover with envelope smoothing (P.56);
- endpoint extension driven by ZCR, to keep weak fricatives (Rabiner–Sambur);
- thresholds relative to the noise floor (Q-SYS);
- automatic gate parameter optimisation that minimises artefacts (Terrell et al.).

I found no published algorithm that explicitly keeps a gate open while the envelope decays coherently, and no perceptual study of gate artefacts on speech. That part of ZYGOTE's design is original and must be validated by measurement and listening.

### Cited Findings
- [PAPER: Giannoulis 2012] Program-dependent ("auto") release in analog compressors combines two release time constants (SSL example). — [Giannoulis 2012](https://joshreiss.github.io/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf)
- [VENDOR DOC] Steinberg Gate Auto release picks a release to suit the material (snippet). FabFilter describes Pro-G's attack and release as program-dependent. — [Steinberg](https://steinberg.help/nuendo_plugin_reference/v11/en/_shared/topics/plug_ref/gate_r.html); [FabFilter](https://www.fabfilter.com/help/pro-g/using/timecontrols)
- [Source code: WebRTC VAD] The hangover length depends on the preceding speech run. After more than 6 consecutive speech frames the longer overhang applies, for example 14 frames versus 8 in mode 0 with 10 ms frames. — [vad_core.c](https://sources.debian.org/src/webrtc-audio-processing/1.3-3/webrtc/common_audio/vad/vad_core.c)
- [STANDARD via Kabal] P.56 uses a 0.2 s hangover on a 30 ms double-exponential envelope. The smoothing keeps isolated noise pulses from triggering the hangover. — [Kabal 1999](https://www.mmsp.ece.mcgill.ca/Documents/Reports/1999/KabalR1999.pdf)
- [PAPER: Rabiner & Sambur 1975] Endpoints extend by up to 250 ms when ZCR indicates weak unvoiced energy (secondary sources). — [MAD epd notes](https://www.ee.columbia.edu/~dpwe/classes/e6820-2001-01/matlab/MAD/epd/epd.htm)
- [PAPER: Moattar & Homayounpour 2009] Minimum-duration smoothing ignores silence runs under 100 ms and speech runs under 50 ms. — [EUSIPCO 2009](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2009/contents/papers/1569192958.pdf)
- [VENDOR DOC] Q-SYS: threshold relative to the tracked noise floor (0–50 dB), hold 0–10 s, and "Last Mic On" keeps the last-used microphone open until another exceeds threshold. — [Q-SYS Help](https://help.qsys.com/content/Schematic_Library/auto_mixer_gating_adaptive.htm)
- [VENDOR DOC] (snippet) In the Shure MXA910 Gating automix mode, off-attenuation is fixed at -20 dB per channel. Hold time is how long a channel stays open after its level falls below the gate threshold. — [Shure MXA910 manual, Automix modes](https://www.manualslib.com/manual/1616130/Shure-Mxa910.html?page=43)
- [PAPER: Terrell et al. 2010] Evaluation was objective only: signal-to-artefact ratio against a clean reference, on kick drum with synthetic bleed, offline. The authors observed step changes in optimal threshold and release, and suggested optimising the parameters jointly. — [Terrell 2010](https://joshreiss.github.io/documents/2010/TerrellReissSandler-AutomaticNoiseGateSettingsforDrumRecordingsContainingBleed.pdf)
- [VENDOR DOC] iZotope RX Breath Control Target mode reduces breaths only when they exceed a target level. This is a documented precedent for "attenuate to a level, not by a fixed amount" for breaths (the RX 12 version uses ML; reference only). — [RX 6 docs](https://s3.amazonaws.com/izotopedownloads/docs/rx6/18-breath-control/index.html)

### Inferences
- [HYPOTHESIS] A defensible deterministic synthesis for ZYGOTE combines five pieces:
  1. Hold length that grows with the length of the preceding activity (WebRTC precedent).
  2. Extension while high-band or ZCR evidence of a weak fricative persists, capped at 250 ms (Rabiner–Sambur precedent).
  3. Continuation while the smoothed envelope decays monotonically at an acoustically plausible rate (new).
  4. Termination when the envelope reaches floor + a small margin (Q-SYS-style relative threshold).
  5. A hard maximum, so the gate can never stick open.
  Every part is causal and explainable, and each can be measured separately.
- [HYPOTHESIS] "Decay-matched release": once preservation ends, close no faster than the measured natural decay slope, so the closing extends the room's decay instead of steepening it.

### Gaps
- No perceptual or listening-test study of gate artefacts on speech was found: truncated consonants, breath pumping, noise modulation.
- No published adaptive-hold algorithm based on envelope-decay coherence was found.
- How vendors implement "Auto" release is undocumented, as expected for proprietary products.

---

## 7. Commercial gates and expanders: what is publicly documented

### Takeaway
Public documentation covers controls, not algorithms. Common features: lookahead (0–10 ms), hysteresis (explicit in Logic and Ableton, built into FabFilter styles, "time hysteresis" via hold in Sonnox), sidechain key filters, peak/RMS detector choice (Steinberg), flip/inverted gating (Ableton), MIDI triggering (FabFilter), automatic release (Steinberg), and noise-floor-relative thresholds (Q-SYS, an installed-sound product rather than a plug-in). None of these documents how decisions are made beyond threshold, hysteresis and hold.

### Cited Findings
| Product | Publicly documented features (paraphrased) | Source |
|---|---|---|
| FabFilter Pro-G [VENDOR DOC] | Threshold; ratio (1:1 = none; above about 5:1 behaves like a gate); Range/"floor" (max reduction); attack/hold/release (program-dependent); lookahead up to 10 ms (10 ms latency; 0 latency when off with no oversampling); MIDI note trigger; expert mode and external side chain (navigation only); built-in tuned hysteresis per style and hold up to 250 ms (snippets) | [Dynamics](https://www.fabfilter.com/help/pro-g/using/dynamiccontrols), [Time](https://www.fabfilter.com/help/pro-g/using/timecontrols), [manual PDF](https://www.fabfilter.com/help/ffprog-manual.pdf) |
| Apple Logic Pro Noise Gate [VENDOR DOC] | Threshold, Reduction, Attack, Hold, Release, Hysteresis (dB gap between open and close thresholds), Lookahead, side-chain High/Low Cut, Monitor | [Apple](https://help.apple.com/logicpro-effects/mac/10.2/en.lproj/lgcef1bececd.html) |
| Ableton Gate [VENDOR DOC] | Threshold, Return (hysteresis), Attack (short can click), Hold, Release, Floor (-inf to 0 dB), Lookahead 0/1/10 ms, Flip, external sidechain (gain; dry/wet trigger mix from 0% = own input to 100% = sidechain) with sidechain EQ | [Ableton](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/) |
| Steinberg Gate [VENDOR DOC] (snippet) | Range (-inf = fully shut), Hold 0–2000 ms, Release 10–1000 ms or Auto, Analysis 0 (peak) to 100 (RMS), Live mode (no look-ahead, zero latency), side-chain filter | [Steinberg](https://steinberg.help/nuendo_plugin_reference/v11/en/_shared/topics/plug_ref/gate_r.html) |
| Sonnox Oxford Dynamics [VENDOR DOC] | Gate: threshold -80 to 0 dB, range 0 to -80 dB, attack from 5 µs to 26 ms, hold 10 ms to 10 s, release 7.8 to 519 ms. Expander: threshold -60 to 0 dB, attack 0.26 to 104 ms. Hold as "time hysteresis". Sidechain EQ: LF 20 Hz–1 kHz, HF 500 Hz–20 kHz, Q 0.5–16 or shelf, ±20 dB | [manual p. 47](https://www.manualsdir.com/manuals/741872/sonnox-oxford-dynamics.html?page=47), [p. 32](https://www.manualsdir.com/manuals/741872/sonnox-oxford-dynamics.html?page=32) |
| Q-SYS Gating Automixer [VENDOR DOC] | Threshold above a tracked noise floor (0–50 dB), noise-floor tracking for fans and HVAC, hold 0–10 s, depth 0–20 dB, Last Mic On | [Q-SYS](https://help.qsys.com/content/Schematic_Library/auto_mixer_gating_adaptive.htm) |
| Shure MXA910 Gating mode [VENDOR DOC] (snippet) | Fixed -20 dB off-attenuation, hold time, gating sensitivity | [manual](https://www.manualslib.com/manual/1616130/Shure-Mxa910.html?page=43) |
| iZotope RX Breath Control [VENDOR DOC] | Level-independent breath detection; Target mode (reduce only down to a level) and Gain mode (fixed reduction); Sensitivity; ML-based in RX 12 (secondary) | [RX 9](https://s3.amazonaws.com/izotopedownloads/docs/rx9/en/breath-control/index.html), [RX 6](https://s3.amazonaws.com/izotopedownloads/docs/rx6/18-breath-control/index.html) |

### Inferences
- [HYPOTHESIS] ZYGOTE's documented differentiators would be:
  - a noise-floor-relative threshold, with a visible confidence value, in a plug-in rather than only in automixers;
  - explicit, separately adjustable tail-preservation and breath-depth logic;
  - published, measurable definitions of every state and time constant.
  None of these appear in the public documentation reviewed. That says nothing about proprietary internals.
- [HYPOTHESIS] A user-facing peak/RMS detector blend (Steinberg precedent) and a key filter (Logic, Steinberg, Ableton, Sonnox precedents) are expected baseline features.

### Gaps
- Waves C1 (gate/expander modes), DMG Audio gates or expanders, Drawmer gate plug-ins, and gate-like tools in iZotope RX and Neutron other than Breath Control were not checked.
- Ducking and "upward" modes were not checked in Pro-G (style list unverified).

---

## Implications for ZYGOTE GATE

Everything below is [HYPOTHESIS] unless a source is named. The numbers are proposed defaults to be checked by the measurement protocol, not validated results.

### A. Signal flow and detectors
1. **Sidechain:** s[n] is the stereo-linked key, max(|xL|, |xR|) for peak paths and the mean of channel powers for RMS paths. One shared gain is applied to both channels, to keep the image stable (spec rule 12). Default sidechain processing is an 80 Hz high-pass (the WebRTC lowest band edge) plus an optional user key filter (Logic, Steinberg, Ableton and Sonnox precedents). The detector reads the undelayed sidechain; the audio path is delayed by the lookahead L.
2. **Three detectors:**
   - Fast peak level `L_pk` (dB): smooth branching peak detector on |s| with τ_A ≈ 0.2 ms and τ_R ≈ 15 ms, converted to dB. Used for sample-accurate open/close decisions.
   - P.56-style envelope `L_q` (dB): double first-order smoothing of |s| with T = 30 ms (Kabal Eq. 1). Used for decay slope, tail decisions and active-level estimation. At 48 kHz, g = exp(-1/(0.03·48000)) ≈ 0.999306 (derived).
   - RMS level `L_rms` (dB): one-pole on s² with τ = 5–10 ms. Used for the expander, with an optional peak/RMS blend (Steinberg precedent).
3. **Frame features** every 10 ms (WebRTC, G.729B and Moattar all use 10 ms frames). These come from an allocation-free IIR band bank with energy accumulators: 80–250, 250–500, 500–1k, 1–2k Hz (WebRTC edges), then 2–4k, 4–8k and 8–16k Hz (extended, since sibilant and breath energy extends above WebRTC's 4 kHz limit). Per frame k and band b:
   - `E_b(k)` in dB;
   - band SNR `SNR_b(k) = E_b(k) - N_b(k-1)`;
   - weighted global SNR `S(k) = Σ w_b·max(0, SNR_b) / Σ w_b`, with WebRTC-like weights rising with frequency (6…16);
   - a coarse spectral flatness over bands (log of geometric over arithmetic mean of per-Hz band energies);
   - high-band ratio `R_hf = E_4–16k - E_80–1k` (dB), or ZCR as a cheap alternative (Rabiner–Sambur);
   - syllable-rate modulation index `M(k)`: energy of the 2–8 Hz band-passed `S(k)` trajectory over 0.5 s, normalised (Ding 2017 rationale; Houtgast reverberation caveat).
4. **Time-constant convention:** UI and docs give τ (the 63% definition) and also show 10–90% times = τ·ln 9 ≈ 2.2τ (Giannoulis Eq. 8). Every latency is reported to the host.

### B. Noise-floor tracker with freeze and confidence (per band, 10 ms frames)
```
P_b(k)  = mean(s_b^2) over frame k                                   // linear power
if P_b(k) < P_ABS_MIN (e.g. -110 dBFS): skip frame                   // digital silence / edits; WebRTC kMinEnergy precedent
S_b(k)  = a_s*S_b(k-1) + (1-a_s)*P_b(k),   a_s = 0.8 (~45 ms)       // hypothesis
Pmin_b  = min over D = U*V frames via U sub-window minima            // MS structure (Martin 2001); U=8, V=25 -> D=2.0 s (hypothesis)
isNoise = !vadActive(k) && gateState in {CLOSED, CLOSING_AT_FLOOR}
          && (k - k_lastActive) > 30 frames (0.3 s)                  // P.56 0.2 s hangover + margin
if isNoise:
    N_b(k) = N_b(k-1) + beta*(S_b(k) - N_b(k-1)),  beta = 0.02       // ~0.5 s; WebRTC 655/32768 precedent
    N_b(k) = min(N_b(k), N_b(k-1) * 10^(r_up*0.01/10)), r_up = 6 dB/s // upward slew limit (hypothesis)
    t_lastNoise_b = now
else:
    N_b(k) = N_b(k-1)                                                // freeze during speech, hold and tails
N_b(k) = min(N_b(k), Bcal * Pmin_b)                                  // can always fall to the bias-compensated minimum
if now - t_lastNoise_b > 5 s: N_b(k) = Bcal * Pmin_b                 // stale: break the VAD-freeze deadlock
```
- **Bcal:** measured offline for these a_s and D values on stationary white and pink noise, then stored and documented (Martin 2006: the bias depends on smoothing and window).
- **Why 5 s:** Trouvain et al. report a pause every 2.7–3.7 s on average, so the stale rule should rarely fire during normal speech while still catching permanent noise changes such as HVAC switching on.
- **Confidence C ∈ [0,1], the product of three factors:**
  - `c_age = exp(-(now - t_lastNoise)/10 s)`;
  - `c_stat = clip(1 - (σ_meas - σ_exp)/(2σ_exp), 0, 1)`, where σ_exp = 4.34·sqrt(2/ν), ν = 2·B_b·0.01 s (chi-square expectation) and σ_meas is the dB spread of recent noise frames;
  - `c_snr = clip((A - N - 6 dB)/(15.9 dB - 6 dB), 0, 1)`, where A is a causal P.56-like active speech level (Kabal/P.56 margin).
- **Initialisation:** for the first 0.5 s (50 frames; G.729B uses 32 frames to initialise its averages), C = 0 and all thresholds fall back to the user's absolute values.
- **Display:** show N_bb (the power sum of the bands) and C in the UI. Relative-threshold modes engage only when C ≥ 0.5.

### C. Activity and tail cues (deterministic)
- **VAD for freezing and confidence (not for opening):** active when S(k) ≥ 6 dB, inactive when S(k) < 3 dB (hysteresis). Hangover is 80 ms after short runs and 150 ms after runs longer than 60 ms (WebRTC-like). Minimum-duration smoothing: ignore active runs under 50 ms and inactive runs under 100 ms (Moattar precedent).
- **Weak-fricative cue:** `F(k) = SNR_HF(k) > 6 dB && R_hf(k) > +6 dB`, where HF is the 4–16 kHz band against its own floor. Valid only within 250 ms after the last above-threshold activity (Rabiner–Sambur 250 ms search precedent).
- **Coherent-decay cue**, evaluated every 1 ms on L_q with slope `σ(n) = (L_q(n) - L_q(n - 20 ms))/0.02 s` (dB/s):
  `D(n) = L_q > N_bb + Δtail && σ_max_decay ≤ σ(n) ≤ σ_min_decay && slopeConsistent`
  - σ between -600 and -15 dB/s corresponds to T60 from 0.1 to 4 s (60/T60, derived).
  - slopeConsistent means the last three 10 ms slope estimates agree within ±50%.
  - Δtail defaults to 4 dB.
- **Stationarity exit:** if |σ| < 10 dB/s for at least 60 ms while L_q < N_bb + 8 dB, the signal is noise-like (or a breath), not a decaying tail.
- **Breath candidate** (optional class): inactive by VAD; noise-like (high band flatness, R_hf high); level between N_bb + 6 dB and A - 12 dB; duration 150–700 ms; preceded by at least 100 ms below T_close. Breath ranges come from Trouvain et al. 2020: 200–600 ms, 16–29 dB below speech.

### D. Gate state machine with Vocal Tail Preservation
```
Thresholds (per 1 ms control tick):
  T_open  = (mode==RELATIVE && C>=0.5) ? max(T_abs, N_bb + Δopen) : T_abs      // Q-SYS-style relative threshold
  T_close = T_open - Hyst
States: CLOSED -> OPENING -> OPEN -> HOLD -> (TAIL) -> CLOSING -> CLOSED

CLOSED  : g = -Range.                    if L_pk >= T_open             -> OPENING
OPENING : raised-cosine ramp in LINEAR amplitude from g_start to 1 over t_att (≤ L).
          On completion -> OPEN. Decisions are deferred until open (no partial flutter).
OPEN    : g = 0 dB. run_len += dt.       if L_pk <  T_close            -> HOLD (t = 0)
HOLD    : g = 0 dB.                      if L_pk >= T_open             -> OPEN
          t_hold_eff = clamp(t_hold + 0.1*min(run_len, 1 s), t_hold, t_hold_max)    // WebRTC-like run dependence
          if t >= t_hold_eff:  (D(n) || F(n)) ? -> TAIL : -> CLOSING
TAIL    : g = g_tail (default 0 dB; user "tail depth" 0…-12 dB).
          if L_pk >= T_open -> OPEN
          if !(D(n) || F(n)) || stationarityExit || t_tail >= t_tail_max -> CLOSING
CLOSING : g_dB decreases LINEARLY IN dB at rate ρ toward -Range (exponential amplitude decay).
          ρ = max(ρ_min, min(ρ_user, ρ_decay))      // "decay-matched release"
              ρ_user = Range / t_rel ; ρ_decay = -σ at TAIL exit (or +inf if no tail) ; ρ_min = 20 dB/s
          if L_pk >= T_open -> OPENING from the current gain (no jump)
Breath (optional): if breath candidate -> target g_breath (default -8 dB, "Natural") instead of -Range.
```
**Rules:**
- **R1. Two-dimensional chatter immunity:** Hyst (level) plus t_hold (time). Never rely on one alone.
- **R2. Opening needs lookahead:** require t_att ≤ L. When L = 0 (Live mode), raise the minimum t_att to 0.5–1 ms and accept onset loss. This is documented, not hidden.
- **R3. Opening shape:** shape opening ramps in linear amplitude (raised cosine, Hann-edge fall-off of about -18 dB/oct versus -6 dB/oct for a step; Harris 1978). Closing ramps are dB-linear.
- **R4. Never close faster than the natural decay** while the tail is above N + Δtail (decay-matched release). Never keep a tail open longer than t_tail_max (no stuck-open states).
- **R5. Threshold sanity:** if A - N < Δopen + 6 dB, the gate cannot separate speech from floor reliably. The UI warns and recommends the expander or a gentler range.
- **R6. Tails at equal SNR:** the tail cues use band SNR against the tracked floor, never absolute levels. Tail behaviour is then the same at -50 dBFS and -20 dBFS input with the same SNR.

### E. Downward expander ("Dynamic Floor Management")
```
x   = L_rms (dB), optional peak/RMS blend
T_e = (mode==RELATIVE && C>=0.5) ? N_bb + Δe : T_e_abs
g_s = 0                                    if x >= T_e + W/2
    = (1 - R_e)(x - T_e - W/2)^2 / (2W)    if |x - T_e| < W/2
    = (R_e - 1)(x - T_e)                   if x <= T_e - W/2            // derived from Giannoulis Eq. (4)
g_c = -Rg + f(g_s + Rg)                    // quadratic range knee K, Section 2
gain smoothing in dB AFTER the gain computer (Giannoulis):
  if g_c > g_prev: τ = τ_att (opening, default 2 ms)
  else:            τ = τ_rel (closing, default 150 ms); τ_rel = ∞ while gateState ∈ {HOLD, TAIL} or VAD hangover is active
```
- **Constraint on Δe:** the floor-relative threshold must satisfy Δe ≤ (A - N) - W/2 - 3 dB, so speech at the active level never lands in the knee. If that is impossible (low SNR), lower Δe and the ratio, and show a warning.
- **Example (derived):** N = -60 dBFS, Δe = 12 dB, W = 10 dB, R_e = 2, Rg = 12 dB.
  - Noise at -60 dBFS sits 12 dB below T_e, so g = (2 - 1)(-12) = -12 dB (at the range limit).
  - Speech at A = -25 dBFS is 23 dB above T_e, so it is untouched.

### F. Ramps, lookahead, latency
- Lookahead choices: 0 (Live), 1, 5 (default) and 10 ms (vendor precedent 0/1/10 ms and ≤10 ms), plus a 20 ms "HQ/offline" option for weak word-initial fricatives. Latency equals L and is reported to the host.
- Gain is applied per sample, with the control state updated at least every 32 samples and interpolated per sample. No allocations or locks in the audio callback.

### G. Coordination between processors and with stereo
- **Combined gain:** `g_total_dB = max(min(g_gate_dB, g_exp_dB), -Range_total)`. The deepest attenuation wins; gains are never summed, so each module's range stays meaningful. The limiter (separate research) sits after the gate and expander.
- **Shared signals:** the gate state machine shares {state, tail flag, breath flag, N_bb, C, A} with the expander, which freezes its release during HOLD and TAIL. The floor tracker reads the gate state to decide when frames count as noise.

### H. Proposed defaults (to validate)
| Parameter | Default | Range | Basis |
|---|---|---|---|
| Gate threshold mode | Relative if C ≥ 0.5, else absolute | Absolute / Relative | Q-SYS relative threshold precedent |
| Δopen (above floor) | +10 dB | 0–50 dB | Q-SYS 0–50 dB range; Terrell: threshold just above noise peaks |
| Hysteresis | 6 dB | 0–20 dB | Logic/Ableton concept; the 6 dB value is unsourced lore (Section 1 Gaps) |
| Attack (opening) | 1 ms raised-cosine | 0.05–50 ms | Terrell optimum = 1 ms minimum; Sonnox/Steinberg ranges |
| Lookahead | 5 ms | 0/1/5/10/20 ms | Ableton 0/1/10; FabFilter ≤10 ms |
| Hold (base) | 40 ms | 0–2000 ms | Steinberg 0–2000 ms |
| Hold (run-adaptive max) | 150 ms | 0–500 ms | WebRTC 80–150 ms hangover |
| Tail max | 400 ms | 0–1000 ms | Kabal: 350–400 ms pause perception; T60-derived tail times |
| Δtail | 4 dB | 0–12 dB | hypothesis |
| Release (full range) | 120 ms (as a rate) | 5–2000 ms | Sonnox 7.8–519 ms; Steinberg 10–1000 ms |
| ρ_min (slowest close) | 20 dB/s | 5–100 dB/s | hypothesis |
| Gate range | -30 dB | 0 to -80 dB / -inf | Sonnox 0 to -80; Ableton -inf |
| Breath depth | -8 dB ("Natural") | 0 to -inf | Trouvain levels; RX target-mode precedent |
| Expander threshold | floor + 12 dB (relative) | -80–0 dBFS / 0–40 dB rel. | Section E |
| Expander ratio | 1:2 | 1:1–1:8 | FabFilter: above about 5:1 is gate-like |
| Expander knee | 10 dB | 0–24 dB | Giannoulis knee form |
| Expander range | 12 dB | 0–40 dB | hypothesis |
| Expander attack / release | 2 ms / 150 ms | 0.1–50 ms / 10–2000 ms | Sonnox EXP attack 0.26–104 ms |
| Floor window D | 2.0 s (8 × 25 × 10 ms) | 1–5 s | MS structure; pause statistics |
| Noise update β | 0.02 per frame | — | WebRTC constant precedent |
| Post-activity guard | 300 ms | — | P.56 0.2 s hangover + margin |
| Upward slew limit | 6 dB/s | — | hypothesis |
| Stale timeout | 5 s | — | Trouvain pause rate |

### I. Verification tests implied by these notes
1. **Chatter:** pink noise at threshold with ±1–5 dB amplitude modulation at 2 Hz. Count state transitions with and without hysteresis and hold.
2. **Click and splatter:** gate 50, 100 and 1000 Hz sines with step, linear, dB-linear and raised-cosine ramps. Measure out-of-band energy and compare against the Harris fall-off expectations.
3. **Tails:** exponentially decaying noise bursts with T60 = 0.1, 0.3, 0.6 and 1.2 s at SNR 20/30/45 dB. Check that closing starts within 1 dB of N + Δtail, that the closing slope is no steeper than the natural decay, and that there is no stuck-open beyond t_tail_max.
4. **Weak finals:** words ending in /f θ s t/ at several SNRs. Report retained energy of the final segment relative to the ungated signal.
5. **Breaths:** inbreaths 200–600 ms long at 16–29 dB below speech. Check the attenuation follows breath depth, and count false breath detections on whispered or unvoiced material.
6. **Floor tracker:** ±10 dB noise steps (tracking delay); 30 s of continuous speech without pauses (upward drift); music beds; fan noise. Log confidence throughout.
7. **Stereo and combinations:** identical L/R gain; every module on/off combination; bypass; latency report.

---

## Limitations and risks

- **Unvalidated defaults:** most numeric defaults above are hypotheses built by analogy from speech-enhancement, VAD and vendor sources. None has been validated by listening tests or measurements on ZYGOTE itself.
- **Literature transfer:** the strongest floor-tracking literature (Martin, Cohen) works per DFT bin for spectral enhancement. Moving it to a 6–8-band broadband gain controller is our inference. Its bias and tracking behaviour must be re-measured, not assumed.
- **Minimum statistics:** it underestimates without correct bias compensation and lags rising noise by about the search window. It fails with non-stationary noise: babble, music beds, traffic, fan speed changes.
- **VAD-gated updates:** these can deadlock when the floor rises. The 5 s stale rule mitigates this but can mistakenly raise the floor during long pause-free monologues.
- **Coherent-decay rule:** slowly decaying non-speech sounds can satisfy it (fan spin-down, room-tone swells, cymbal bleed). The t_tail_max cap bounds the error but does not remove it.
- **Reverberant rooms:** reverberation lowers envelope modulation (Houtgast MTF), so syllable-rate cues weaken. It also biases P.56-like active-level estimates.
- **Similar-sounding noise:** breath, whisper and voiceless fricatives are acoustically similar, so a breath class risks attenuating whispered words or fricative-only syllables. Breath processing should default to gentle and be easy to disable.
- **Background talkers:** they are speech-like on every cue. No deterministic level-based method separates them from the main talker at similar levels.
- **Lookahead:** it adds latency; Live mode (L = 0) cannot fully protect onsets.
- **Weak sourcing for some numbers:** several facts were seen only through search-engine snippets and should be re-checked before they appear in user documentation. These include the Steinberg ranges, Pro-G hold of 250 ms, the Burgess IOA living-room data, SoundCam RT60s, the J. Acoust. Soc. Jpn. click study (citation unverified), Ruinskiy & Lavner (seen via a review), Dionelis 2016 and the G.729B initialisation details.
- **Recalled, not re-fetched:** these items carry full bibliographic references but were not re-checked this session: the Harris 1978 window fall-off figures, the EBU Tech 3276 formula, the Houtgast–Steeneken MTF formula, the DAFX gate description, and the Sohn 1999, MCRA 2002 and Doblinger 1995 details. Martin 2001 and IMCRA parameter values are explicitly not verified.
- **Scope of evidence:** there is no published perceptual evaluation of gating artefacts on speech. The tail-preservation and breath logic is original and can only be justified by measurement and controlled listening (spec rules 1, 8, 10, 11).
