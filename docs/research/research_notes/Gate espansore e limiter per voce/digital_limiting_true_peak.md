# Digital peak limiting, lookahead design, true-peak measurement, oversampling and soft clipping (research notes for ZYGOTE GATE)

Date: 2026-12-20. Scope: an original, ceiling-safe digital peak limiter (sample-peak and true-peak modes) for the ZYGOTE GATE plugin (gate, downward expander, limiter; C++20/JUCE/VST3; vocals first).

**How to read these notes**

- Labels: [STANDARD] = ITU/EBU/AES/SMPTE text; [PAPER: ...] = peer-reviewed or conference paper; [VENDOR DOC] = official product or API documentation, or a technical article published by a DSP company; [ESTABLISHED] = textbook mathematics or a derivation written out here so it can be checked; [HYPOTHESIS] = our inference or design proposal, not yet validated in the product; [LORE] = forum or mailing-list knowledge.
- "Computed here" means a number calculated in this session from a published formula or published coefficients, or from a numerical simulation. These are not measurements of any commercial product. The simulation used Python and numpy, 48 kHz, offline zero-phase (delay-compensated) Kaiser-window FIR filters, and a 32x oversampled reference meter (Kaiser, 120 dB, passband 22 kHz, stopband 26 kHz). The reference meter was checked against EBU Tech 3341 cases 15-19: it reads -6.02 dBTP for the four -6.0 cases and +2.99 dBTP for the +3.0 case. Synthetic test signals: an fs/4 sine at 45 degrees phase; a band-limited 1 kHz square wave; "speech-like" noise bursts with sibilant and plosive bursts; band-limited clicks centred on samples; band-limited clicks centred at random fractional sample offsets; and 1 kHz + 19 kHz bursts. All were driven about 7-10 dB above a -1 dBFS ceiling (sample peaks +6 to +9 dBFS). The script is at C:\Users\nmjuk\AppData\Local\Temp\claude\s\510497243393\scratchpad\scripts\tp_sim.py (a temporary folder; copy it into the repo if the numbers are to be reproduced later).
- Several primary sources could not be opened: AES TD1008 (HTTP 403), the Giannoulis et al. full texts (404/403), the Nielsen & Lund and Lund PDFs (HTTP 500 / DNS failure), the FabFilter Pro-L 2 PDF manual (403) and the Waves L2 manual (403). Claims that depend on them are marked as secondary or unverified.
- The ITU and EBU PDFs were downloaded from the official URLs and converted to text locally with `pdftotext`.

---

## 1. Limiter topologies, gain computer, overshoot-free gain smoothing, release design and low-frequency distortion

### Takeaway
A feedforward, lookahead limiter can be made provably ceiling-safe in the sample domain. The structure is: required gain per sample, then a running minimum over the lookahead window, then a release stage that can never exceed the held gain, then a finite smoothing filter with non-negative taps no longer than the lookahead, with the audio delayed to match. IIR smoothing alone, or release that can rise above the held minimum, breaks the guarantee. Fast release distorts low frequencies because the gain moves within one waveform cycle; vendors document this trade-off explicitly.

### Cited Findings
- [VENDOR DOC] Signalsmith Audio's limiter article (Geraint Luff, 2022-04-08) builds the limiter as follows. The per-sample required gain (the largest gain that keeps the sample under the limit) is fed to a moving minimum. This is effectively a peak-hold run backwards, so each gain value already accounts for the next N samples. The result is smoothed by a finite moving average no longer than that window; cascaded box filters can be used for smoother curves. The audio is delayed by the same N samples, so the "attack" equals the latency. — [Signalsmith: Designing a straightforward limiter](https://signalsmith-audio.co.uk/writing/2022/limiter/)
- [VENDOR DOC] The same article lists several release options: exponential (one-pole) release capped so that it never exceeds the input gain; constant-time release built from a moving minimum; fixed-rate release; and cascades for smoother curves. It adds a hold stage to stop gain "flutter" when peaks are frequent (example values: 5 ms attack, 15 ms hold, 40 ms release). It warns that the basic design ignores inter-sample peaks (fix: upsample before the gain calculation). It also warns that IIR envelopes trade perfect anticipation for lower latency and can let peaks through, which then need hard clipping. — [Signalsmith](https://signalsmith-audio.co.uk/writing/2022/limiter/)
- [VENDOR DOC] MathWorks gives the standard soft-knee gain computer, with threshold T, ratio R and knee width W:
  - y = x for x < T - W/2;
  - y = x + (1/R - 1)(x - T + W/2)^2 / (2W) inside the knee;
  - y = T + (x - T)/R above the knee.
  
  Gain is smoothed in the dB domain with branching attack/release one-poles, alpha = exp(-ln 9 / (Fs * T_A or T_R)). Attack/release time is defined as the 10%-90% rise time of the gain signal. The page cites Giannoulis, Massberg & Reiss (2012) and Zölzer. Its compressor and limiter smoothing has no hold term and the page does not cover lookahead. — [MathWorks: Dynamic Range Control](https://www.mathworks.com/help/audio/ug/dynamic-range-control.html)
- [PAPER: Giannoulis, Massberg & Reiss, "Digital Dynamic Range Compressor Design — A Tutorial and Analysis", JAES 60(6):399-408, 2012] This is the reference tutorial on feedforward/feedback topologies, gain computers and peak detectors. Secondary snippets (full text not accessed) report two points. First, their recommended model is feedforward with a smoothed, decoupled peak detector. Second, the detector sits in the log domain after the gain computer, which they credit with a smooth envelope, no attack lag and a variable knee width. Attribute these points to the paper only after reading the full text. — [AES E-Library 16354](https://www.aes.org/e-lib/browse.cfm?elib=16354)
- [VENDOR DOC] The Voxengo Elephant 5.8 user guide states that without oversampling the limiter is guaranteed to deliver brickwall limiting on sample peaks, but true-peak readings may differ. — [Voxengo Elephant User Guide v5.8](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf)
- [VENDOR DOC] The Sonnox Oxford Limiter manual says detection looks ahead of the gain control. At the fastest attack setting, peaks are held within less than +0.25 dB (with respect to continuous sine input). Slower attack lets transients escape as overshoots, which are kept in internal headroom. Output overloads are then avoided only if the Enhance stage (≥100%) or Safe Mode soft-clips them, or the dither stage hard-clips them; otherwise the output level must be reduced. — [Oxford Limiter manual (UA-hosted copy)](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf)
- [VENDOR DOC] The Oxford Limiter manual on release: faster release gives more loudness, but gain recovery can start between the waveform peaks of lower frequencies, so release speed trades against distortion. — [Oxford Limiter manual](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf)
- [VENDOR DOC] iZotope Ozone 9 Maximizer, IRC I mode: reacts quickly to transients to avoid pumping and more slowly to steady bass tones to avoid distortion. — [Ozone 9 Help: Maximizer](https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/maximizer/index.html)
- [VENDOR DOC] Voxengo Elephant: longer Release settings reduce distortion; its "AIGC" algorithms pump strongly by design. — [Elephant guide](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf)
- [ESTABLISHED, computed here] In the simulation, the min-hold + release + box-average limiter in sample-peak mode never exceeded the ceiling by more than floating-point rounding: max(|y|/c) - 1 ≤ 7.2e-12 in double precision, with the moving average computed from a cumulative sum over 1 s. So a real implementation needs either exact window-sum handling or a final clamp.

### Inferences
- [ESTABLISHED] The no-overshoot argument (proof sketch in section 8) needs three things: (a) the smoothing kernel is FIR with non-negative weights summing to 1; (b) its length B satisfies B - 1 ≤ D ≤ W - 1, where W is the min-hold window and D the audio delay; (c) release never raises the gain above the held minimum. Cascaded box filters, triangular windows and Hann windows all satisfy (a), with B equal to their total support. Box sidelobes are about -13 dB, so cascading two or three boxes gives a smoother gain trajectory (smaller modulation sidebands).
- [HYPOTHESIS] A hold of at least half the period of the lowest expected fundamental (for example about 6 ms for high-passed vocals at 80 Hz, 25 ms for 20 Hz full-range content) suppresses gain ripple within a cycle. Combined with a dB-domain release, this is the main defence against release distortion. It needs measurement (low-frequency THD versus release; see section 6).

### Gaps
- Full text of Giannoulis et al. 2012 (detector equations, their artifact analysis and recommendations) was not accessed; the AES and QMUL links failed.
- The Zölzer DAFX limiter chapter and Reiss & McPherson's book were not accessed.

---

## 2. True-peak measurement: ITU-R BS.1770-5, EBU R 128 / Tech 3341 / Tech 3343, AES streaming documents, inter-sample overshoot magnitudes

### Takeaway
BS.1770-5 (11/2023) Annex 2 defines true peak as the maximum of the continuous-time waveform. It estimates it by 4x oversampling at 48 kHz (2x at 96 kHz), a low-pass interpolation filter and an absolute value, giving dBTP. Its informative attachment gives the worst-case under-read as 20·log10(cos(π·f_norm/n)): 0.69 dB for 4x at f_norm = 0.5, 0.17 dB for 8x and 0.04 dB for 16x. EBU meters must stay within +0.2/-0.4 dB on fixed test signals. EBU R 128 allows at most -1 dBTP in production (±0.3 dB measurement tolerance), and Tech 3343 recommends -2 dBTP for MPEG-1 Layer 2 and AC-3. Inter-sample peaks of +3 dB over 0 dBFS samples are a standard test case. Several dB is common on transients, and there is no theoretical upper bound.

### Cited Findings
- [STANDARD] BS.1770-5 (11/2023), Annex 2, processing steps:
  1. attenuate 12.04 dB (headroom for integer arithmetic; not needed in floating point);
  2. 4x oversampling (48 to 192 kHz);
  3. low-pass filter;
  4. absolute value;
  5. convert to dB TP, adding back 12.04 dB.
  
  Higher sampling rates and oversampling ratios are preferred; a 96 kHz input needs only 2x. A 48-tap (4-phase, 12 taps per phase) FIR interpolator is given as one coefficient set that would satisfy the requirements. Meters using an oversampled rate of at least 192 kHz should report in dB TP. — [ITU-R BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [STANDARD] The Annex 2 text found here gives no numeric passband or stopband specification for the filter, only the example coefficients. The informative attachment (contributed by AES SC-02-01) says the oversampler need not reach audio-quality precision, as long as ripple and stopband leakage do not degrade reading accuracy beyond the target, and suggests Remez-type design tools. — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [STANDARD] The BS.1770-5 attachment on sample-peak meter problems:
  - A pure tone at fs/4 with unlucky phase under-reads by 3 dB.
  - A tone near fs/2 can under-read almost without limit.
  - Under-reads on transients are commonly several dB.
  - The maximum (worst-case) under-read for oversampling ratio n and maximum normalised frequency f_norm is 20·log10(cos(π·f_norm/n)).
  
  Values computed here from that formula, matching the attachment's table (the table columns were misaligned by `pdftotext`, so the values were re-derived):

  | Ratio n | f_norm = 0.45 | f_norm = 0.5 |
  |---|---|---|
  | 4x | 0.554 dB | 0.688 dB |
  | 8x | 0.136 dB | 0.169 dB |
  | 10x | 0.087 dB | 0.108 dB |
  | 12x | 0.060 dB | 0.075 dB |
  | 14x | 0.044 dB | 0.055 dB |
  | 16x | 0.034 dB | 0.042 dB |
  | 32x | 0.008 dB | 0.010 dB |

  — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [ESTABLISHED, computed here] The same formula for content up to 20 kHz:
  - 48 kHz (f_norm 0.4167): 4x 0.474 dB, 8x 0.117 dB.
  - 44.1 kHz (f_norm 0.4535): 4x 0.563 dB, 8x 0.138 dB.
  - 1x (sample peak) at fs/4: 3.01 dB.
- [STANDARD] BS.1770-5 attachment: if the true peak is wanted for overload prevention, DC must be kept and metered (DC blocking is only for traditional audio meters). — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [ESTABLISHED, computed here from the published BS.1770-5 example coefficients]
  - The 48-tap filter is symmetric (linear phase, 23.5-sample delay at 4x, i.e. 5.875 input samples).
  - Per-phase DC sums are 1.0016 / 0.9730 / 0.9730 / 1.0016; overall gain is -0.11 dB.
  - Passband ripple is +0.10/-0.11 dB from 0 to 20 kHz (48 kHz input), with -0.67 dB at 21 kHz.
  - Image attenuation is only about 40 dB above 28 kHz, 15 dB at 26 kHz and 6 dB at 24 kHz.
  - Steady sine readings (50 Hz-20 kHz, 24 phases) span -0.30 to +0.22 dB at 48 kHz and -0.46 to +0.22 dB at 44.1 kHz.
  - Readings for Tech 3341 cases 15-19: -6.22, -5.98, -6.32, -6.03 and +3.03 dBTP, all inside the +0.2/-0.4 dB tolerance.
- [STANDARD] EBU Tech 3341 (V4, November 2023) §2.6: true-peak readings must pass test signals 15-23 as minimum requirements. The total error, including upsampling-filter passband ripple and the BS.1770 under-read, must stay within +0.2/-0.4 dBTP. The signals:
  - Case 15: fs/4 sine, 0.5 FFS, 0° phase, expected -6.0 dBTP.
  - Case 16: fs/4, 45°, -6.0.
  - Case 17: fs/6, 60°, -6.0.
  - Case 18: fs/8, 67.5°, -6.0.
  - Case 19: fs/4, 1.41 FFS, 45°, expected +3.0 dBTP.
  - Cases 20-23: an fs/6 sine at 0.5 FFS containing one period of an fs/4 sine at amplitude 1.0, synthesised at 4·fs, low-pass filtered and decimated with offsets 0-3, expected 0.0 dBTP.
  
  — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf)
- [STANDARD] EBU R 128 (copy dated November 2023 at the official URL; first published 2010): programme true peak shall not exceed -1 dBTP in production (linear audio). It is measured with a meter compliant with BS.1770 and Tech 3341, with a tolerance of ±0.3 dB for signals band-limited to 20 kHz. Lower maxima may apply for distribution systems and data-reduction rates (see Tech 3344). — [EBU R 128](https://tech.ebu.ch/docs/r/r128.pdf)
- [STANDARD] EBU Tech 3343 (November 2023), true-peak guidance:
  - Lossy coding and digital processing create inter-sample peaks.
  - A sample-peak meter is not good enough for modern broadcasting.
  - Accuracy depends on the oversampling rate; 1 dB of headroom covers the roughly 0.5 dB under-read of a 4x true-peak meter at 48 kHz.
  - Maximum is -1 dBTP in production, and -2 dBTP for MPEG-1 Layer 2 and Dolby AC-3; the actual figure depends on the data-reduction ratio.
  - Safety limiters must be able to work in true-peak mode.
  
  — [EBU Tech 3343](https://tech.ebu.ch/docs/tech/tech3343.pdf)
- [STANDARD, secondary only, unverified] AES TD1008 ("Recommendations for Loudness of Internet Audio Streaming and On-Demand Distribution", 2021) is reported by third-party developer notes to recommend a maximum true peak of -1 dBTP at the codec input of lossy streams. Ian Shepherd's summary reports -16 LUFS for music and -18 LUFS for speech/assorted content but does not mention true peak. The PDF itself returned HTTP 403. — [headroom crate notes](https://docs.rs/crate/headroom/2.0.0/source/docs/true-peak-ceiling.md); [Production Advice](https://productionadvice.co.uk/td1008/)
- [VENDOR DOC] Ozone 9: an analog signal's peak can exceed the digital sample peak by more than 3 dB. Ceiling advice: about -0.3 dB when dithering, and -0.6 to -0.8 dB before MP3/AAC encoding. — [Ozone 9 Maximizer](https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/maximizer/index.html)
- [VENDOR DOC] Oxford Limiter manual: an in-phase fs/4 tone (12 kHz at 48 kHz; fs/4 at 44.1 kHz is 11.025 kHz, which the manual misprints as 11.25 kHz) can drive a DAC to full scale from samples at about 70% of full scale. That is a hidden overload of about 3 dB on a sample-peak meter. — [Oxford Limiter manual](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf)
- [PAPER: Nielsen & Lund, "0dBFS+ Levels in Digital Mastering", AES 109th Convention, Los Angeles, 2000, preprint 5251; abstract-level only] Inter-sample peaks can reconstruct considerably above 0 dBFS; the authors tested domestic CD players fed such "0dBFS+" signals. Their companion 1999 paper "Level Control in Digital Mastering" argues that counting consecutive 0 dBFS samples is an inadequate over detector. — [AES E-Library 9087](https://aes2.org/publications/elibrary-page/?id=9087)
- [ESTABLISHED] Theory: inter-sample overshoot of a full-scale sequence is unbounded. At t = 1/2, |sinc(t - n)| = 1/(π|n - 1/2|), so the sequence x[n] = sign(sinc(1/2 - n)) with |x[n]| ≤ 1 reconstructs to a value that grows like (2/π)·ln(N) with the number of samples N. Real audio does not do this, but clipped and limited material does produce several dB (next item).
- [HYPOTHESIS: simulation, computed here] Hard clipping at the base rate to a ceiling c left sample peaks exactly at c but produced true peaks above c of:
  - +0.56 dB on the band-limited square wave;
  - +2.49 dB on the speech-like signal;
  - +2.98 dB on the fractional-offset clicks;
  - +3.01 dB on the fs/4 tone;
  - +3.38 dB on 1 kHz + 19 kHz.
  
  A sample-peak limiter (smooth gain, 0.5-5 ms lookahead) produced true-peak overshoots above c of:
  - +0.23 dB on the square wave;
  - +0.87 dB on the speech-like signal;
  - +2.43 dB on the fractional-offset clicks;
  - +0.68 dB on 1 kHz + 19 kHz;
  - +3.01 dB on the fs/4 tone.

### Inferences
- [HYPOTHESIS] For speech and streaming delivery, sample-peak mode alone is not enough. True-peak mode should be the default on the export/delivery preset, with a -1 dBTP default ceiling and a documented note to use -2 dBTP or lower for low-bitrate codecs.
- [HYPOTHESIS] A plugin true-peak meter that only meets Tech 3341 (+0.2/-0.4 dB) may read up to 0.4 dB low. The limiter's internal detector should therefore be more accurate than the delivery meters (8x or better at 44.1/48 kHz). Users should be told that other meters may disagree by up to the tolerance band.

### Gaps
- The AES TD1004/TD1008 PDFs were not accessible, so the exact true-peak wording and any codec-specific limits are unverified. The EBU R 128 s2 streaming supplement (knowledgehub.ebu.ch) returned 403.
- Measured statistics of inter-sample overs on commercial releases (Nielsen & Lund 2000; Lund, "Stop Counting Samples", AES 121st Convention, 2006) were not accessible; the specific magnitudes are unverified.
- Report ITU-R BS.2217 (compliance material) was not reviewed.

---

## 3. Oversampling for limiters and clippers: filter types, phase, latency, factors, and decimation overshoot

### Takeaway
For detection, oversampling only needs an upsampler. Its accuracy sets the true-peak margin: roughly 0.69 dB at 4x, 0.17 dB at 8x and 0.04 dB at 16x worst case. For processing (clipping or gain at the high rate), the decimation filter itself creates new peaks: Gibbs ripple, and the 4/π fundamental of a squared-off waveform. Vendors document overshoot when oversampling is engaged. Linear-phase FIR halfbands give exact, known delay with pre-ringing. Polyphase IIR halfbands give minimum latency but non-linear phase near Nyquist. With passband to 20 kHz, latency is dominated by the first 2x stage: about 0.4-0.5 ms per filter at 48 kHz and about 0.8-0.9 ms at 44.1 kHz for around 100 dB stopband.

### Cited Findings
- [VENDOR DOC] JUCE `dsp::Oversampling`:
  - Supports 2x, 4x, 8x and 16x as cascaded 2x stages.
  - Filter types: `filterHalfBandFIREquiripple` (linear phase, maximum latency) and `filterHalfBandPolyphaseIIR` (phase compromised near Nyquist, minimum latency).
  - Each stage takes a normalised transition width (0-0.5) and stopband attenuation (dB, separately for up- and down-sampling).
  - `getLatencyInSamples()` can be fractional; `useIntegerLatency` adds a fractional delay so the total is an integer, because plugins can only report integer latency.
  - `initProcessing()` sizes internal buffers and must be called before processing.
  
  — [JUCE Oversampling docs](https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html)
- [VENDOR DOC, search snippet] MathWorks IIR halfband interpolator: two designs, elliptic (non-linear phase, few coefficients) or quasi-linear phase (first polyphase branch is a pure delay). — [MathWorks IIR Halfband Interpolator](https://www.mathworks.com/help/dsp/ref/iirhalfbandinterpolator.html)
- [LORE/secondary, search snippet] The open-source HIIR library by Laurent de Soras provides polyphase IIR halfband oversampling and Hilbert transforms; Rust ports exist. Its licence was not verified this session (engineering rule 13: check before use). — [halfband crate](https://docs.rs/crate/halfband/0.1.0)
- [PAPER: Kahles, Esqueda & Välimäki, "Oversampling for Nonlinear Waveshaping: Choosing the Right Filters", JAES 67(6):440-449, 2019, DOI 10.17743/jaes.2019.0012] Set-up: 8x oversampled hard clipping of sine tones (27.5 Hz-4.186 kHz) at 44.1 kHz, scored by A-weighted noise-to-mask ratio (ANMR; about -10 dB taken as the audibility threshold). All filters had ±1 dB passband (0-16 kHz) and at least 40 dB stopband from 28.1 kHz. Findings:
  - Linear interpolation equalised by a high shelf is good enough for upsampling.
  - For decimation, IFIR, 3rd-order elliptic and CIC filters all improve on no filtering, but only CIC achieved perceptually sufficient aliasing suppression across the whole range.
  - The authors note linear phase is usually unnecessary in audio, and linear-phase filters can cause pre-ringing and unneeded delay.
  
  — [Kahles et al. 2019 (open access)](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)
- [VENDOR DOC] FabFilter Pro-L 2:
  - Oversampling runs the limiting at a multiple of the host rate to reduce aliasing.
  - The help page discusses 4x to 32x and recommends 4x or 8x for normal use; 16x and 32x are mainly for offline rendering.
  - Aliasing also raises inter-sample peaks.
  - Oversampling uses phase-linear filtering with a slight pre-ring.
  - Unlike Pro-L 1, Pro-L 2's oversampling no longer pushes output above the ceiling.
  
  — [FabFilter Pro-L 2 help: Oversampling](https://www.fabfilter.com/help/pro-l/using/oversampling)
- [VENDOR DOC] Voxengo Elephant 5.8:
  - Up to 8x linear-phase oversampling; 24 ms compensated latency.
  - Clipping indicators may increase with oversampling, because the oversampling filters can create new peaks, especially with strong content above 20 kHz or Lookahead below 0.5 ms; the only remedy is lowering output gain.
  - Without oversampling, sample-peak brickwall behaviour is guaranteed.
  - The true-peak indicator alone does not give true-peak limiting; at least 4x oversampling is needed for that.
  
  — [Elephant guide](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf)
- [STANDARD] BS.1770-5: input sampled at higher rates needs proportionally less oversampling (96 kHz needs 2x). — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!PDF-E.pdf)
- [ESTABLISHED, computed here] Gibbs phenomenon: with an ideal brick-wall low-pass, overshoot at a jump tends to Si(π)/π - 1/2 = 0.0895 of the jump (Si(π) = 1.851937 by numerical integration).
- [ESTABLISHED] Clipping a sine into a near-square wave and then band-limiting it leaves mostly the fundamental. A square wave's fundamental is 4/π (+2.1 dB) times its amplitude, so the band-limited result peaks above the clip level. Simulation (computed here): an fs/4 tone clipped at 4x and decimated came out +1.99 dB above the clip level in true peak.
- [HYPOTHESIS: simulation, computed here] Hard clip at 4x followed by decimation (Kaiser 100 dB) gave sample-peak overshoots above the clip level of +1.15 dB (band-limited square), +1.48 dB (speech-like), +1.68 dB (1k+19k) and +1.78 dB (clicks). Using tanh instead of hard clip at 4x gave +0.21 to +1.21 dB. Applying the limiter gain at 4x and decimating gave sample-peak excess up to +0.006 dB, with true-peak residual similar to 4x detection.
- [ESTABLISHED, computed here; Kaiser order estimate N ≈ (A - 8)/(2.285·Δω) + 1, from J. F. Kaiser's window-design formula as given in Oppenheim & Schafer, "Discrete-Time Signal Processing", 3rd ed., Pearson 2010, Kaiser-window design section — reference not re-verified this session] Estimated linear-phase halfband cascade latency, passband 20 kHz, each stage's stopband at (stage rate)/2 - 20 kHz, up + down combined (stage tap counts in brackets):

  | Base rate | Stopband A | 2x | 4x | 8x |
  |---|---|---|---|---|
  | 48 kHz | 80 dB | 31.0 samples (0.65 ms) | 35.5 (0.74 ms) | 37.2 (0.78 ms) |
  | 48 kHz | 100 dB | 39.0 (0.81 ms) | 44.5 (0.93 ms) | 46.8 (0.97 ms), taps [79, 23, 19] |
  | 48 kHz | 120 dB | 47.0 (0.98 ms) | 54.0 (1.13 ms) | 56.5 (1.18 ms) |
  | 44.1 kHz | 80 dB | 54.0 (1.22 ms) | 59.0 (1.34 ms) | 60.8 (1.38 ms) |
  | 44.1 kHz | 100 dB | 69.0 (1.57 ms) | 75.0 (1.70 ms) | 77.2 (1.75 ms), taps [139, 25, 19] |
  | 44.1 kHz | 120 dB | 84.0 (1.91 ms) | 91.5 (2.08 ms) | 94.2 (2.14 ms) |

  A detection-only upsampler costs about half of these figures (8x, 100 dB: about 23.4 samples / 0.49 ms at 48 kHz; about 38.6 samples / 0.88 ms at 44.1 kHz). A single-stage 8x Kaiser design (100 dB, 20/28 kHz at 384 kHz) needs 309 taps, a half-support of about 20 base samples. Equiripple (Remez) designs are usually somewhat shorter than Kaiser estimates.

### Inferences
- [HYPOTHESIS] Do not oversample the limiter's main audio path. Apply the gain at the base rate and use oversampling only in the detector. This avoids decimation-filter overshoot, pre-ringing and extra latency in the audio path. The simulation supports this: base-rate gain with 8x detection gave smaller true-peak residuals than gain applied at 4x.
- [HYPOTHESIS] Use linear-phase FIR for the detector so its delay is exact and frequency-independent and peak timing lines up with the lookahead buffer. Polyphase IIR is acceptable only for the optional saturation stage, where phase near Nyquist matters less.
- [ESTABLISHED, computed] Cost: a 309-tap polyphase 8x interpolator needs about 309 multiply-accumulates per base sample per channel, about 15 million per second per channel at 48 kHz.

### Gaps
- No vendor publishes its oversampling filter specifications (stopband, transition band) or exact latency per factor, apart from Elephant's fixed 24 ms and FabFilter's "about 5 ms" for true-peak processing (section 7).
- The default transition and stopband values of JUCE's oversampling stages were not confirmed from the documentation page; read the JUCE source before relying on them.

---

## 4. Soft clipping: transfer functions, aliasing, antiderivative antialiasing (ADAA), and interaction with a final ceiling

### Takeaway
Smooth clippers reduce, but do not remove, aliasing. Harmonic decay depends on smoothness: a hard clip has a slope discontinuity, the cubic clipper has a curvature discontinuity, and tanh is analytic. A polynomial of order N needs about ((N+1)/2)x oversampling to keep aliases out of the original band. First-order ADAA is cheap and effective but adds a half-sample delay and a gentle low-pass, both offset by mild (2x) oversampling. A clipper cannot be the final ceiling element in a true-peak or decimated chain: band-limiting its output brings back peaks of +0.2 to +2 dB (simulation).

### Cited Findings
- [ESTABLISHED] Cubic soft clipper (Julius O. Smith, "Physical Audio Signal Processing", W3K 2010): f(x) = x - x^3/3 for |x| ≤ 1 and ±2/3 outside. Described as a hard clipper with the corners smoothed. — [JOS PASP: Soft Clipping](https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html)
- [ESTABLISHED, search snippet] A polynomial waveshaper of degree N generates harmonics only up to the Nth. Non-polynomial shapers (tanh, clipping) generate infinitely many harmonics, which can alias even when oversampled. — [Wikipedia: Waveshaper](https://en.wikipedia.org/wiki/Waveshaper)
- [LORE; derivation below makes it ESTABLISHED] With Kx oversampling, a polynomial of order up to 2K-1 can be applied without aliases falling below the original Nyquist (for example 2x supports a cubic, 4x supports order 7). — [KVR forum thread](https://www.kvraudio.com/forum/viewtopic.php?p=2964784); [W3C public-audio list, 2013](https://lists.w3.org/Archives/Public/public-audio/2013AprJun/0373.html)
- [PAPER: Parker, Zavalishin & Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", Proc. DAFx-16, Brno, 2016, pp. 137-144] This is the original first-order antiderivative method. Citation taken from the reference list of Holters (2019). — [Holters DAFx-19 PDF](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- [PAPER: Bilbao, Esqueda, Parker & Välimäki, "Antiderivative Antialiasing for Memoryless Nonlinearities", IEEE Signal Processing Letters 24(7):1049-1053, 2017, DOI 10.1109/LSP.2017.2675541] Generalises the method to higher-order antiderivatives; the first-order form equals Parker et al.'s, and higher orders improve SNR. Metadata via dblp and the repository abstract; full text not opened (HTTP 403). — [dblp](https://dblp.org/rec/journals/spl/BilbaoEPV17); [Aalto repository record](https://aaltodoc.aalto.fi/items/470aab15-1702-4ccf-a148-24e6173079fb)
- [PAPER: Holters, "Antiderivative Antialiasing for Stateful Systems", Proc. DAFx-19, Birmingham, 2019] First-order ADAA computes y[n] = (F(u[n]) - F(u[n-1]))/(u[n] - u[n-1]), where F is the antiderivative of the nonlinearity; the case u[n] ≈ u[n-1] is handled separately. It adds a half-sample delay and attenuates high frequencies: for the identity function it reduces to (u[n] + u[n-1])/2, a first-order FIR low-pass. Modest oversampling (for example 2x) counters the low-pass. The delay matters when the nonlinearity sits in a feedback loop. — [Holters DAFx-19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- [VENDOR DOC/educational; J. Chowdhury, CCRMA notebook] Practical first-order ADAA for a hard clipper uses a tolerance (1e-5 in the code): when |x[n] - x[n-1]| is below it, f is evaluated at the midpoint instead. Second-order ADAA needs several such fallbacks. On a hard clipper, first-order ADAA alone left significant artifacts, 4x oversampling was "pretty good", and ADAA combined with 2x oversampling was also explored. — [Chowdhury: ADAA notebook](https://ccrma.stanford.edu/~jatin/Notebooks/adaa.html)
- [PAPER, citations from the Holters 2019 reference list] Related corner-rounding methods:
  - Esqueda & Välimäki, "Rounding corners with BLAMP", DAFx-16, pp. 121-128.
  - Esqueda, Välimäki & Bilbao, "Antialiased soft clipping using an integrated bandlimited ramp", EUSIPCO 2016, pp. 1043-1047.
  
  — [Holters DAFx-19](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/DAFx2019_paper_4.pdf)
- [VENDOR DOC] Vendor statements on clipping and the ceiling:
  - FabFilter: ultra-fast limiting and hard clipping can create inter-sample peaks. — [FabFilter: True Peak Limiting](https://www.fabfilter.com/help/pro-l/using/truepeaklimiting)
  - Elephant: its "Clip" algorithm is best used with oversampling; "EL INS" is a clipper-like instant limiter with lookahead transient smoothing and more distortion. — [Elephant guide](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf)
  - Oxford: Enhance/Safe Mode soft-clip transients before the onset of clipping; the dither stage hard-clips over-unity transients. — [Oxford Limiter manual](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf)
- [HYPOTHESIS: simulation, computed here] With c = ceiling, c·tanh(x/c) at 4x followed by decimation exceeded c by +0.21 to +1.21 dB in sample peak; hard clip at 4x plus decimation exceeded it by +1.15 to +1.78 dB.

### Inferences
- [ESTABLISHED] Derivation of the 2K-1 rule. Assume the input is band-limited to fs/2 and upsampled by K. An order-N polynomial creates content up to N·fs/2. Components above the new Nyquist K·fs/2 fold to K·fs - f, which stays above fs/2 (where the decimator removes it) only if K·fs - N·fs/2 ≥ fs/2, that is N ≤ 2K - 1.
- [ESTABLISHED] Harmonic decay versus smoothness, for a sine driven into the clipper:
  - hard clip: slope discontinuity, harmonics fall as 1/n^2;
  - cubic clipper: f' continuous (0 at |x| = 1) but f'' jumps from -2 to 0, harmonics fall as 1/n^3;
  - tanh: analytic, faster than any power.
- [HYPOTHESIS] If ZYGOTE GATE offers saturation at all, it should be an optional "pre-ceiling saturation" before the limiter (off by default for vocals). It should use a cubic or tanh-family curve with 2x oversampling plus first-order ADAA, or 4x without ADAA. The final ceiling must always be the limiter (section 8). ADAA's half-sample delay must be compensated in any parallel dry/wet or sidechain path.

### Gaps
- No published quantitative comparison was found of aliasing for cubic versus tanh versus ADAA at limiter-typical drive levels (a few dB) on vocals. This should be measured in our own test bench.

---

## 5. Transient-aware and program-dependent limiting

### Takeaway
Commercial limiters document program-dependent release (Waves ARC, Voxengo DRC, iZotope IRC modes) and transient/sustain-specific handling (Ozone Stereo Independence and Transient Emphasis), but do not publish algorithms. The one documented way to "let transients through" (Oxford's slower attack) explicitly breaks the ceiling unless a downstream soft-clip or Safe Mode stage catches the overshoot. A ceiling-safe design should therefore adapt release and hold only, keeping the attack window tied to the lookahead.

### Cited Findings
- [VENDOR DOC] Ozone 9 Maximizer:
  - IRC I: fast on transients, slow on steady bass. IRC II: preserves transients more.
  - IRC III: psychoacoustic speed control with character styles Clipping, Crisp, Balanced and Pumping.
  - IRC IV: limits only the frequency bands contributing most to peaks; styles Classic, Modern and Transient.
  - Character: overall attack/release response from Fast (0) to Slow (10).
  - Stereo Independence: separate Transient and Sustain sliders.
  - Transient Emphasis: shapes transients before limiting.
  - IRC III and IV are documented as high-latency and CPU-intensive; IRC LL is the low-latency mode.
  
  — [Ozone 9 Maximizer](https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/maximizer/index.html)
- [VENDOR DOC] Voxengo Elephant:
  - "DRC" (Dynamic Release Control) adjusts the release envelope dynamically to resemble the release shape of the unlimited sound. It is documented to reduce loudness swings, pumping and harmonic distortion, and works with any algorithm. "DRC Exp" also adjusts the attack envelope, at the cost of more transient distortion.
  - Other controls: Release/Attack ratio, release shape, and Lookahead (defined as the time from no limiting to full limiting).
  
  — [Elephant guide](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf)
- [VENDOR DOC, search snippets only; page fetch failed with 403] Waves L2 avoids overshoot with a lookahead technique that anticipates and reshapes peaks. ARC (Auto Release Control) makes the release time programme-dependent. A Sound On Sound article in the same search makes the same programme-dependent point, but the snippet could not be tied reliably to one article URL. — [Waves L2 guide (manualmachine copy)](https://manualmachine.com/wavesaudio/l2ultramaximizer/6490343-user-guide)
- [VENDOR DOC] Oxford Limiter:
  - The attack control lets transients escape hard gain reduction.
  - The only way to use slower attack without significantly reducing output level is Enhance ≥100% or Safe Mode, which soft-clip transients.
  - Without the enhancer, slower attack increases peak overshoots; even the fastest attack can slightly raise the maximum output sample value.
  - The manual quantifies the benefit as up to 3 dB more average level plus about 2 dB of perceived loudness from the enhancer.
  
  — [Oxford Limiter manual](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf)
- [VENDOR DOC] Signalsmith: hold to prevent flutter, and cascaded constant-time/exponential release for smoother recovery. — [Signalsmith](https://signalsmith-audio.co.uk/writing/2022/limiter/)
- [PAPER: Giannoulis, Massberg & Reiss, "Parameter Automation in a Dynamic Range Compressor", JAES 2013 (AES E-Library 16965); content not accessed] An academic approach to automating parameters (reported in secondary sources to include attack/release automation). The exact equations, including any crest-factor dependence, were not verified. — [AES E-Library 16965](https://aes2.org/publications/elibrary-page/?id=16965)

### Inferences
- [HYPOTHESIS] Short peaks can be told apart from sustained loud content using quantities computable in real time:
  - gain-reduction occupancy: the fraction of the last 100-500 ms spent with more than about 0.5 dB of reduction;
  - crest factor: peak versus RMS over 50-300 ms;
  - duration above threshold.
  
  Isolated short peaks then get fast release (avoids holes and pumping); sustained reduction gets slow release (avoids distortion and modulation). None of this touches the attack window, so the ceiling proof still holds.
- [HYPOTHESIS] "Transient preservation" without breaking the ceiling can only come from (a) not limiting transients that are already under the ceiling (a soft knee below the ceiling), or (b) an optional bounded saturation stage before the limiter. Slowing the attack inside the limiter is excluded by design.

### Gaps
- No open publication describing an exact program-dependent release law used in a commercial limiter was found. Vendor descriptions are qualitative.
- FabFilter Pro-L 2's style list and attack/release/lookahead ranges could not be verified (manual returned 403).

---

## 6. Measuring limiter quality

### Takeaway
A credible limiter test bench should cover:
- ceiling compliance (maximum sample peak and true peak, against a long-kernel 16-32x reference meter and the Tech 3341 signals);
- latency (impulse alignment) and transparency below threshold (null test);
- harmonic and intermodulation distortion (AES17-style THD+N at 997 Hz, SMPTE 60 Hz/7 kHz 4:1, CCIF 19/20 kHz 1:1), including low-frequency THD against release time;
- aliasing (sweeps, non-harmonic energy, optionally ANMR);
- attack/release behaviour (10-90% times);
- CPU.

### Cited Findings
- [STANDARD, search snippet of an AES17-1998 (r2009) copy; current edition AES17-2020] The AES17 standard low-pass filter for a 20 kHz band edge has passband deviation within 0.1 dB from 10 Hz to 20 kHz and more than 60 dB stopband attenuation above 24 kHz. AES17-2020 supersedes AES17-2015. — [Scribd copy of AES17-1998](https://es.scribd.com/document/256170486/AES-17-1998-r2009-pdf); [AES17 preview page](https://aes.org/publications/standards/preview.cfm?ID=21)
- [STANDARD-derived guideline, search snippet] THD+N per the FADGI guideline: remove the 997 Hz tone with a notch, band-limit to 20 Hz-20 kHz and report the residual RMS relative to the signal. Test points: -1 dBFS (41 Hz, 997 Hz, 6597 Hz), and -10, -20 and -60 dBFS at 997 Hz. — [FADGI ADC performance guideline](https://www.digitizationguidelines.gov/audio-visual/documents/ADC_performGuide_20120820.pdf)
- [STANDARD via vendor summaries] SMPTE RP 120 IMD: about 60 Hz plus about 7 kHz, with the high tone 12 ± 1 dB below the low tone (4:1). CCIF/ITU-R twin-tone IMD uses equal-amplitude pairs (19/20 kHz; also 11/12 and 14/15 kHz) and looks at the difference-frequency products. — [NI: IMD standards](https://www.ni.com/docs/en-US/bundle/labview-sound-and-vibration-toolkit/page/intermodulation-distortion-standards.html); [SMPTE RP 120 PDF](https://pub.smpte.org/doc/rp120/20050406-pub/rp0120-2005_stable2015.pdf); [Audio Precision: More about IMD](https://www.ap.com/news/more-about-imd)
- [STANDARD] Tech 3341 signals 15-23 (section 2) are a ready-made true-peak acceptance set, with a ±0.3 dB R 128 tolerance at -1 dBTP. — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf); [EBU R 128](https://tech.ebu.ch/docs/r/r128.pdf)
- [PAPER: Kahles et al. 2019] Aliasing measurement method: pass sinusoids through the nonlinearity; resynthesise the ideal harmonic content from magnitudes and phases at integer multiples (Chebyshev window with 120 dB sidelobes); treat the remainder as aliasing; score with ANMR, about -10 dB being the audibility threshold. — [Kahles et al. 2019](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf)
- [VENDOR DOC] Attack/release convention: the 10%-90% gain transition time. — [MathWorks](https://www.mathworks.com/help/audio/ug/dynamic-range-control.html)
- [VENDOR DOC] Latency: plugins report integer latency to the host; JUCE oversampling latency can be fractional unless integer latency is requested. — [JUCE Oversampling](https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html)

### Inferences
- [HYPOTHESIS] Gain applied at the base rate is a time-varying multiplication. It creates sidebands at f ± (gain modulation frequencies), which can fold around Nyquist for content near 20 kHz. Smoother (cascaded) gain kernels and longer lookahead reduce this. It should be measured with HF tones plus bursts (the 1k+19k-type signal) and reported as non-harmonic energy.
- [HYPOTHESIS] Low-frequency THD (40, 50, 100 Hz tones at 3, 6 and 12 dB of gain reduction) against release time and hold should be measured to tune the program-dependent release defaults. The Oxford and Ozone documentation predicts that LF distortion rises as release gets faster.

### Gaps
- No standard dedicated to limiter attack/release or overshoot measurement was found. IEC 60268 parts were not checked.
- No standard CPU benchmarking methodology for plugins was found; plan to profile per block size and sample rate.

---

## 7. Public documentation of commercial limiters (public facts only)

### Takeaway
Vendors document true-peak modes, oversampling options, program-dependent release and some latency figures. None documents a strict true-peak guarantee. FabFilter says inter-sample peaks stay within 0.1 dB "in most cases" with 4x oversampling and at least 0.1 ms lookahead. Elephant guarantees sample peaks only without oversampling and keeps a 0.1-0.2 dB guard at very short lookahead. Oxford holds peaks within +0.25 dB at the fastest attack.

### Cited Findings
| Product | Documented facts | Source |
|---|---|---|
| FabFilter Pro-L 2 | True Peak Limiting works in two stages: reduce input true peaks, then smoothly attenuate overshoots from the limiting itself. It adds about 5 ms latency. 4x oversampling plus at least 0.1 ms lookahead keeps inter-sample peaks within about 0.1 dB in most cases. More lookahead reduces overshoot but may cost loudness and transparency. For lowest latency, disable true peak and oversampling and use a Pro-L 1 style such as Transparent. Oversampling 4x-32x is discussed (4x/8x for normal use), phase-linear with slight pre-ring, and no longer exceeds the ceiling as Pro-L 1 did. [VENDOR DOC] | [True Peak Limiting](https://www.fabfilter.com/help/pro-l/using/truepeaklimiting); [Oversampling](https://www.fabfilter.com/help/pro-l/using/oversampling) |
| iZotope Ozone 9 Maximizer | Modes IRC LL/I/II/III/IV (III and IV high latency and CPU). True Peak option (small CPU increase). Inter-sample peaks can exceed sample peaks by more than 3 dB. Ceiling advice: -0.3 dB with dither, -0.6 to -0.8 dB before MP3/AAC. Character 0-10; Stereo Independence (Transient/Sustain); Transient Emphasis. Current Ozone versions may differ. [VENDOR DOC] | [Ozone 9 Maximizer](https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/maximizer/index.html) |
| Voxengo Elephant 5.8 | 13 modes; up to 8x linear-phase oversampling; 24 ms compensated latency. Lookahead defines the transient (no limiting to full limiting) duration. Below 0.4 ms lookahead, peaks usually sit 0.1-0.2 dB below the ceiling as a guard. Oversampling filters can create new peaks; sample-peak brickwall is guaranteed only without oversampling; at least 4x is needed for true-peak limiting. DRC programme-dependent release; DC filter; EBU R128 metering. [VENDOR DOC] | [Elephant guide](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf) |
| Sonnox Oxford Limiter | Look-ahead detection; peaks within less than +0.25 dB at the fastest attack (sine). Attack and release controls; variable progressive soft knee. Enhance/Safe Mode soft-clip and prevent output sample overloads. ITU-R BS.1770-compliant true-peak "Recon" meter; AUTO COMP repairs reconstruction errors by the minimum amount and only for their duration. Dither options. Manual copyright 2007-present; version not stated on the extracted pages. [VENDOR DOC] | [Oxford Limiter manual](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf) |
| Waves L2 | Lookahead to avoid overshoot; ARC programme-dependent release. Source is search snippets only. [VENDOR DOC, unverified] | [manualmachine copy](https://manualmachine.com/wavesaudio/l2ultramaximizer/6490343-user-guide) |

### Inferences
- [HYPOTHESIS] The market norm is "true peak within about 0.1 dB in most cases" plus a few ms of latency. ZYGOTE GATE can stand out honestly by: (a) a strict sample-peak guarantee; (b) a true-peak mode that holds exactly against its own documented internal meter and is bounded against ideal reconstruction (section 8); (c) publishing its latency per mode and sample rate.

### Gaps
- TC Electronic (Brickwall HD / Brickwall Limiter 2) and Waves L3 documentation were not researched.
- FabFilter's numeric lookahead, attack and release ranges were not verified.
- The current Ozone (v11/12) Maximizer documentation was not checked; the Ozone 9 page (2019) was used.

---

## 8. Implications for ZYGOTE GATE (concrete design)

### Takeaway
Recommended design: a feedforward lookahead limiter at the end of the chain (gate, then expander, then limiter), working at the base rate.
- Sample-peak mode: a mathematically guaranteed ceiling.
- True-peak mode: 8x linear-phase detection (4x at 88.2/96 kHz, 2x at 176.4/192 kHz), a flat-gain lookahead structure, a verify-and-correct pass, and a final sample clamp.
- A dB-domain program-dependent release with hold.
- An optional soft knee in the gain computer; optional pre-limiter saturation (2x oversampling + ADAA) off by default.
- No oversampling in the main audio path.

### Design (inferences tied to sections 1-7)

**8.1 Detection**
- [HYPOTHESIS] Stereo-linked detection: d[n] = maximum over channels, to keep the image stable. Optional "link %" later.
- [HYPOTHESIS] Sample-peak mode: d[n] = max over channels of |x_ch[n]|. Keep DC in the detector: no high-pass filter, per BS.1770's overload note.
- [HYPOTHESIS] True-peak mode: d[n] = max over channels of the larger of |x_ch[n]| and the largest interpolated value in the window (n - 1/2, n + 1/2], using an L-times linear-phase FIR interpolator.
  - L = 8 at 44.1/48 kHz, 4 at 88.2/96 kHz, 2 at 176.4/192 kHz, so the detection grid is at least 352.8 kHz. This follows BS.1770's "higher rates need less oversampling".
  - Filter: passband to 20 kHz, stopband from fs - 20 kHz, at least 100 dB attenuation, passband ripple ≤ 0.01 dB (a design target). Kaiser estimate: about 0.49 ms delay at 48 kHz, about 0.88 ms at 44.1 kHz.
- Required gain: r[n] = min(1, c_eff/d[n]), with c_eff = c in exact-meter mode or c·k_L in strict mode (section 8.3).

**8.2 Sample-peak guarantee: proof sketch** [ESTABLISHED; elementary proof]

Definitions:
- min-hold: m[n] = min over k = 0..W-1 of r[n-k];
- release with instant attack: e[n] = min(m[n], R(e[n-1], m[n], state)), where R is any release rule; this enforces e[n] ≤ m[n];
- smoothing: g[n] = Σ_{k=0}^{B-1} w_k·e[n-k], with w_k ≥ 0 and Σ w_k = 1;
- output: y[n] = g[n]·x[n-D], with B - 1 ≤ D ≤ W - 1.

Proof: let i = n - D. For every k in [0, B-1], the index j = n - k satisfies j ≥ n - (B - 1) ≥ i and j - W + 1 ≤ n - W + 1 ≤ i. So i lies in [j - W + 1, j], which gives e[j] ≤ m[j] ≤ r[i]. Therefore g[n] ≤ r[i], and |y_ch[n]| ≤ r[i]·d[i] ≤ c. ∎

What the proof needs:
- non-negative FIR taps (no IIR smoothing after the min-hold; no ringing filters);
- release that never rises above m;
- the delay window B - 1 ≤ D ≤ W - 1.

Implementation notes:
- Running minimum with a monotonic deque, O(1) amortised per sample, in preallocated ring buffers. This is the standard streaming min/max algorithm, e.g. van Herk 1992 or Lemire 2006; citations not re-verified this session.
- Box sums in double precision with periodic exact recomputation, or a fixed-size sum tree. The simulation showed relative excess up to 7.2e-12 from naive cumulative sums.
- Final sign-preserving clamp |y| ≤ c, which the proof shows only ever acts at rounding level.
- Replace NaN/Inf with 0 and flush denormals.

**8.3 True-peak mode**
- [HYPOTHESIS, simulation-supported] Flat-gain structure. Let K be at least the half-support of the meter/interpolator kernel in base samples (K = 20 for the 309-tap 8x Kaiser at 48 kHz). Choose W = B + 2K and D = B - 1 + K. For an isolated limited peak at sample p, g[n] is then exactly constant (equal to r_p) over [p + B - 1, p + W - 1], which contains the whole meter kernel support around the peak's output time. So the internal meter reading scales exactly: M(y) = r_p·M(x) ≤ c.
  - Overlapping events can leave a small residual, so run one verify-and-correct pass (the same structure applied to the output, typically with a shorter B2).
  - Simulation (computed here): internal 8x meter residual ≤ +0.0005 dB after one pass and +0.0000 dB after two, on all six stress signals. Against the 32x reference the residual was ≤ +0.044 dB, versus ≤ +0.046 dB with the plain structure (W = B) and ≤ +0.19 dB with 4x detection.
  - The flat structure makes the *internal meter* exact but does not reduce the *reference* residual, which is set by the 8x grid under-read. On the fractional-offset clicks it was slightly higher with the flat structure (+0.029 dB) than without (+0.021 dB). Only a margin (Strict mode) or a finer detection grid (L = 16) lowers the residual against the reference.
- [ESTABLISHED] Bound against the ideal reconstruction (Bernstein's inequality for band-limited signals, a classical result; reference not fetched). Let x be band-limited to B_w with global maximum M at t0. Then |x''| ≤ (2πB_w)²·M and x'(t0) = 0, so the nearest grid point (spacing Δ = 1/(L·fs), at most Δ/2 away) is at least M·(1 - (π·B_w·Δ)²/2).
  - With B_w = fs/2: if all ideal L-grid values are ≤ c·k_L, with k_L = 1 - (π/(2L))²/2, then the continuous peak is ≤ c.
  - Margins computed here: 0.697 dB (L = 4), 0.169 dB (L = 8), 0.042 dB (L = 16). These are almost identical to BS.1770's cosine formula (0.688 / 0.169 / 0.042 dB).
- [HYPOTHESIS] Two user-visible TP settings:
  - "Exact (meter)": c_eff = c, exact against the plugin's documented 8x meter. Worst case versus ideal reconstruction is 0.169 dB (full band) or 0.117 dB for content up to 20 kHz at 48 kHz; observed ≤ 0.044 dB.
  - "Strict": c_eff = c·k_8·(1 - ε_F), where ε_F is the meter filter's passband-ripple/leakage error bound.
  
  The final sample clamp guarantees sample peaks in both.
- [HYPOTHESIS] Latency at 48 kHz, with d_det = detector delay of about 20 samples and K = 20:
  - TP mode, lookahead B = 1 ms (48 samples): about d_det + (B - 1) + K = 20 + 47 + 20 = 87 samples (1.8 ms) for the main pass; a verify pass with B2 = 0.25 ms adds about 51 samples, for about 138 samples (2.9 ms) in total.
  - Sample-peak mode: B - 1 = 47 samples (0.98 ms).
  
  Prefer one fixed reported latency (the maximum over modes) so mode switches do not change host delay compensation. If lookahead is user-variable, report changes through JUCE `setLatencySamples` and let the host restart; this behaviour must be tested per host.

**8.4 Oversampling choices**
- [HYPOTHESIS] Main audio path: none for the limiter, since gain is applied at the base rate (section 3).
- Detector: a single-stage polyphase FIR or a 2x halfband cascade, linear phase. Example at 48 kHz, 8x, 100 dB: stage taps about [79, 23, 19] and about 23.4 base samples of delay (Kaiser estimates).
- Optional saturation stage: 2x halfband with first-order ADAA, or 4x without ADAA. The 2x halfband latency at 100 dB is about 39 samples (0.81 ms) up+down at 48 kHz and about 69 samples (1.57 ms) at 44.1 kHz. Polyphase IIR is acceptable there if latency must be minimal, accepting non-linear phase near Nyquist (JUCE docs).

**8.5 Soft-knee and soft-clip choice**
- [HYPOTHESIS] Gain computer: an optional soft knee (quadratic, MathWorks/Giannoulis form) entirely below the ceiling, with knee width 0-6 dB, so the guarantee still holds because the gain computer's output never exceeds c.
- [HYPOTHESIS] Saturation: optional, off by default for voice. Cubic clipper (harmonics fall as 1/n^3) or tanh, normalised so its asymptote is at or below the limiter threshold, placed before the limiter. The limiter absorbs the decimation overshoot of +0.2 to +1.2 dB seen in simulation. Never use the clipper as the final ceiling.

**8.6 Release law**
- [HYPOTHESIS] Work in the dB domain.
- Instant attack within the min-hold, so the attack shape is set by the smoothing kernel. Default kernel: two cascaded boxes (triangular), total length B.
- Hold: H ≥ max(user hold, half-period of the lowest expected fundamental); defaults about 8 ms for voice, 25 ms for full-range sources.
- Release: e_dB rises toward m_dB with a time constant τ[n] = τ_fast + (τ_slow - τ_fast)·s[n].
  - s ∈ [0, 1] is a sustain index from gain-reduction occupancy (fraction of the last 300 ms with more than 0.5 dB of reduction, smoothed) and/or low crest factor.
  - Starting defaults for vocals, to be tuned by listening and LF-THD tests: τ_fast 40-60 ms, τ_slow 300-600 ms.
  - e[n] is always capped by m[n], so release can never cause overshoot.
- Optional "release style" presets map onto (τ_fast, τ_slow, hold, occupancy window). Avoid marketing names that imply hidden processing.

**8.7 Validation tests and tolerances**

All tests run at 44.1, 48, 88.2, 96, 176.4 and 192 kHz, with block sizes 1, 7, 32, 64, 441, 512, 1024 and 4096 plus randomly varying sizes, for all 8 gate/expander/limiter on/off combinations:

1. Sample-peak ceiling. Test signals: Tech 3341 15-23, sine sweeps, band-limited square waves, fractional-offset clicks, speech corpus, noise bursts, DC steps, +24 dB drive, silence, denormals. Pass: max |y| ≤ c bit-exactly after the clamp, and ≤ c·(1 + 1e-9) before the clamp (measures numerical hygiene).
2. True-peak ceiling. Pass:
   - internal 8x meter reading ≤ c (exact);
   - 32x long-kernel reference ≤ c + 0.05 dB in Exact mode, and ≤ c + 0.005 dB in Strict mode (allowing for reference-meter error);
   - Tech 3341 15-23 read through a BS.1770-5 meter within +0.2/-0.4 dB of the expected limited levels.
3. Latency. An impulse comes out at exactly the reported integer latency in every mode and rate. Below threshold, a null test against delayed dry signal gives at most -140 dBFS residual (ideally bit-exact when g = 1).
4. Distortion:
   - THD+N at 997 Hz (AES17-style, 20 kHz bandwidth) at 0, 3, 6 and 12 dB gain reduction;
   - LF THD at 40, 50 and 100 Hz against release and hold;
   - SMPTE (60 Hz + 7 kHz, 4:1) and CCIF (19 + 20 kHz, 1:1) IMD at gain reduction;
   - aliasing and non-harmonic energy for HF tones plus bursts.
   
   Report the numbers; the pass/fail thresholds are product decisions.
5. Timing. Tone-burst steps of -20 to +10 dB relative to threshold: gain reaches its target no later than the peak's output time (lookahead alignment); report 10-90% release times against settings.
6. Stereo. Linked detection gives identical gain on both channels; report image shift (inter-channel level difference) under limiting as 0 dB by construction.
7. CPU. Time per block at 48 and 96 kHz in both modes; profile before optimising (engineering rule 18).

### Gaps
- All design numbers above are pre-implementation estimates from simulation and Kaiser formulas. They must be re-measured in the C++ implementation, which uses causal filters and real block processing.

---

## 9. Limitations and risks

### Takeaway
The sample-peak guarantee is exact. The true-peak guarantee is exact only against a defined internal meter; against ideal reconstruction it holds only with a margin. Codecs, downstream sample-rate conversion and other meters can still show overs. Several primary documents were inaccessible, and all simulation evidence uses synthetic signals.

### Cited Findings
- [STANDARD] Meters compliant with Tech 3341 may differ by +0.2/-0.4 dB, and R 128 allows a ±0.3 dB measurement tolerance. A "compliant" external meter can therefore show the output as over or under the ceiling by these amounts. — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf); [EBU R 128](https://tech.ebu.ch/docs/r/r128.pdf)
- [STANDARD] Lossy codecs need extra headroom: -2 dBTP for MPEG-1 L2 and AC-3 per Tech 3343. — [EBU Tech 3343](https://tech.ebu.ch/docs/tech/tech3343.pdf)
- [VENDOR DOC] Ozone advises -0.6 to -0.8 dB before MP3/AAC. — [Ozone 9](https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/maximizer/index.html)
- [VENDOR DOC] Vendors themselves document residual overshoot. FabFilter: within 0.1 dB "in most cases". Elephant: oversampling can create new peaks. Oxford: slight increases in output sample peaks without Enhance/Safe Mode. — [FabFilter](https://www.fabfilter.com/help/pro-l/using/truepeaklimiting); [Elephant](https://voxengo.com/files/userguides/VoxengoElephant_en.pdf/getbyname/Voxengo%20Elephant%20User%20Guide%20en.pdf); [Oxford](https://media.uaudio.com/support/manuals/dd/Oxford%20Limiter%20Manual.pdf)

### Inferences
- [HYPOTHESIS] Risks to manage:
  1. Floating-point drift in running sums. Use double precision, exact recomputation and the final clamp.
  2. Gain modulation near Nyquist. Base-rate gain can fold sidebands; measure it and smooth the gain kernel.
  3. Latency changes when lookahead or mode changes may confuse hosts. Prefer a fixed reported latency.
  4. Filter redesign per sample rate. Validate 44.1 kHz separately: its narrower transition band means longer filters and about 0.9 ms of detector delay.
  5. Upstream gate/expander transients (fast opening ramps) can create inter-sample peaks; the true-peak limiter must be last, with no processing after it except a dither stage. If dither is added, the noise must fit inside the margin, or dither must come before the final clamp. This ordering needs a decision.
  6. Program-dependent release is heuristic. Document its purpose and parameters (engineering rule 8) and test it against LF THD and pumping metrics.
  7. Licensing. Check the HIIR and JUCE licences and any third-party filter code before inclusion.
  8. Intellectual property. Lookahead and true-peak limiting are widely used, but specific commercial algorithms (IRC, ARC, DRC) are proprietary and undocumented; implement only from first principles and the public literature. Patents were not researched.
- [HYPOTHESIS] Evidence limits: the simulations used offline zero-phase filters, synthetic signals and a 1 s duration. Real vocal corpora, long programme material, 44.1 kHz specifics and causal real-time filters can change residuals. Treat every simulated number as a target to re-verify, not a measured product specification.

### Gaps
- Not accessed: AES TD1004/TD1008 text; EBU R 128 s2; Giannoulis 2012 and 2013 full texts; the Nielsen & Lund 2000 and Lund 2006 data; the FabFilter and Waves manuals; TC Electronic documentation; the Zölzer and Reiss & McPherson textbooks; the Valenzuela & Constantinides polyphase-IIR literature.
- Patent landscape for lookahead and true-peak limiting: not researched.
