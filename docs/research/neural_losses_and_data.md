# Losses, perception and extra data for the gate networks (2026-12-23)

**[P]** read on the primary page (numbers pulled out by the page-reading tool; the AVID and Hines PDFs I read directly). **[S]** search snippet only. **[C]** my calculation or judgement. This extends `dataset_registry.md` and does not repeat it.

## 1A. Losses

**Compressed spectra, exponent 0.3, magnitude plus 30 % complex.** 2.8 M-parameter network without delay, PESQ (SI-SDR dB), noisy 2.29 (1.92) [P] [Braun & Tashev](https://ar5iv.labs.arxiv.org/html/2009.12286):

| Loss | Magnitude | Magnitude + complex |
|---|---|---|
| MSE | 3.16 (9.57) | 3.17 (9.58) |
| MAE | 3.25 (9.73) | 3.25 (9.75) |
| Log-spectral | 3.04 (8.59) | not tested |
| SNR/SDR | 3.15 (9.54) | 3.19 (9.66) |
| Compressed, 0.3 | 3.25 (9.45) | **3.31 (9.42)** |

Only 0.3 was tried there. An exponent comparison exists for the small GTCRN (16 kHz, one run each, no listeners), WB-PESQ [P] [Loud-loss](https://arxiv.org/html/2511.05945v1):

- MSE 2.17; exponent 0.7: 2.64; exponent 0.3: 2.85.
- Log power in 25 overlapping mel bands with equal-loudness weights: 2.93. Uniform weights: 2.60. Per bin instead of per band: 2.56.
- Adding SI-SNR keeps PESQ (2.92) and raises SI-SNR from 14.4 to 18.4 dB.

**Band gains only.** PercepNet compares gains as g^0.5 and adds 10 × the fourth power of the error, to punish fully attenuated speech; 34 ERB bands. MOS (±0.04): noisy 3.40, RNNoise 3.70, PercepNet 4.05. Its envelope post-filter adds 0.14 MOS (3.91 to 4.05) while PESQ *falls* from 2.73 to 2.54 [P] [PercepNet](https://ar5iv.labs.arxiv.org/html/2008.04259). No ablation of the fourth-power term found.

**Asymmetric penalty against over-suppression.**

- Causal personalised networks (target + interferer + noise), exponent 0.3, extra squared term only where speech was removed, weight 1: over-suppressed frames 14.5 to 6.8 % (conversations) and 16.9 to 7.7 % (long recordings); word deletions 10.5 to 9.1 % and 11.0 to 7.4 %; DNSMOS 3.71 to 3.71 and 3.37 to 3.41 [P] [Eskimez](https://ar5iv.labs.arxiv.org/html/2110.09625). Their frame metric (removed part above 10 % of the compressed clean spectrum) suits our lost-consonant test.
- Error ×10 (before squaring) where speech is removed: word error rate on clean input 9.3 to 8.6 % (unprocessed 8.6), but with interfering speech it worsens from 25.4 to 30.6 %. On realistic queries with non-speech noise: unprocessed 21.1, symmetric 26.8, asymmetric 25.7, asymmetric plus a learned amount of suppression 21.3 [P] [VoiceFilter-Lite](https://ar5iv.labs.arxiv.org/html/2009.04323). So asymmetry alone is not "do no harm"; a second output deciding how much to intervene nearly is.

**PESQ as a loss: no.** PESQ 3.82, yet POLQA 1.46 (MSE-trained: 3.87), DNSMOS 2.06 (noisy: 2.69), and ten experts rated it worst; the MSE model was rated best [P] [PESQetarian](https://ar5iv.labs.arxiv.org/html/2406.03460).

**Masking-threshold weights.** Claimed to help small networks [S] [Zhen](https://arxiv.org/pdf/1801.09774); another result in the same search reports gains only at very low SNR (page not identified). No listening-test numbers found.

## 1B. Perception for a gate

- **Speech damage outweighs noise.** Overall = −0.844 + 0.644 × speech + 0.452 × background, adjusted R² 0.98: ratio 1.42 [P] [P.835 study](https://ar5iv.labs.arxiv.org/html/2010.13200).
- **Preferred maximum attenuation**, ten settings from 0 to 18 dB, +5 dB SNR: median 8.2 dB (normal hearing), 11.6 (mild loss), 15.7 (moderate loss). Of 30 listeners, 6 cluster at 0 dB, 9 near 10.8, 15 at the 18 dB maximum. Earlier means cited there: 7.5 ± 1.8 and 4.3 dB [P] [Houben 2023](https://pmc.ncbi.nlm.nih.gov/articles/PMC10666719/). This is conventional hearing-aid processing; cleaner processing may move the optimum up [C].
- **Broadcast mixes:** background at least 10 LU (music) or 15 LU (ambience) below the voice; non-experts want 4 LU more than experts; 22 listeners [S] [Torcoli](https://cris.fau.de/publications/234640600).
- **Breathing and pumping.** Just-detectable modulation of broadband noise is about −23 to −26 dB below 50–60 Hz [S] [handout after Viemeister 1979](https://depts.washington.edu/sphsc461/temp_res/temp_res.pdf), i.e. 0.9–1.2 dB peak to trough [C]. In pauses the residual floor should therefore move by less than 1 dB at syllable rate. Speech masking is not included.
- **Constant residue versus full removal:** no controlled comparison found. Patent text only: level variations disturb more than slightly louder steady noise, and complete silence can feel like a broken line [S] [probably US 9954565](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/9954565).
- **Onsets.** Front-end clipping is the most noticeable type; removing long silences does not hurt. Predicted quality (POLQA, read off Fig. 3) drops from 4.5 to about 3.0–3.4 at the harshest detector setting [P] [Hines 2013](https://www.isca-archive.org/interspeech_2013/hines13_interspeech.pdf). A tolerance in milliseconds: not found.
- **Release.** PercepNet enforces a minimum decay equivalent to T60 = 100 ms because abrupt removal sounds "dry" on headphones [P] (same link).
- **Forward masking and partial loudness:** no usable figures found.

Consequence [C]: default range 10–18 dB with a steady floor; full removal as an option, not the default.

## 1C. Robustness

- **Level.** Random level with an ordinary loss lowers validation scores; normalising the loss by active speech level recovers them; on the test set nothing changes (PESQ 3.30 versus 3.31). Random SNR adds 0.04 PESQ [P] [Braun & Tashev](https://ar5iv.labs.arxiv.org/html/2008.06412).
- **Recipe that worked at 48 kHz:** separate random second-order filters on speech and noise, shared random tilt, random low-pass 3–20 kHz, SNR −5 to 45 dB, some noise-free examples; 120 h speech, over 200 speakers, over 20 languages, 80 h noise [P] (PercepNet link). We have 154 speakers; AVID would make 204 [C].
- **Whisper** stays harder even for models trained on the same corpus: POLQA 2.82 to 2.49 (Conv-TasNet), 3.39 to 2.89 (SGMSE+) [P] [EARS](https://arxiv.org/html/2406.06185).
- **Singing.** Speech-trained models drop significantly in 22 of 27 comparisons; NSNet2 voice similarity 0.934 to 0.886, word errors 0.188 to 0.486 (partly the recogniser's fault [C]). Fine-tuning on singing repairs it without hurting speech: Voicefixer word errors 2.83 to 1.85 on singing, 0.323 to 0.313 on speech [P] [SingVERSE](https://arxiv.org/html/2509.20969v1). Mix singing in from the first epoch [C].
- **Long scenes.** Models trained on short clips can collapse on long ones; one remedy is 4 s segments, then fine-tuning on 32 s [S] [arXiv 2403.07675](https://arxiv.org/pdf/2403.07675).
- **Several speakers:** no gate-specific numbers found.

## 2. Data

**Before downloading anything [C]:** the two DNS5 Freesound parts on disk should hold about 19 h, of which 9.2 h are used. Estimate: 4.46 GB × 58/39 (unpacked/packed sizes from the [README](https://raw.githubusercontent.com/microsoft/DNS-Challenge/master/README.md) and [script](https://raw.githubusercontent.com/microsoft/DNS-Challenge/master/download-dns-challenge-5-noise-ir.sh)), 48 kHz 16-bit mono assumed. Check whether the rest was dropped for a reason.

### Five best additions per GB (ranking is judgement, not measured)

| # | Set and exact files | GB | Content | Rate and bandwidth | Licence |
|---|---|---|---|---|---|
| 1 | [AVID](https://zenodo.org/records/10524873): `Repositoty 2,full band.zip` (spelled so) | 2.41 | 50 speakers, each soft, normal, loud, very loud; at least 3.8 h by size [C]; no whisper, no shouting | 44.1 kHz, 32 bit, DPA 4065 at 5 cm ([paper](https://acris.aalto.fi/ws/portalfiles/portal/140113248/1-s2.0-S0167639324000116-main.pdf)) | CC BY 4.0 [P] |
| 2 | [Thorsten emotional](https://huggingface.co/datasets/Thorsten-Voice/TV-44kHz-Full/tree/main/TV-2021.06-Emotional): `train-00000-of-00002.parquet`, `train-00001-of-00002.parquet` | 0.75 | One German speaker, 2,020 clips, 8 styles including whisper and angry; hours not stated; already denoised and levelled | Nominal 44.1 kHz, viewer shows 22.1–44.1: measure it | CC0 [P] |
| 3 | [SONYC-Backgrounds](https://zenodo.org/records/5129078): `SONYC-Backgrounds.tar.gz`; [SONYC-UST](https://zenodo.org/records/3966543): `audio-0.tar.gz`, `annotations.csv` | 0.31 + 0.72 + 0.01 | 1.2 h city background; about 2.8 h [C] of engines, machinery, alarms, music. Drop clips labelled human voice | Not stated; data rate implies at least 36 kHz [C] | CC BY 4.0 [P] |
| 4 | [ARCA23K](https://zenodo.org/records/5117901): `ARCA23K.audio.z01`–`.z04`, `ARCA23K.audio.zip`, `ARCA23K.metadata.zip` | 8.86 | 23,727 Freesound clips, 51.9 h | 44.1 kHz mono; real bandwidth varies per upload [C] | CC BY 4.0 collection; licence per clip in the metadata, keep CC0 and CC BY [P] |
| 5 | [Emozionalmente](https://zenodo.org/records/12616095): `emozionalmente.zip` | 0.56 [S] | 431 Italian amateur actors, 6,902 clips, 7 emotions | **16 kHz**, non-professional microphones: check SNR, mask the loss above 8 kHz | CC BY 4.0 [P] [OpenSLR](https://openslr.org/161/) |

Total 13.6 GB, or 4.8 GB without ARCA23K. Single parts: SONYC-UST has 19 independent archives; ARCA23K needs all five for a normal unzip; the others are whole files.

### Checked, not in the top five

- **VCTK 0.92, rest of mic1:** size not published; about half of 11.75 GB, so 5.9 GB [C]; the zip directory gives the exact value. Same 110 speakers, small gain.
- **[Hi-Fi TTS](https://www.openslr.org/109/):** one 38.5 GiB file, `hi_fi_tts_v0.tar.gz`; 291.6 h but 10 speakers; 128 kbps MP3 source, bandwidth at least 13 kHz, SNR at least 32 dB ([paper](https://ar5iv.labs.arxiv.org/html/2104.01497)); CC BY 4.0 [P].
- **[AISHELL-3](https://www.openslr.org/93/):** one 17.7 GiB file, `data_aishell3.tgz`; 218 Mandarin speakers, about 85 h, Apache 2.0; rate not on the page [P]. Best reserve for new speakers, if a partial download of the stream is acceptable [C].
- **[GLOBE_V2](https://huggingface.co/datasets/MushanW/GLOBE_V2):** 76.1 GB, CC0, 23,519 speakers; 44.1 kHz by "supersampling", so the top band is not real [P].
- **[Jenny](https://huggingface.co/datasets/reach-vb/jenny_tts_dataset):** 3.74 GB, about 30 h, 48 kHz, one speaker. Own terms: commercial use allowed, attribution in software required, model weights not mentioned [P].
- **[SIWIS](https://datashare.ed.ac.uk/handle/10283/2353):** 2.67 GB, over 10 h, one French speaker; licence is a separate file I did not read; rate not on the page [P].
- **[FSD50K](https://zenodo.org/records/4060432):** eval part 6.26 GB, 27.9 h, 8,403 of 10,231 clips CC0 or CC BY. Authors still ask to be contacted for commercial use: stays excluded [P].
- **[DEMAND](https://zenodo.org/records/1227121):** contradiction confirmed (CC BY 4.0 metadata, BY-SA 3.0 text): stays excluded [P].
- **[TAU Urban 2022 Mobile](https://zenodo.org/records/6337421):** licence id `other-nc`: excluded, closes the registry's open point [P].
- **DNS5:** no Freesound parts beyond 000 and 001, nothing named BIRDSO. The README gives no licence for its Italian, French, German, Spanish and Russian speech: do not use [P].
- **[URSing](https://zenodo.org/records/6404999):** solo singing, CC BY 4.0, one 16.8 GB zip, rate not stated [P].
- **[SingStyle111](https://dsqvival.github.io/singstyle111):** the usage agreement forbids commercial use [S]; the registry's "CC BY 4.0" should be corrected.
- **LaMIT (Italian, 44.1 kHz, 4 speakers, 100 sentences)** [S] [article](https://pmc.ncbi.nlm.nih.gov/articles/PMC9163425/): licence not verified, the page returned a CAPTCHA.
- **LibriTTS-R:** 24 kHz per the registry; not re-read.
- **Not found:** Italian studio speech at 44.1/48 kHz with a confirmed licence; shouted speech with a permissive licence; a curated CC0 Freesound noise set, or a permissive keyboard, chair or fan set, at 48 kHz on Zenodo.
