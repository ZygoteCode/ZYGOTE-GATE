# v0.2.0 - Misure

Generato da `Analysis/Python/run_v020_measurements.py` sul motore DSP 0.2.0. Comprende tutte le misure di M12 ripetute e le misure delle funzioni nuove; i risultati degli studi separati sono letti dai loro file JSON. Segnali sintetici deterministici (seed fissi) e, dove indicato, registrazioni reali (PTDB-TUG, VocalSet: copie locali, nessuna ridistribuzione).


## Gate - soglie e isteresi (rampa lenta di sinusoide 1 kHz, soglia -50 dBFS, isteresi 6 dB)

| Detector | Livello di apertura (dBFS) | Livello di chiusura (dBFS) |
|---|---|---|
| Peak | -50.00 | -55.65 |
| RMS | -49.93 | -56.17 |
| Hybrid | -50.00 | -56.03 |

## Gate - attack, hold, release, range (burst a -20 dBFS)

| Attack imp./mis. (ms) | Hold imp./mis. (ms) | Release imp./mis. (ms) | Range mis. (dB) |
|---|---|---|---|
| 1.0 / 0.98 | 50.0 / 50.00 | 100.0 / 99.81 | 60.00 |
| 5.0 / 4.90 | 100.0 / 100.04 | 300.0 / 299.44 | 60.00 |
| 0.2 / 0.19 | 20.0 / 20.00 | 50.0 / 49.90 | 60.00 |

## Gate - click all'apertura (energia > 8 kHz relativa, tono 1 kHz; più basso = meno click)

| Attack | ZSCA (curva S) | Baseline (one-pole, stessa durata 10-90 %) |
|---|---|---|
| 0.2 ms | -68.3 dB | -69.1 dB |
| 1.0 ms | -102.0 dB | -82.8 dB |
| 3.0 ms | -120.2 dB | -92.1 dB |

## Corpus vocale sintetico etichettato (4 voci x 20 s, floor -56...-70 dBFS, T60 0.15-0.4 s; gate a -38 dBFS, hold 30 ms, release 100 ms)

Variazione di livello (output - input, dB) per tipo di segmento; `pause std` = deviazione standard del livello in pausa (pumping/chatter, più basso è meglio); `transizioni/s` = cambi aperto/chiuso del gate.

| Configurazione | Parole | Code | Code tarde | Consonanti finali | Respiri | Pause | pause std | transizioni/s |
|---|---|---|---|---|---|---|---|---|
| ZSCA gate, preserve 0 % | -0.00 | -0.03 | -0.00 | 0.00 | -3.37 | -40.02 | 1.71 | 1.65 |
| ZSCA gate, preserve 60 % | -0.00 | -0.02 | -0.00 | 0.00 | -3.33 | -39.91 | 1.98 | 0.93 |
| ZSCA gate, preserve 100 % | -0.00 | -0.02 | -0.00 | 0.00 | -3.33 | -37.24 | 2.69 | 0.70 |
| ZSCA gate, preserve 60 %, breath 60 % | -0.00 | -0.02 | -0.00 | 0.00 | -2.11 | -39.91 | 1.98 | 0.93 |
| ZSCA gate + expander (coordinated) | -0.01 | -0.04 | -0.00 | -0.00 | -3.45 | -39.91 | 1.91 | 0.93 |
| ZSCA gate + expander (serial) | -0.01 | -0.05 | -0.00 | -0.00 | -3.47 | -54.06 | 2.49 | 0.93 |
| Baseline gate | -0.00 | -0.05 | -0.57 | 0.00 | -7.01 | -40.00 | 1.70 | 2.15 |
| Baseline gate, long release | -0.00 | -0.05 | -0.18 | 0.00 | -6.99 | -37.75 | 2.55 | 1.95 |
| Baseline expander | -0.04 | -0.21 | -2.35 | -0.06 | -8.50 | -28.77 | 3.10 | 2.10 |

## Expander - curva statica (sinusoide a gradini, soglia -40 dBFS)

- Custom 2:1 hard: errore massimo rispetto alla teoria 0.11 dB
- Custom 4:1 knee 12: errore massimo rispetto alla teoria 0.11 dB

## Dynamic Floor Management (rumore rosa -70 dBFS + parlato, gradino a -55 dBFS a 15 s)

- errore medio 5-15 s: 0.06 dB (max 2.15 dB)
- tempo per seguire il gradino di +15 dB: 7.49 s; errore 25-30 s: 0.88 dB
- confidenza media dopo 5 s: 0.82

## Limiter - picchi massimi su segnali di stress (ceiling -1 dBFS, +6 dB di drive, 44.1/48/96 kHz)

| Limiter | Sample peak max (dBFS) | True peak max (dBTP, riferimento 32x) |
|---|---|---|
| ZSCA sample-peak | -1.000 | 2.384 |
| ZSCA true-peak 4x | -1.000 | -0.968 |
| ZSCA true-peak 8x | -1.000 | -0.998 |
| Baseline simple | 6.649 | 6.650 |
| Baseline lookahead | -0.636 | 1.856 |

## Limiter - distorsione con 6 dB di riduzione

- THD 100 Hz, 6 dB GR (dB): ZSCA transient 0 % -163.1, ZSCA transient 100 % -163.1, Baseline lookahead -50.7, Baseline simple -39.6
- THD 1000 Hz, 6 dB GR (dB): ZSCA transient 0 % -159.5, ZSCA transient 100 % -159.5, Baseline lookahead -155.2, Baseline simple -59.3
- SMPTE IMD 60 Hz + 7 kHz, 6 dB GR (dB): ZSCA transient 0 % -68.8, ZSCA transient 100 % -68.3, Baseline lookahead -39.5

## Limiter - risposta in frequenza senza riduzione e latenza (48 kHz; rumore bianco -20 dBFS, funzione di trasferimento Pxy/Pxx su tutto il segnale, band guard attiva)

| Configurazione | Latenza (campioni) | Deviazione max 40 Hz-18 kHz (dB) |
|---|---|---|
| OS 1x, soft clip 0 % | 183 | 0.001 |
| OS 1x, soft clip 20 % | 183 | 0.001 |
| OS 4x, soft clip 0 % | 247 | 0.001 |
| OS 4x, soft clip 20 % | 247 | 0.001 |
| OS 8x, soft clip 0 % | 250 | 0.001 |
| OS 8x, soft clip 20 % | 250 | 0.002 |

## Stereo - differenza di guadagno tra i canali (segnale asimmetrico; band guard spenta: la metrica uscita/ingresso campione per campione vale solo per un percorso a puro guadagno)

- link 0 %: p95 21.00 dB, max 26.85 dB
- link 50 %: p95 6.85 dB, max 26.85 dB
- link 100 %: p95 0.00 dB, max 0.00 dB

## Transienti (burst percussivi, circa 6 dB di riduzione; band guard spenta: la metrica d'energia conterebbe anche il rumore bianco sopra 0.475 fs tolto dalla guardia, -0.22 dB)

- ZSCA transient awareness 100 %: 3 ms prima del colpo -0.10 dB, 100 ms dopo -1.53 dB, picco in uscita -1.16 dBFS
- ZSCA transient awareness 0 %: 3 ms prima del colpo -0.39 dB, 100 ms dopo -1.48 dB, picco in uscita -1.16 dBFS
- Baseline lookahead limiter: 3 ms prima del colpo -0.54 dB, 100 ms dopo -1.16 dB, picco in uscita -0.90 dBFS



## True peak e band guard (stessi segnali di stress, ceiling -1 dBTP, +6 dB di drive, 44.1/48/96 kHz)

| Configurazione | True peak max (dBTP, riferimento FFT 32x) |
|---|---|
| 4x, guard on | -0.968 |
| 4x, guard off | -0.385 |
| 8x, guard on | -0.998 |
| 8x, guard off | -0.386 |

## Modalità di latenza (48 kHz, preset Podcast, lookahead 1.5 ms)

| Modalità | Riportata (campioni) | Misurata (impulso) | ms |
|---|---|---|---|
| Standard, true peak 1x | 255 | 255 | 5.31 |
| Standard, 4x | 319 | 319 | 6.65 |
| Standard, 8x | 322 | 322 | 6.71 |
| Compact (sample peak) | 72 | 72 | 1.5 |
| Zero | 0 | 0 | 0.0 |
| Standard, fixed latency | 1138 | 1138 | 23.71 |

## Loudness (meter integrato del plugin, casi EBU Tech 3341)

- case 1: 1 kHz at -23 dBFS (20 s): -22.99 LUFS (atteso -23.0)
- case 3: -36 / -23 / -36 dBFS (10 / 60 / 10 s): -23.01 LUFS (atteso -23.0)

## Consonant cue (burst debole 150 ms dopo una vocale, impostazioni veloci)

- with consonant cue: livello del burst -0.32 dB rispetto all'ingresso
- without (v0.1 behaviour): livello del burst -14.73 dB rispetto all'ingresso

## Duck (tappeto 330 Hz, key vocale sul sidechain esterno, range 12 dB)

- prima della key -0.00 dB, durante -12.00 dB (range -12.0 dB), ritorno entro 0.5 dB 0.56 s dopo la fine della key (hold 50 ms + release 200 ms)

## Soglia adattiva (rumore bianco -50 dBFS, poi una vocale)

- adaptive, offset 18 dB: rumore -30.00 dB, voce 0.00 dB, transizioni/s nel rumore 0.00, soglia a 5 s -28.97 dBFS (floor -46.97)
- absolute -50 dBFS: rumore 0.00 dB, voce 0.00 dB, transizioni/s nel rumore 0.00, soglia a 5 s -50.00 dBFS (floor -46.97)

## Uscita sicura (+6 dB di output gain, limiter sample peak a -1 dBFS)

- Safe Output on: picco d'uscita -1.000 dBFS
- Safe Output off: picco d'uscita 5.000 dBFS

## Floor tracking su programma continuo (`run_floor_stress.py`, rumore rosa -60 dBFS, floor vero -57 dB AES17)

| Segnale | Errore medio (dB) | Errore max (dB) | Tempo oltre +6 dB | Guadagno sul programma (media / 5° perc., dB) |
|---|---|---|---|---|
| continuous singing (VocalSet) | -30.10 | -25.27 | 0.0 % | 0.00 / 0.00 |
| continuous music (synthetic) | -31.42 | -31.05 | 0.0 % | 0.00 / 0.00 |
| speech with pauses (reference) | -1.97 | -0.03 | 0.0 % | -0.05 / -0.00 |
| noise lead-in, then continuous singing | -3.81 | -1.96 | 0.0 % | -0.00 / 0.00 |
| steady hum appears at 10 s | ronzio acquisito in 6.93 s | floor finale -42.89 dB (ronzio -42.00) | - | - |

## Studio expander multibanda (`research/multiband_expander_study.py`, misura shadow)

| Condizione | Rumore in meno durante il parlato, wideband / 3 bande (dB) | Pause, wideband / 3 bande (dB) | Alte del parlato, 3 bande (dB) |
|---|---|---|---|
| synthetic speech, split subtractive, white noise -60 dBFS | -0.07 / -0.09 | -14.38 / -14.38 | -0.01 |
| synthetic speech, split subtractive, pink noise -60 dBFS | -0.05 / -0.06 | -9.14 / -8.03 | -0.02 |
| synthetic speech, split subtractive, white noise -50 dBFS | -0.10 / -0.27 | -14.44 / -14.43 | -0.07 |
| synthetic speech, split ideal, white noise -60 dBFS | -0.07 / -6.64 | -14.38 / -14.15 | -9.06 |
| synthetic speech, split ideal, pink noise -60 dBFS | -0.05 / -0.61 | -9.14 / -7.93 | -8.47 |
| synthetic speech, split ideal, white noise -50 dBFS | -0.10 / -6.98 | -14.44 / -14.36 | -11.44 |
| real speech (PTDB-TUG), split subtractive, white noise -60 dBFS | -0.03 / -0.08 | -14.39 / -14.45 | -0.01 |
| real speech (PTDB-TUG), split subtractive, pink noise -60 dBFS | -0.01 / -0.10 | -5.77 / -4.68 | -0.00 |
| real speech (PTDB-TUG), split subtractive, white noise -50 dBFS | -0.19 / -0.39 | -14.59 / -14.54 | -0.02 |
| real speech (PTDB-TUG), split ideal, white noise -60 dBFS | -0.03 / -1.27 | -14.39 / -13.35 | -0.03 |
| real speech (PTDB-TUG), split ideal, pink noise -60 dBFS | -0.01 / -0.09 | -5.77 / -4.54 | -0.00 |
| real speech (PTDB-TUG), split ideal, white noise -50 dBFS | -0.19 / -3.41 | -14.59 / -14.28 | -0.16 |

## Preset su registrazioni reali, prima della ritaratura (`run_real_recordings.py`)

| Categoria | Preset | Materiale | Rumore (dBFS) | Voce (dB) | Voce debole (dB) | Pause (dB) | Transizioni/s |
|---|---|---|---|---|---|---|---|
| Combined Processing | Audiobook Complete | speech | -70 | -0.00 | -0.11 | -11.84 | 0.40 |
| Combined Processing | Audiobook Complete | speech | -62 | -0.00 | -0.27 | -8.63 | 0.02 |
| Combined Processing | Audiobook Complete | speech | -54 | -0.00 | -0.53 | -11.71 | 0.00 |
| Combined Processing | Broadcast Complete | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Combined Processing | Broadcast Complete | speech | -62 | -0.00 | -1.44 | -40.00 | 0.44 |
| Combined Processing | Broadcast Complete | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Combined Processing | Choir Complete | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Combined Processing | Choir Complete | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Combined Processing | Choir Complete | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Combined Processing | Complete Vocal Cleanup | speech | -70 | -0.00 | -0.72 | -29.85 | 0.69 |
| Combined Processing | Complete Vocal Cleanup | speech | -62 | -0.00 | -0.72 | -11.84 | 0.01 |
| Combined Processing | Complete Vocal Cleanup | speech | -54 | -0.00 | -0.66 | -14.01 | 0.01 |
| Combined Processing | Home Studio Complete | speech | -70 | -0.00 | -0.14 | -29.85 | 0.69 |
| Combined Processing | Home Studio Complete | speech | -62 | -0.00 | -0.34 | -11.78 | 0.01 |
| Combined Processing | Home Studio Complete | speech | -54 | -0.00 | -0.67 | -14.58 | 0.01 |
| Combined Processing | Interview Complete | speech | -70 | -0.00 | -0.11 | -22.39 | 0.46 |
| Combined Processing | Interview Complete | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Combined Processing | Interview Complete | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Combined Processing | Live Stream Complete | speech | -70 | -0.00 | -0.24 | -30.00 | 0.38 |
| Combined Processing | Live Stream Complete | speech | -62 | -0.00 | -0.44 | -8.40 | 0.04 |
| Combined Processing | Live Stream Complete | speech | -54 | -0.00 | -0.84 | -17.63 | 0.01 |
| Combined Processing | Natural Dialogue | speech | -70 | -0.00 | -0.11 | -19.14 | 0.46 |
| Combined Processing | Natural Dialogue | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Combined Processing | Natural Dialogue | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Combined Processing | Noise and Peak Control | speech | -70 | -0.00 | -0.26 | -30.00 | 0.38 |
| Combined Processing | Noise and Peak Control | speech | -62 | -0.00 | -0.48 | -8.40 | 0.04 |
| Combined Processing | Noise and Peak Control | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Combined Processing | Podcast Complete | speech | -70 | -0.00 | -0.11 | -22.39 | 0.46 |
| Combined Processing | Podcast Complete | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Combined Processing | Podcast Complete | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Combined Processing | Professional Streaming | speech | -70 | -0.00 | -0.26 | -30.00 | 0.38 |
| Combined Processing | Professional Streaming | speech | -62 | -0.00 | -0.48 | -8.40 | 0.04 |
| Combined Processing | Professional Streaming | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Combined Processing | Rap Vocal Complete | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Combined Processing | Rap Vocal Complete | speech | -62 | -0.00 | -1.44 | -40.00 | 0.47 |
| Combined Processing | Rap Vocal Complete | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Combined Processing | Singing Protection | speech | -70 | -0.00 | -0.20 | -4.31 | 0.15 |
| Combined Processing | Singing Protection | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Combined Processing | Singing Protection | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Combined Processing | Studio Vocal Control | speech | -70 | -0.00 | -0.16 | -29.85 | 0.69 |
| Combined Processing | Studio Vocal Control | speech | -62 | -0.00 | -0.37 | -11.79 | 0.01 |
| Combined Processing | Studio Vocal Control | speech | -54 | -0.00 | -0.72 | -14.62 | 0.01 |
| Combined Processing | Transparent Complete | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Combined Processing | Transparent Complete | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Combined Processing | Transparent Complete | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Combined Processing | Voice-Over Complete | speech | -70 | -0.00 | -1.44 | -42.00 | 0.47 |
| Combined Processing | Voice-Over Complete | speech | -62 | -0.00 | -1.44 | -42.00 | 0.44 |
| Combined Processing | Voice-Over Complete | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Expansion | Adaptive Floor Expansion | speech | -70 | -0.00 | -0.15 | -17.75 | 0.00 |
| Expansion | Adaptive Floor Expansion | speech | -62 | -0.00 | -0.36 | -17.87 | 0.00 |
| Expansion | Adaptive Floor Expansion | speech | -54 | -0.00 | -0.70 | -17.55 | 0.00 |
| Expansion | Background Reduction | speech | -70 | -0.00 | -0.22 | -19.83 | 0.00 |
| Expansion | Background Reduction | speech | -62 | -0.00 | -0.41 | -19.88 | 0.00 |
| Expansion | Background Reduction | speech | -54 | -0.00 | -0.77 | -19.48 | 0.00 |
| Expansion | Bleed Reduction | speech | -70 | -0.01 | -1.56 | -18.00 | 0.00 |
| Expansion | Bleed Reduction | speech | -62 | -0.01 | -1.55 | -17.90 | 0.00 |
| Expansion | Bleed Reduction | speech | -54 | -0.00 | -1.38 | -10.86 | 0.00 |
| Expansion | Breath-Friendly Expansion | speech | -70 | -0.00 | -0.19 | -9.33 | 0.00 |
| Expansion | Breath-Friendly Expansion | speech | -62 | -0.00 | -0.18 | -6.09 | 0.00 |
| Expansion | Breath-Friendly Expansion | speech | -54 | -0.00 | -0.10 | -2.23 | 0.00 |
| Expansion | Gentle Expansion | speech | -70 | -0.00 | -0.12 | -7.18 | 0.00 |
| Expansion | Gentle Expansion | speech | -62 | -0.00 | -0.09 | -3.51 | 0.00 |
| Expansion | Gentle Expansion | speech | -54 | -0.00 | -0.02 | -0.55 | 0.00 |
| Expansion | Hum Bed Reduction | speech | -70 | -0.00 | -0.20 | -17.94 | 0.00 |
| Expansion | Hum Bed Reduction | speech | -62 | -0.00 | -0.41 | -17.98 | 0.00 |
| Expansion | Hum Bed Reduction | speech | -54 | -0.00 | -0.93 | -17.80 | 0.00 |
| Expansion | Natural Expansion | speech | -70 | -0.00 | -0.72 | -15.00 | 0.00 |
| Expansion | Natural Expansion | speech | -62 | -0.00 | -0.72 | -15.00 | 0.00 |
| Expansion | Natural Expansion | speech | -54 | -0.00 | -0.66 | -14.01 | 0.00 |
| Expansion | Overhead Expansion | speech | -70 | -0.00 | -1.13 | -10.00 | 0.00 |
| Expansion | Overhead Expansion | speech | -62 | -0.00 | -1.10 | -8.74 | 0.00 |
| Expansion | Overhead Expansion | speech | -54 | -0.00 | -0.93 | -4.99 | 0.00 |
| Expansion | Reverb Tail Tamer | speech | -70 | -0.00 | -1.24 | -20.00 | 0.00 |
| Expansion | Reverb Tail Tamer | speech | -62 | -0.00 | -1.22 | -20.00 | 0.00 |
| Expansion | Reverb Tail Tamer | speech | -54 | -0.00 | -1.09 | -18.93 | 0.00 |
| Expansion | Room Control | speech | -70 | -0.00 | -0.97 | -20.00 | 0.00 |
| Expansion | Room Control | speech | -62 | -0.00 | -0.96 | -20.00 | 0.00 |
| Expansion | Room Control | speech | -54 | -0.00 | -0.81 | -14.29 | 0.00 |
| Expansion | Strong Expansion | speech | -70 | -0.01 | -2.07 | -30.00 | 0.00 |
| Expansion | Strong Expansion | speech | -62 | -0.01 | -2.06 | -30.00 | 0.00 |
| Expansion | Strong Expansion | speech | -54 | -0.01 | -2.01 | -30.00 | 0.00 |
| Expansion | Studio Expansion | speech | -70 | -0.00 | -0.61 | -17.97 | 0.00 |
| Expansion | Studio Expansion | speech | -62 | -0.00 | -0.60 | -17.32 | 0.00 |
| Expansion | Studio Expansion | speech | -54 | -0.00 | -0.47 | -9.44 | 0.00 |
| Gate | Bass Amp Gate | speech | -70 | 0.00 | 0.00 | -39.97 | 0.63 |
| Gate | Bass Amp Gate | speech | -62 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Bass Amp Gate | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Drum Gate | speech | -70 | -0.00 | -0.13 | -50.00 | 1.59 |
| Gate | Drum Gate | speech | -62 | -0.00 | -0.11 | -50.00 | 1.53 |
| Gate | Drum Gate | speech | -54 | -0.00 | -0.04 | -13.15 | 0.87 |
| Gate | Fast Gate | speech | -70 | -0.00 | -0.00 | -40.00 | 0.82 |
| Gate | Fast Gate | speech | -62 | 0.00 | 0.00 | -1.63 | 0.21 |
| Gate | Fast Gate | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Floor-Target Gate | speech | -70 | 0.00 | 0.00 | -3.91 | 0.54 |
| Gate | Floor-Target Gate | speech | -62 | 0.00 | 0.00 | 0.00 | 0.02 |
| Gate | Floor-Target Gate | speech | -54 | 0.00 | 0.00 | 0.00 | 0.00 |
| Gate | Gentle Gate | speech | -70 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Gentle Gate | speech | -62 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Gentle Gate | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Guitar Gate | speech | -70 | 0.00 | 0.00 | -33.79 | 0.58 |
| Gate | Guitar Gate | speech | -62 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Guitar Gate | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Hi-Hat Cleanup | speech | -70 | -0.02 | -1.25 | -24.00 | 2.14 |
| Gate | Hi-Hat Cleanup | speech | -62 | -0.02 | -1.25 | -24.00 | 2.11 |
| Gate | Hi-Hat Cleanup | speech | -54 | -0.02 | -1.20 | -24.00 | 2.03 |
| Gate | Instrument Gate | speech | -70 | 0.00 | 0.00 | -40.00 | 0.67 |
| Gate | Instrument Gate | speech | -62 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Instrument Gate | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Kick Gate | speech | -70 | -0.09 | -4.93 | -50.00 | 2.02 |
| Gate | Kick Gate | speech | -62 | -0.08 | -4.88 | -50.00 | 2.00 |
| Gate | Kick Gate | speech | -54 | -0.07 | -4.36 | -50.00 | 1.97 |
| Gate | Low Noise Floor | speech | -70 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Low Noise Floor | speech | -62 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Low Noise Floor | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Snare Gate | speech | -70 | -0.00 | -0.20 | -50.00 | 1.56 |
| Gate | Snare Gate | speech | -62 | -0.00 | -0.20 | -50.00 | 1.53 |
| Gate | Snare Gate | speech | -54 | -0.00 | -0.17 | -50.00 | 1.47 |
| Gate | Strict Silence | speech | -70 | -0.00 | -0.02 | -90.00 | 0.49 |
| Gate | Strict Silence | speech | -62 | -0.00 | -0.01 | -90.00 | 0.47 |
| Gate | Strict Silence | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Tom Gate | speech | -70 | -0.00 | -0.10 | -50.00 | 1.19 |
| Gate | Tom Gate | speech | -62 | -0.00 | -0.09 | -50.00 | 1.16 |
| Gate | Tom Gate | speech | -54 | -0.00 | -0.04 | -11.30 | 0.70 |
| Gate | Vocal Tail Safe | speech | -70 | 0.00 | 0.00 | -2.18 | 0.14 |
| Gate | Vocal Tail Safe | speech | -62 | 0.00 | 0.00 | 0.00 | 0.01 |
| Gate | Vocal Tail Safe | speech | -54 | 0.00 | 0.00 | 0.00 | 0.01 |
| Podcast | Audiobook | speech | -70 | -0.00 | -0.11 | -23.93 | 0.47 |
| Podcast | Audiobook | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Podcast | Audiobook | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Deep Narration | speech | -70 | -0.00 | -0.10 | -21.60 | 0.43 |
| Podcast | Deep Narration | speech | -62 | -0.00 | -0.26 | -8.72 | 0.01 |
| Podcast | Deep Narration | speech | -54 | -0.00 | -0.52 | -11.62 | 0.01 |
| Podcast | Field Interview | speech | -70 | -0.00 | -0.25 | -24.00 | 0.38 |
| Podcast | Field Interview | speech | -62 | -0.00 | -0.43 | -9.20 | 0.15 |
| Podcast | Field Interview | speech | -54 | -0.00 | -0.81 | -17.70 | 0.01 |
| Podcast | Interview | speech | -70 | -0.00 | -0.11 | -21.04 | 0.49 |
| Podcast | Interview | speech | -62 | -0.00 | -0.26 | -5.60 | 0.01 |
| Podcast | Interview | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Intimate Dialogue | speech | -70 | -0.00 | -0.11 | -17.24 | 0.44 |
| Podcast | Intimate Dialogue | speech | -62 | -0.00 | -0.27 | -7.44 | 0.01 |
| Podcast | Intimate Dialogue | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Natural Podcast | speech | -70 | -0.00 | -0.11 | -22.39 | 0.46 |
| Podcast | Natural Podcast | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Podcast | Natural Podcast | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Panel Discussion | speech | -70 | -0.00 | -0.11 | -14.25 | 0.41 |
| Podcast | Panel Discussion | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Podcast | Panel Discussion | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Phone-Quality Guest | speech | -70 | -0.01 | -2.44 | -24.00 | 0.46 |
| Podcast | Phone-Quality Guest | speech | -62 | -0.01 | -2.44 | -24.00 | 0.46 |
| Podcast | Phone-Quality Guest | speech | -54 | -0.01 | -2.41 | -24.00 | 0.38 |
| Podcast | Professional Speech | speech | -70 | -0.00 | -1.44 | -32.00 | 0.47 |
| Podcast | Professional Speech | speech | -62 | -0.00 | -1.44 | -32.00 | 0.44 |
| Podcast | Professional Speech | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Podcast | Radio Dialogue | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Podcast | Radio Dialogue | speech | -62 | -0.00 | -1.44 | -40.00 | 0.44 |
| Podcast | Radio Dialogue | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Podcast | Remote Conversation | speech | -70 | -0.00 | -0.24 | -20.00 | 0.38 |
| Podcast | Remote Conversation | speech | -62 | -0.00 | -0.44 | -8.38 | 0.04 |
| Podcast | Remote Conversation | speech | -54 | -0.00 | -0.84 | -17.63 | 0.01 |
| Podcast | Solo Commentary | speech | -70 | -0.00 | -0.11 | -26.90 | 0.47 |
| Podcast | Solo Commentary | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Podcast | Solo Commentary | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Streaming Voice | speech | -70 | -0.00 | -0.26 | -30.00 | 0.38 |
| Podcast | Streaming Voice | speech | -62 | -0.00 | -0.48 | -8.40 | 0.04 |
| Podcast | Streaming Voice | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Podcast | Two-Host Studio | speech | -70 | -0.00 | -0.12 | -24.00 | 0.35 |
| Podcast | Two-Host Studio | speech | -62 | -0.00 | -0.27 | -24.00 | 0.35 |
| Podcast | Two-Host Studio | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Video Call Guest | speech | -70 | -0.00 | -0.26 | -21.87 | 0.38 |
| Podcast | Video Call Guest | speech | -62 | -0.00 | -0.48 | -6.63 | 0.04 |
| Podcast | Video Call Guest | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Podcast | Whisper ASMR Voice | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Podcast | Whisper ASMR Voice | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Podcast | Whisper ASMR Voice | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Singing | Acoustic Vocal | singing | -70 | -0.00 | -0.01 | -2.37 | 0.01 |
| Singing | Acoustic Vocal | singing | -60 | -0.00 | -0.01 | -5.02 | 0.00 |
| Singing | Backing Vocal | singing | -70 | -0.00 | -0.05 | -28.59 | 0.19 |
| Singing | Backing Vocal | singing | -60 | -0.00 | -0.05 | -14.77 | 0.00 |
| Singing | Breathy Vocal | singing | -70 | -0.00 | -0.01 | -3.89 | 0.06 |
| Singing | Breathy Vocal | singing | -60 | -0.00 | -0.01 | -5.02 | 0.00 |
| Singing | Choir Section | singing | -70 | -0.00 | -0.01 | -6.80 | 0.00 |
| Singing | Choir Section | singing | -60 | -0.00 | -0.00 | -2.63 | 0.00 |
| Singing | Dynamic Singer | singing | -70 | -0.00 | -0.01 | -4.00 | 0.05 |
| Singing | Dynamic Singer | singing | -60 | -0.00 | -0.03 | -9.31 | 0.00 |
| Singing | Intimate Singing | singing | -70 | -0.00 | -0.01 | -8.57 | 0.00 |
| Singing | Intimate Singing | singing | -60 | -0.00 | -0.01 | -5.02 | 0.00 |
| Singing | Jazz Vocal | singing | -70 | -0.00 | -0.01 | -3.41 | 0.05 |
| Singing | Jazz Vocal | singing | -60 | -0.00 | -0.01 | -5.02 | 0.00 |
| Singing | Live Vocal | singing | -70 | -0.00 | -0.01 | -25.11 | 0.20 |
| Singing | Live Vocal | singing | -60 | -0.00 | -0.04 | -24.48 | 0.17 |
| Singing | Natural Lead | singing | -70 | -0.00 | -0.01 | -3.92 | 0.05 |
| Singing | Natural Lead | singing | -60 | -0.00 | -0.01 | -5.02 | 0.00 |
| Singing | Opera Voice | singing | -70 | -0.00 | -0.01 | -6.80 | 0.00 |
| Singing | Opera Voice | singing | -60 | -0.00 | -0.00 | -2.63 | 0.00 |
| Singing | Pop Lead | singing | -70 | -0.00 | -0.05 | -27.57 | 0.18 |
| Singing | Pop Lead | singing | -60 | -0.00 | -0.05 | -14.75 | 0.00 |
| Singing | Powerful Lead | singing | -70 | -0.00 | -0.01 | -12.54 | 0.11 |
| Singing | Powerful Lead | singing | -60 | -0.00 | -0.01 | -4.36 | 0.00 |
| Singing | Rap Vocal | singing | -70 | -0.00 | -0.14 | -39.02 | 0.28 |
| Singing | Rap Vocal | singing | -60 | -0.00 | -0.14 | -38.15 | 0.26 |
| Singing | Rock Vocal | singing | -70 | -0.00 | -0.14 | -34.44 | 0.26 |
| Singing | Rock Vocal | singing | -60 | -0.00 | -0.14 | -33.70 | 0.25 |
| Singing | Soft Ballad | singing | -70 | -0.00 | -0.01 | -2.97 | 0.05 |
| Singing | Soft Ballad | singing | -60 | -0.00 | -0.01 | -5.02 | 0.00 |
| Singing | Vocal Stack | singing | -70 | -0.00 | -0.05 | -29.77 | 0.20 |
| Singing | Vocal Stack | singing | -60 | -0.00 | -0.05 | -14.77 | 0.00 |
| Streaming and Live | Church Speech | speech | -70 | -0.00 | -0.11 | -13.79 | 0.46 |
| Streaming and Live | Church Speech | speech | -62 | -0.00 | -0.27 | -7.01 | 0.01 |
| Streaming and Live | Church Speech | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Streaming and Live | Conference Room | speech | -70 | -0.00 | -0.26 | -18.00 | 0.37 |
| Streaming and Live | Conference Room | speech | -62 | -0.00 | -0.48 | -8.36 | 0.04 |
| Streaming and Live | Conference Room | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Streaming and Live | Gaming Stream | speech | -70 | -0.00 | -0.29 | -28.62 | 0.38 |
| Streaming and Live | Gaming Stream | speech | -62 | -0.00 | -0.49 | -8.81 | 0.01 |
| Streaming and Live | Gaming Stream | speech | -54 | -0.00 | -0.98 | -17.75 | 0.01 |
| Streaming and Live | Just Chatting | speech | -70 | -0.00 | -0.26 | -22.00 | 0.38 |
| Streaming and Live | Just Chatting | speech | -62 | -0.00 | -0.48 | -8.39 | 0.04 |
| Streaming and Live | Just Chatting | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Streaming and Live | Lecture Hall | speech | -70 | -0.00 | -0.12 | -19.14 | 0.46 |
| Streaming and Live | Lecture Hall | speech | -62 | -0.00 | -0.28 | -8.64 | 0.01 |
| Streaming and Live | Lecture Hall | speech | -54 | -0.00 | -0.57 | -11.73 | 0.01 |
| Streaming and Live | Live Music Stream | speech | -70 | -0.00 | -0.20 | -4.23 | 0.15 |
| Streaming and Live | Live Music Stream | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Streaming and Live | Live Music Stream | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Streaming and Live | Live Stage Vocal | speech | -70 | -0.00 | -0.30 | -30.00 | 0.34 |
| Streaming and Live | Live Stage Vocal | speech | -62 | -0.00 | -0.50 | -30.00 | 0.34 |
| Streaming and Live | Live Stage Vocal | speech | -54 | -0.00 | -0.92 | -12.85 | 0.01 |
| Streaming and Live | Webinar | speech | -70 | -0.00 | -1.44 | -30.00 | 0.47 |
| Streaming and Live | Webinar | speech | -62 | -0.00 | -1.44 | -30.00 | 0.44 |
| Streaming and Live | Webinar | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Vocal Cleanup | Air Conditioner Room | speech | -70 | -0.00 | -0.18 | -40.00 | 0.47 |
| Vocal Cleanup | Air Conditioner Room | speech | -62 | -0.00 | -0.38 | -40.00 | 0.46 |
| Vocal Cleanup | Air Conditioner Room | speech | -54 | -0.00 | -0.75 | -18.51 | 0.01 |
| Vocal Cleanup | Background Noise Control | speech | -70 | -0.00 | -0.17 | -40.00 | 0.47 |
| Vocal Cleanup | Background Noise Control | speech | -62 | -0.00 | -0.38 | -40.00 | 0.44 |
| Vocal Cleanup | Background Noise Control | speech | -54 | -0.00 | -0.75 | -22.42 | 0.01 |
| Vocal Cleanup | Booth Vocal Polish | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Vocal Cleanup | Booth Vocal Polish | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Vocal Cleanup | Booth Vocal Polish | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Vocal Cleanup | Close Condenser Cleanup | speech | -70 | -0.00 | -0.73 | -34.72 | 0.64 |
| Vocal Cleanup | Close Condenser Cleanup | speech | -62 | -0.00 | -0.73 | -10.05 | 0.01 |
| Vocal Cleanup | Close Condenser Cleanup | speech | -54 | -0.00 | -0.67 | -14.15 | 0.01 |
| Vocal Cleanup | Computer Fan Noise | speech | -70 | -0.00 | -0.27 | -30.00 | 0.38 |
| Vocal Cleanup | Computer Fan Noise | speech | -62 | -0.00 | -0.45 | -12.04 | 0.21 |
| Vocal Cleanup | Computer Fan Noise | speech | -54 | -0.00 | -0.88 | -17.74 | 0.01 |
| Vocal Cleanup | Dynamic Microphone Cleanup | speech | -70 | -0.00 | -0.42 | -24.78 | 0.35 |
| Vocal Cleanup | Dynamic Microphone Cleanup | speech | -62 | -0.00 | -0.42 | -14.98 | 0.01 |
| Vocal Cleanup | Dynamic Microphone Cleanup | speech | -54 | -0.00 | -0.25 | -6.65 | 0.01 |
| Vocal Cleanup | Gentle Room Noise | speech | -70 | -0.00 | -0.12 | -5.98 | 0.01 |
| Vocal Cleanup | Gentle Room Noise | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Vocal Cleanup | Gentle Room Noise | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Vocal Cleanup | Headset Microphone | speech | -70 | -0.00 | -0.27 | -30.00 | 0.37 |
| Vocal Cleanup | Headset Microphone | speech | -62 | -0.00 | -0.48 | -30.00 | 0.35 |
| Vocal Cleanup | Headset Microphone | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Vocal Cleanup | Home Studio Cleanup | speech | -70 | -0.00 | -0.14 | -27.85 | 0.64 |
| Vocal Cleanup | Home Studio Cleanup | speech | -62 | -0.00 | -0.34 | -11.33 | 0.01 |
| Vocal Cleanup | Home Studio Cleanup | speech | -54 | -0.00 | -0.67 | -14.58 | 0.01 |
| Vocal Cleanup | Intimate Recording | speech | -70 | -0.00 | -0.20 | -9.33 | 0.01 |
| Vocal Cleanup | Intimate Recording | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Vocal Cleanup | Intimate Recording | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Vocal Cleanup | Laptop Microphone Rescue | speech | -70 | -0.00 | -0.29 | -32.00 | 0.38 |
| Vocal Cleanup | Laptop Microphone Rescue | speech | -62 | -0.00 | -0.49 | -10.87 | 0.17 |
| Vocal Cleanup | Laptop Microphone Rescue | speech | -54 | -0.00 | -0.92 | -21.62 | 0.01 |
| Vocal Cleanup | Lavalier Cleanup | speech | -70 | -0.00 | -0.11 | -27.79 | 0.41 |
| Vocal Cleanup | Lavalier Cleanup | speech | -62 | -0.00 | -0.27 | -6.81 | 0.17 |
| Vocal Cleanup | Lavalier Cleanup | speech | -54 | -0.00 | -0.53 | -11.75 | 0.01 |
| Vocal Cleanup | Quiet Room Recording | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Vocal Cleanup | Quiet Room Recording | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Vocal Cleanup | Quiet Room Recording | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Vocal Cleanup | Ribbon Microphone Cleanup | speech | -70 | -0.00 | -0.32 | -4.60 | 0.11 |
| Vocal Cleanup | Ribbon Microphone Cleanup | speech | -62 | -0.00 | -0.31 | -8.47 | 0.01 |
| Vocal Cleanup | Ribbon Microphone Cleanup | speech | -54 | -0.00 | -0.24 | -4.51 | 0.01 |
| Vocal Cleanup | Street Noise Through Window | speech | -70 | -0.00 | -1.45 | -40.00 | 0.37 |
| Vocal Cleanup | Street Noise Through Window | speech | -62 | -0.00 | -1.44 | -40.00 | 0.35 |
| Vocal Cleanup | Street Noise Through Window | speech | -54 | -0.00 | -1.39 | -20.00 | 0.01 |
| Vocal Cleanup | Studio Vocal Cleanup | speech | -70 | -0.00 | -0.72 | -29.85 | 0.69 |
| Vocal Cleanup | Studio Vocal Cleanup | speech | -62 | -0.00 | -0.72 | -11.84 | 0.01 |
| Vocal Cleanup | Studio Vocal Cleanup | speech | -54 | -0.00 | -0.66 | -14.01 | 0.01 |
| Vocal Cleanup | Untreated Room Tails | speech | -70 | -0.00 | -0.76 | -30.00 | 0.69 |
| Vocal Cleanup | Untreated Room Tails | speech | -62 | -0.00 | -0.76 | -15.34 | 0.01 |
| Vocal Cleanup | Untreated Room Tails | speech | -54 | -0.00 | -0.66 | -14.15 | 0.01 |
| Vocal Cleanup | USB Microphone Cleanup | speech | -70 | -0.00 | -0.26 | -30.00 | 0.38 |
| Vocal Cleanup | USB Microphone Cleanup | speech | -62 | -0.00 | -0.48 | -8.40 | 0.04 |
| Vocal Cleanup | USB Microphone Cleanup | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Voice-Over | Announcer | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Voice-Over | Announcer | speech | -62 | -0.00 | -1.44 | -40.00 | 0.46 |
| Voice-Over | Announcer | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Voice-Over | Audiobook Chapter | speech | -70 | -0.00 | -0.11 | -11.84 | 0.42 |
| Voice-Over | Audiobook Chapter | speech | -62 | -0.00 | -0.27 | -8.63 | 0.02 |
| Voice-Over | Audiobook Chapter | speech | -54 | -0.00 | -0.53 | -11.71 | 0.00 |
| Voice-Over | Character Voice | speech | -70 | -0.00 | -0.20 | -4.36 | 0.15 |
| Voice-Over | Character Voice | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Voice-Over | Character Voice | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Voice-Over | Commercial Voice-Over | speech | -70 | -0.00 | -1.44 | -45.00 | 0.47 |
| Voice-Over | Commercial Voice-Over | speech | -62 | -0.00 | -1.44 | -45.00 | 0.46 |
| Voice-Over | Commercial Voice-Over | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Voice-Over | Documentary Narration | speech | -70 | -0.00 | -0.11 | -23.76 | 0.46 |
| Voice-Over | Documentary Narration | speech | -62 | -0.00 | -0.27 | -7.85 | 0.01 |
| Voice-Over | Documentary Narration | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Voice-Over | Dubbing Dialogue | speech | -70 | -0.00 | -0.11 | -11.84 | 0.06 |
| Voice-Over | Dubbing Dialogue | speech | -62 | -0.00 | -0.27 | -8.63 | 0.02 |
| Voice-Over | Dubbing Dialogue | speech | -54 | -0.00 | -0.53 | -11.71 | 0.00 |
| Voice-Over | E-Learning Voice | speech | -70 | -0.00 | -1.44 | -34.00 | 0.47 |
| Voice-Over | E-Learning Voice | speech | -62 | -0.00 | -1.44 | -34.00 | 0.44 |
| Voice-Over | E-Learning Voice | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Voice-Over | Explainer Video | speech | -70 | -0.00 | -0.11 | -25.43 | 0.47 |
| Voice-Over | Explainer Video | speech | -62 | -0.00 | -0.27 | -8.63 | 0.01 |
| Voice-Over | Explainer Video | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Voice-Over | Meditation Voice | speech | -70 | -0.00 | -0.12 | -7.18 | 0.02 |
| Voice-Over | Meditation Voice | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Voice-Over | Meditation Voice | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Voice-Over | Trailer Voice | speech | -70 | -0.00 | -1.44 | -50.00 | 0.47 |
| Voice-Over | Trailer Voice | speech | -62 | -0.00 | -1.44 | -50.00 | 0.46 |
| Voice-Over | Trailer Voice | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |

## Preset su registrazioni reali, dopo la ritaratura (`run_real_recordings.py`)

| Categoria | Preset | Materiale | Rumore (dBFS) | Voce (dB) | Voce debole (dB) | Pause (dB) | Transizioni/s |
|---|---|---|---|---|---|---|---|
| Combined Processing | Audiobook Complete | speech | -70 | -0.00 | -0.11 | -11.84 | 0.40 |
| Combined Processing | Audiobook Complete | speech | -62 | -0.00 | -0.27 | -8.63 | 0.02 |
| Combined Processing | Audiobook Complete | speech | -54 | -0.00 | -0.53 | -11.71 | 0.00 |
| Combined Processing | Broadcast Complete | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Combined Processing | Broadcast Complete | speech | -62 | -0.00 | -1.44 | -40.00 | 0.44 |
| Combined Processing | Broadcast Complete | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Combined Processing | Choir Complete | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Combined Processing | Choir Complete | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Combined Processing | Choir Complete | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Combined Processing | Complete Vocal Cleanup | speech | -70 | -0.00 | -0.72 | -30.00 | 0.58 |
| Combined Processing | Complete Vocal Cleanup | speech | -62 | -0.00 | -0.72 | -30.00 | 0.50 |
| Combined Processing | Complete Vocal Cleanup | speech | -54 | -0.00 | -0.66 | -30.00 | 0.41 |
| Combined Processing | Home Studio Complete | speech | -70 | -0.00 | -0.14 | -30.00 | 0.58 |
| Combined Processing | Home Studio Complete | speech | -62 | -0.00 | -0.34 | -30.00 | 0.50 |
| Combined Processing | Home Studio Complete | speech | -54 | -0.00 | -0.67 | -30.00 | 0.41 |
| Combined Processing | Interview Complete | speech | -70 | -0.00 | -0.11 | -24.00 | 0.43 |
| Combined Processing | Interview Complete | speech | -62 | -0.00 | -0.27 | -24.00 | 0.37 |
| Combined Processing | Interview Complete | speech | -54 | -0.00 | -0.55 | -24.00 | 0.32 |
| Combined Processing | Live Stream Complete | speech | -70 | -0.00 | -0.24 | -30.00 | 0.43 |
| Combined Processing | Live Stream Complete | speech | -62 | -0.00 | -0.45 | -30.00 | 0.37 |
| Combined Processing | Live Stream Complete | speech | -54 | -0.00 | -0.85 | -30.00 | 0.32 |
| Combined Processing | Natural Dialogue | speech | -70 | -0.00 | -0.11 | -20.00 | 0.41 |
| Combined Processing | Natural Dialogue | speech | -62 | -0.00 | -0.27 | -20.00 | 0.37 |
| Combined Processing | Natural Dialogue | speech | -54 | -0.00 | -0.55 | -20.00 | 0.32 |
| Combined Processing | Noise and Peak Control | speech | -70 | -0.00 | -0.26 | -30.00 | 0.43 |
| Combined Processing | Noise and Peak Control | speech | -62 | -0.00 | -0.48 | -30.00 | 0.37 |
| Combined Processing | Noise and Peak Control | speech | -54 | -0.00 | -0.93 | -30.00 | 0.32 |
| Combined Processing | Podcast Complete | speech | -70 | -0.00 | -0.11 | -24.00 | 0.43 |
| Combined Processing | Podcast Complete | speech | -62 | -0.00 | -0.27 | -24.00 | 0.37 |
| Combined Processing | Podcast Complete | speech | -54 | -0.00 | -0.55 | -24.00 | 0.32 |
| Combined Processing | Professional Streaming | speech | -70 | -0.00 | -0.26 | -30.00 | 0.43 |
| Combined Processing | Professional Streaming | speech | -62 | -0.00 | -0.48 | -30.00 | 0.37 |
| Combined Processing | Professional Streaming | speech | -54 | -0.00 | -0.93 | -30.00 | 0.32 |
| Combined Processing | Rap Vocal Complete | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Combined Processing | Rap Vocal Complete | speech | -62 | -0.00 | -1.44 | -40.00 | 0.47 |
| Combined Processing | Rap Vocal Complete | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Combined Processing | Singing Protection | speech | -70 | -0.00 | -0.20 | -4.31 | 0.15 |
| Combined Processing | Singing Protection | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Combined Processing | Singing Protection | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Combined Processing | Studio Vocal Control | speech | -70 | -0.00 | -0.16 | -30.00 | 0.58 |
| Combined Processing | Studio Vocal Control | speech | -62 | -0.00 | -0.37 | -30.00 | 0.50 |
| Combined Processing | Studio Vocal Control | speech | -54 | -0.00 | -0.72 | -30.00 | 0.41 |
| Combined Processing | Transparent Complete | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Combined Processing | Transparent Complete | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Combined Processing | Transparent Complete | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Combined Processing | Voice-Over Complete | speech | -70 | -0.00 | -1.44 | -42.00 | 0.47 |
| Combined Processing | Voice-Over Complete | speech | -62 | -0.00 | -1.44 | -42.00 | 0.44 |
| Combined Processing | Voice-Over Complete | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Podcast | Audiobook | speech | -70 | -0.00 | -0.11 | -26.00 | 0.43 |
| Podcast | Audiobook | speech | -62 | -0.00 | -0.27 | -26.00 | 0.38 |
| Podcast | Audiobook | speech | -54 | -0.00 | -0.55 | -26.00 | 0.32 |
| Podcast | Deep Narration | speech | -70 | -0.00 | -0.10 | -23.98 | 0.38 |
| Podcast | Deep Narration | speech | -62 | -0.00 | -0.26 | -24.00 | 0.37 |
| Podcast | Deep Narration | speech | -54 | -0.00 | -0.53 | -24.00 | 0.31 |
| Podcast | Field Interview | speech | -70 | -0.00 | -0.25 | -24.00 | 0.46 |
| Podcast | Field Interview | speech | -62 | -0.00 | -0.43 | -24.00 | 0.37 |
| Podcast | Field Interview | speech | -54 | -0.00 | -0.85 | -24.00 | 0.31 |
| Podcast | Interview | speech | -70 | -0.00 | -0.11 | -22.00 | 0.44 |
| Podcast | Interview | speech | -62 | -0.00 | -0.27 | -22.00 | 0.40 |
| Podcast | Interview | speech | -54 | -0.00 | -0.53 | -22.00 | 0.34 |
| Podcast | Intimate Dialogue | speech | -70 | -0.00 | -0.11 | -17.99 | 0.40 |
| Podcast | Intimate Dialogue | speech | -62 | -0.00 | -0.27 | -18.00 | 0.35 |
| Podcast | Intimate Dialogue | speech | -54 | -0.00 | -0.55 | -18.00 | 0.31 |
| Podcast | Natural Podcast | speech | -70 | -0.00 | -0.11 | -24.00 | 0.43 |
| Podcast | Natural Podcast | speech | -62 | -0.00 | -0.27 | -24.00 | 0.37 |
| Podcast | Natural Podcast | speech | -54 | -0.00 | -0.55 | -24.00 | 0.32 |
| Podcast | Panel Discussion | speech | -70 | -0.00 | -0.11 | -15.97 | 0.38 |
| Podcast | Panel Discussion | speech | -62 | -0.00 | -0.27 | -16.00 | 0.35 |
| Podcast | Panel Discussion | speech | -54 | -0.00 | -0.55 | -16.00 | 0.29 |
| Podcast | Phone-Quality Guest | speech | -70 | -0.01 | -2.44 | -24.00 | 0.46 |
| Podcast | Phone-Quality Guest | speech | -62 | -0.01 | -2.44 | -24.00 | 0.46 |
| Podcast | Phone-Quality Guest | speech | -54 | -0.01 | -2.41 | -24.00 | 0.38 |
| Podcast | Professional Speech | speech | -70 | -0.00 | -1.44 | -32.00 | 0.47 |
| Podcast | Professional Speech | speech | -62 | -0.00 | -1.44 | -32.00 | 0.44 |
| Podcast | Professional Speech | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Podcast | Radio Dialogue | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Podcast | Radio Dialogue | speech | -62 | -0.00 | -1.44 | -40.00 | 0.44 |
| Podcast | Radio Dialogue | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Podcast | Remote Conversation | speech | -70 | -0.00 | -0.24 | -20.00 | 0.43 |
| Podcast | Remote Conversation | speech | -62 | -0.00 | -0.45 | -20.00 | 0.37 |
| Podcast | Remote Conversation | speech | -54 | -0.00 | -0.85 | -20.00 | 0.31 |
| Podcast | Solo Commentary | speech | -70 | -0.00 | -0.11 | -30.00 | 0.43 |
| Podcast | Solo Commentary | speech | -62 | -0.00 | -0.27 | -30.00 | 0.40 |
| Podcast | Solo Commentary | speech | -54 | -0.00 | -0.55 | -30.00 | 0.32 |
| Podcast | Streaming Voice | speech | -70 | -0.00 | -0.26 | -30.00 | 0.43 |
| Podcast | Streaming Voice | speech | -62 | -0.00 | -0.48 | -30.00 | 0.37 |
| Podcast | Streaming Voice | speech | -54 | -0.00 | -0.93 | -30.00 | 0.32 |
| Podcast | Two-Host Studio | speech | -70 | -0.00 | -0.12 | -24.00 | 0.35 |
| Podcast | Two-Host Studio | speech | -62 | -0.00 | -0.27 | -24.00 | 0.35 |
| Podcast | Two-Host Studio | speech | -54 | -0.00 | -0.53 | -11.71 | 0.01 |
| Podcast | Video Call Guest | speech | -70 | -0.00 | -0.26 | -22.00 | 0.43 |
| Podcast | Video Call Guest | speech | -62 | -0.00 | -0.48 | -22.00 | 0.37 |
| Podcast | Video Call Guest | speech | -54 | -0.00 | -0.92 | -22.00 | 0.31 |
| Podcast | Whisper ASMR Voice | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Podcast | Whisper ASMR Voice | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Podcast | Whisper ASMR Voice | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Streaming and Live | Church Speech | speech | -70 | -0.00 | -0.11 | -14.00 | 0.41 |
| Streaming and Live | Church Speech | speech | -62 | -0.00 | -0.27 | -14.00 | 0.37 |
| Streaming and Live | Church Speech | speech | -54 | -0.00 | -0.54 | -14.00 | 0.31 |
| Streaming and Live | Conference Room | speech | -70 | -0.00 | -0.26 | -18.00 | 0.43 |
| Streaming and Live | Conference Room | speech | -62 | -0.00 | -0.48 | -18.00 | 0.37 |
| Streaming and Live | Conference Room | speech | -54 | -0.00 | -0.92 | -18.00 | 0.31 |
| Streaming and Live | Gaming Stream | speech | -70 | -0.00 | -0.28 | -30.00 | 0.41 |
| Streaming and Live | Gaming Stream | speech | -62 | -0.00 | -0.50 | -30.00 | 0.35 |
| Streaming and Live | Gaming Stream | speech | -54 | -0.00 | -1.09 | -30.00 | 0.31 |
| Streaming and Live | Just Chatting | speech | -70 | -0.00 | -0.26 | -22.00 | 0.43 |
| Streaming and Live | Just Chatting | speech | -62 | -0.00 | -0.48 | -22.00 | 0.37 |
| Streaming and Live | Just Chatting | speech | -54 | -0.00 | -0.93 | -22.00 | 0.31 |
| Streaming and Live | Lecture Hall | speech | -70 | -0.00 | -0.12 | -20.00 | 0.41 |
| Streaming and Live | Lecture Hall | speech | -62 | -0.00 | -0.29 | -20.00 | 0.37 |
| Streaming and Live | Lecture Hall | speech | -54 | -0.00 | -0.59 | -20.00 | 0.32 |
| Streaming and Live | Live Music Stream | speech | -70 | -0.00 | -0.20 | -4.23 | 0.15 |
| Streaming and Live | Live Music Stream | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Streaming and Live | Live Music Stream | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Streaming and Live | Live Stage Vocal | speech | -70 | -0.00 | -0.30 | -30.00 | 0.34 |
| Streaming and Live | Live Stage Vocal | speech | -62 | -0.00 | -0.50 | -30.00 | 0.34 |
| Streaming and Live | Live Stage Vocal | speech | -54 | -0.00 | -0.92 | -12.85 | 0.01 |
| Streaming and Live | Webinar | speech | -70 | -0.00 | -1.44 | -30.00 | 0.47 |
| Streaming and Live | Webinar | speech | -62 | -0.00 | -1.44 | -30.00 | 0.44 |
| Streaming and Live | Webinar | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Vocal Cleanup | Air Conditioner Room | speech | -70 | -0.00 | -0.18 | -40.00 | 0.47 |
| Vocal Cleanup | Air Conditioner Room | speech | -62 | -0.00 | -0.38 | -40.00 | 0.46 |
| Vocal Cleanup | Air Conditioner Room | speech | -54 | -0.00 | -0.75 | -18.51 | 0.01 |
| Vocal Cleanup | Background Noise Control | speech | -70 | -0.00 | -0.17 | -40.00 | 0.47 |
| Vocal Cleanup | Background Noise Control | speech | -62 | -0.00 | -0.38 | -40.00 | 0.44 |
| Vocal Cleanup | Background Noise Control | speech | -54 | -0.00 | -0.75 | -22.42 | 0.01 |
| Vocal Cleanup | Booth Vocal Polish | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Vocal Cleanup | Booth Vocal Polish | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Vocal Cleanup | Booth Vocal Polish | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Vocal Cleanup | Close Condenser Cleanup | speech | -70 | -0.00 | -0.73 | -35.00 | 0.57 |
| Vocal Cleanup | Close Condenser Cleanup | speech | -62 | -0.00 | -0.72 | -35.00 | 0.52 |
| Vocal Cleanup | Close Condenser Cleanup | speech | -54 | -0.00 | -0.66 | -35.00 | 0.43 |
| Vocal Cleanup | Computer Fan Noise | speech | -70 | -0.00 | -0.27 | -30.00 | 0.44 |
| Vocal Cleanup | Computer Fan Noise | speech | -62 | -0.00 | -0.45 | -30.00 | 0.37 |
| Vocal Cleanup | Computer Fan Noise | speech | -54 | -0.00 | -0.97 | -30.00 | 0.34 |
| Vocal Cleanup | Dynamic Microphone Cleanup | speech | -70 | -0.00 | -0.42 | -30.00 | 0.58 |
| Vocal Cleanup | Dynamic Microphone Cleanup | speech | -62 | -0.00 | -0.42 | -30.00 | 0.50 |
| Vocal Cleanup | Dynamic Microphone Cleanup | speech | -54 | -0.00 | -0.29 | -30.00 | 0.41 |
| Vocal Cleanup | Gentle Room Noise | speech | -70 | -0.00 | -0.12 | -5.98 | 0.01 |
| Vocal Cleanup | Gentle Room Noise | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Vocal Cleanup | Gentle Room Noise | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Vocal Cleanup | Headset Microphone | speech | -70 | -0.00 | -0.27 | -30.00 | 0.37 |
| Vocal Cleanup | Headset Microphone | speech | -62 | -0.00 | -0.48 | -30.00 | 0.35 |
| Vocal Cleanup | Headset Microphone | speech | -54 | -0.00 | -0.92 | -17.66 | 0.01 |
| Vocal Cleanup | Home Studio Cleanup | speech | -70 | -0.00 | -0.14 | -28.00 | 0.58 |
| Vocal Cleanup | Home Studio Cleanup | speech | -62 | -0.00 | -0.34 | -28.00 | 0.52 |
| Vocal Cleanup | Home Studio Cleanup | speech | -54 | -0.00 | -0.67 | -28.00 | 0.41 |
| Vocal Cleanup | Intimate Recording | speech | -70 | -0.00 | -0.20 | -9.33 | 0.01 |
| Vocal Cleanup | Intimate Recording | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Vocal Cleanup | Intimate Recording | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Vocal Cleanup | Laptop Microphone Rescue | speech | -70 | -0.00 | -0.29 | -32.00 | 0.46 |
| Vocal Cleanup | Laptop Microphone Rescue | speech | -62 | -0.00 | -0.49 | -32.00 | 0.37 |
| Vocal Cleanup | Laptop Microphone Rescue | speech | -54 | -0.00 | -0.95 | -32.00 | 0.32 |
| Vocal Cleanup | Lavalier Cleanup | speech | -70 | -0.00 | -0.11 | -28.00 | 0.44 |
| Vocal Cleanup | Lavalier Cleanup | speech | -62 | -0.00 | -0.27 | -28.00 | 0.40 |
| Vocal Cleanup | Lavalier Cleanup | speech | -54 | -0.00 | -0.56 | -28.00 | 0.32 |
| Vocal Cleanup | Plosive-Proof Gate | speech | -70 | -0.00 | -1.02 | -30.00 | 0.63 |
| Vocal Cleanup | Plosive-Proof Gate | speech | -62 | -0.00 | -1.02 | -8.27 | 0.01 |
| Vocal Cleanup | Plosive-Proof Gate | speech | -54 | -0.00 | -0.97 | -14.99 | 0.01 |
| Vocal Cleanup | Quiet Room Recording | speech | -70 | -0.00 | -0.12 | -7.18 | 0.01 |
| Vocal Cleanup | Quiet Room Recording | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Vocal Cleanup | Quiet Room Recording | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Vocal Cleanup | Ribbon Microphone Cleanup | speech | -70 | -0.00 | -0.32 | -4.60 | 0.11 |
| Vocal Cleanup | Ribbon Microphone Cleanup | speech | -62 | -0.00 | -0.31 | -8.47 | 0.01 |
| Vocal Cleanup | Ribbon Microphone Cleanup | speech | -54 | -0.00 | -0.24 | -4.51 | 0.01 |
| Vocal Cleanup | Street Noise Through Window | speech | -70 | -0.00 | -1.45 | -40.00 | 0.37 |
| Vocal Cleanup | Street Noise Through Window | speech | -62 | -0.00 | -1.44 | -40.00 | 0.35 |
| Vocal Cleanup | Street Noise Through Window | speech | -54 | -0.00 | -1.39 | -20.00 | 0.01 |
| Vocal Cleanup | Studio Vocal Cleanup | speech | -70 | -0.00 | -0.72 | -30.00 | 0.58 |
| Vocal Cleanup | Studio Vocal Cleanup | speech | -62 | -0.00 | -0.72 | -30.00 | 0.50 |
| Vocal Cleanup | Studio Vocal Cleanup | speech | -54 | -0.00 | -0.66 | -30.00 | 0.41 |
| Vocal Cleanup | Untreated Room Tails | speech | -70 | -0.00 | -0.76 | -30.00 | 0.63 |
| Vocal Cleanup | Untreated Room Tails | speech | -62 | -0.00 | -0.76 | -30.00 | 0.50 |
| Vocal Cleanup | Untreated Room Tails | speech | -54 | -0.00 | -0.67 | -30.00 | 0.43 |
| Vocal Cleanup | USB Microphone Cleanup | speech | -70 | -0.00 | -0.26 | -30.00 | 0.43 |
| Vocal Cleanup | USB Microphone Cleanup | speech | -62 | -0.00 | -0.48 | -30.00 | 0.37 |
| Vocal Cleanup | USB Microphone Cleanup | speech | -54 | -0.00 | -0.93 | -30.00 | 0.32 |
| Voice-Over | Announcer | speech | -70 | -0.00 | -1.44 | -40.00 | 0.47 |
| Voice-Over | Announcer | speech | -62 | -0.00 | -1.44 | -40.00 | 0.46 |
| Voice-Over | Announcer | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Voice-Over | Audiobook Chapter | speech | -70 | -0.00 | -0.11 | -11.84 | 0.42 |
| Voice-Over | Audiobook Chapter | speech | -62 | -0.00 | -0.27 | -8.63 | 0.02 |
| Voice-Over | Audiobook Chapter | speech | -54 | -0.00 | -0.53 | -11.71 | 0.00 |
| Voice-Over | Character Voice | speech | -70 | -0.00 | -0.20 | -4.36 | 0.15 |
| Voice-Over | Character Voice | speech | -62 | -0.00 | -0.18 | -6.09 | 0.01 |
| Voice-Over | Character Voice | speech | -54 | -0.00 | -0.10 | -2.23 | 0.01 |
| Voice-Over | Commercial Voice-Over | speech | -70 | -0.00 | -1.44 | -45.00 | 0.47 |
| Voice-Over | Commercial Voice-Over | speech | -62 | -0.00 | -1.44 | -45.00 | 0.46 |
| Voice-Over | Commercial Voice-Over | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Voice-Over | Documentary Narration | speech | -70 | -0.00 | -0.11 | -26.00 | 0.44 |
| Voice-Over | Documentary Narration | speech | -62 | -0.00 | -0.27 | -26.00 | 0.37 |
| Voice-Over | Documentary Narration | speech | -54 | -0.00 | -0.55 | -26.00 | 0.32 |
| Voice-Over | Dubbing Dialogue | speech | -70 | -0.00 | -0.11 | -11.84 | 0.06 |
| Voice-Over | Dubbing Dialogue | speech | -62 | -0.00 | -0.27 | -8.63 | 0.02 |
| Voice-Over | Dubbing Dialogue | speech | -54 | -0.00 | -0.53 | -11.71 | 0.00 |
| Voice-Over | E-Learning Voice | speech | -70 | -0.00 | -1.44 | -34.00 | 0.47 |
| Voice-Over | E-Learning Voice | speech | -62 | -0.00 | -1.44 | -34.00 | 0.44 |
| Voice-Over | E-Learning Voice | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |
| Voice-Over | Explainer Video | speech | -70 | -0.00 | -0.11 | -28.00 | 0.43 |
| Voice-Over | Explainer Video | speech | -62 | -0.00 | -0.27 | -28.00 | 0.40 |
| Voice-Over | Explainer Video | speech | -54 | -0.00 | -0.55 | -28.00 | 0.32 |
| Voice-Over | Meditation Voice | speech | -70 | -0.00 | -0.12 | -7.18 | 0.02 |
| Voice-Over | Meditation Voice | speech | -62 | -0.00 | -0.09 | -3.51 | 0.01 |
| Voice-Over | Meditation Voice | speech | -54 | -0.00 | -0.02 | -0.55 | 0.01 |
| Voice-Over | Trailer Voice | speech | -70 | -0.00 | -1.44 | -50.00 | 0.47 |
| Voice-Over | Trailer Voice | speech | -62 | -0.00 | -1.44 | -50.00 | 0.46 |
| Voice-Over | Trailer Voice | speech | -54 | -0.00 | -1.39 | -19.36 | 0.01 |

## CPU (zygate_perf, migliore di 5 ripetizioni, questa macchina)

```
zygate_perf (DSP 0.2.0): real-time load in % of one core, stereo, 512-sample blocks, best of 5 x 4 s
configuration                           44.1 kHz      48.0 kHz      96.0 kHz     192.0 kHz
all modules off                            2.00%         2.13%         4.29%         8.83%
gate only                                  2.66%         2.91%         5.91%        11.63%
gate + expander                            2.80%         3.05%         5.98%        12.27%
limiter, sample peak                       4.48%         4.86%         9.83%        19.91%
limiter, true peak 4x                      4.96%         5.48%        10.82%        22.58%
limiter, true peak 8x                      7.85%         8.67%        17.43%        35.02%
Podcast defaults (TP 4x)                   5.51%         5.99%        12.19%        24.38%
Podcast, Compact latency                   4.25%         4.64%         9.24%        17.73%
Podcast + soft clip 4x                     6.06%         6.49%        12.71%        26.19%
heaviest (8x, soft clip, 5 ms)             7.38%         8.15%        16.42%        32.20%
```

## Limiti di queste misure

- Le registrazioni reali usate sono parlato in studio (PTDB-TUG) e canto (VocalSet) con rumore aggiunto: nessun ascolto in cieco è stato eseguito (MEASUREMENT_PROTOCOL sezione 6).
- Le baseline sono implementazioni di riferimento da manuale, non prodotti commerciali.
- La CPU dipende dalla macchina e dal carico: i confronti tra versioni sono stati misurati uno dopo l'altro sulla stessa macchina.

