# v0.3.0 - Misure

Generato da `Analysis/Python/run_v030_measurements.py` (che ripete tutta la campagna v0.2) sul motore DSP 0.3.0. Comprende tutte le misure di M12 ripetute e le misure delle funzioni nuove; i risultati degli studi separati sono letti dai loro file JSON. Segnali sintetici deterministici (seed fissi) e, dove indicato, registrazioni reali (PTDB-TUG, VocalSet: copie locali, nessuna ridistribuzione).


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
| ZSCA gate, preserve 100 % | -0.00 | -0.02 | -0.00 | 0.00 | -3.33 | -37.23 | 2.69 | 0.70 |
| ZSCA gate, preserve 60 %, breath 60 % | -0.00 | -0.02 | -0.00 | 0.00 | -2.11 | -39.91 | 1.98 | 0.93 |
| ZSCA gate + expander (coordinated) | -0.01 | -0.04 | -0.00 | -0.00 | -3.45 | -39.91 | 1.91 | 0.93 |
| ZSCA gate + expander (serial) | -0.01 | -0.05 | -0.00 | -0.00 | -3.47 | -54.05 | 2.49 | 0.93 |
| Baseline gate | -0.00 | -0.05 | -0.57 | 0.00 | -7.01 | -40.00 | 1.70 | 2.15 |
| Baseline gate, long release | -0.00 | -0.05 | -0.18 | 0.00 | -6.99 | -37.75 | 2.55 | 1.95 |
| Baseline expander | -0.04 | -0.21 | -2.35 | -0.06 | -8.50 | -28.77 | 3.10 | 2.10 |

## Expander - curva statica (sinusoide a gradini, soglia -40 dBFS)

- Custom 2:1 hard: errore massimo rispetto alla teoria 0.09 dB
- Custom 4:1 knee 12: errore massimo rispetto alla teoria 0.09 dB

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

## Limiter - risposta in frequenza senza riduzione e latenza (48 kHz; rumore bianco periodico, un periodo a regime, Y/X esatto per bin; band guard attiva)

| Configurazione | Latenza (campioni) | Deviazione max 20 Hz-20 kHz (dB) |
|---|---|---|
| OS 1x, soft clip 0 % | 144 | 0.000 |
| OS 1x, soft clip 20 % | 144 | 0.000 |
| OS 4x, soft clip 0 % | 190 | 0.000 |
| OS 4x, soft clip 20 % | 190 | 0.002 |
| OS 8x, soft clip 0 % | 193 | 0.000 |
| OS 8x, soft clip 20 % | 193 | 0.002 |

## Stereo - differenza di guadagno tra i canali (segnale asimmetrico; band guard spenta: la metrica uscita/ingresso campione per campione vale solo per un percorso a puro guadagno)

- link 0 %: p95 21.00 dB, max 26.85 dB
- link 50 %: p95 6.85 dB, max 26.85 dB
- link 100 %: p95 0.00 dB, max 0.00 dB

## Transienti (burst percussivi, circa 6 dB di riduzione; band guard spenta: la metrica d'energia conterebbe anche il rumore bianco sopra la banda audio tolto dalla guardia)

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
| Standard, true peak 1x | 216 | 216 | 4.5 |
| Standard, 4x | 262 | 262 | 5.46 |
| Standard, 8x | 265 | 265 | 5.52 |
| Compact (sample peak) | 72 | 72 | 1.5 |
| Zero | 0 | 0 | 0.0 |
| Standard, fixed latency | 1120 | 1120 | 23.33 |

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

## CPU

Misurata con v0.2.0 e v0.3 alternati sulla stessa macchina: vedi la sezione CPU tra le novità v0.3.



# Novità v0.3

## Latenza per modalità e frequenza di campionamento (preset Podcast, lookahead 1.5 ms + finestra 1.5 ms)

Misurata = ritardo dell'impulso. Standard e Compact con la guardia accesa (banda di default) e il true peak spento, così la guardia è fuori dal percorso e il ritardo è intero (in Standard la latenza non dipende dall'interruttore true peak); Compact TP con la guardia nel percorso: ritardo alle basse frequenze (pendenza della fase, 50 Hz-1 kHz) meno il ritardo di gruppo della guardia. Righe 'guardia spenta': sopra 44.1 kHz la catena true peak usa gli interpolatori a banda intera della v0.2.

| fs | Modalità | OS | Guardia | v0.2.0 | v0.3 | ms (v0.3) | Misurata |
|---|---|---|---|---|---|---|---|
| 44.1 kHz | Standard | 1x | accesa | 243 | 243 | 5.51 | 243 |
| 44.1 kHz | Standard | 4x | accesa | 307 | 307 | 6.96 | 307 |
| 44.1 kHz | Standard | 8x | accesa | 310 | 310 | 7.03 | 310 |
| 44.1 kHz | Compact | 1x | accesa | 66 | 66 | 1.50 | 66 |
| 44.1 kHz | Compact | 4x | accesa | 130 | 130 | 2.95 | 130 |
| 44.1 kHz | Compact | 8x | accesa | 132 | 132 | 2.99 | 132 |
| 44.1 kHz | Compact TP | 1x | accesa | - | 177 | 4.01 | 177.0 |
| 44.1 kHz | Compact TP | 4x | accesa | - | 241 | 5.46 | 241.0 |
| 44.1 kHz | Compact TP | 8x | accesa | - | 244 | 5.53 | 244.0 |
| 44.1 kHz | Zero | 1x | accesa | 0 | 0 | 0.00 | 0 |
| 44.1 kHz | Standard | 1x | spenta | 243 | 243 | 5.51 | 243 |
| 44.1 kHz | Compact TP | 1x | spenta | - | 177 | 4.01 | 177 |
| 48.0 kHz | Standard | 1x | accesa | 255 | 216 | 4.50 | 216 |
| 48.0 kHz | Standard | 4x | accesa | 319 | 262 | 5.46 | 262 |
| 48.0 kHz | Standard | 8x | accesa | 322 | 265 | 5.52 | 265 |
| 48.0 kHz | Compact | 1x | accesa | 72 | 72 | 1.50 | 72 |
| 48.0 kHz | Compact | 4x | accesa | 136 | 118 | 2.46 | 118 |
| 48.0 kHz | Compact | 8x | accesa | 138 | 120 | 2.50 | 120 |
| 48.0 kHz | Compact TP | 1x | accesa | - | 144 | 3.00 | 144.0 |
| 48.0 kHz | Compact TP | 4x | accesa | - | 190 | 3.96 | 190.0 |
| 48.0 kHz | Compact TP | 8x | accesa | - | 193 | 4.02 | 193.0 |
| 48.0 kHz | Zero | 1x | accesa | 0 | 0 | 0.00 | 0 |
| 48.0 kHz | Standard | 1x | spenta | 255 | 255 | 5.31 | 255 |
| 48.0 kHz | Compact TP | 1x | spenta | - | 183 | 3.81 | 183 |
| 96.0 kHz | Standard | 1x | accesa | 399 | 335 | 3.49 | 335 |
| 96.0 kHz | Standard | 4x | accesa | 463 | 349 | 3.64 | 349 |
| 96.0 kHz | Standard | 8x | accesa | 466 | 352 | 3.67 | 352 |
| 96.0 kHz | Compact | 1x | accesa | 144 | 144 | 1.50 | 144 |
| 96.0 kHz | Compact | 4x | accesa | 208 | 158 | 1.65 | 158 |
| 96.0 kHz | Compact | 8x | accesa | 210 | 160 | 1.67 | 160 |
| 96.0 kHz | Compact TP | 1x | accesa | - | 191 | 1.99 | 191.0 |
| 96.0 kHz | Compact TP | 4x | accesa | - | 205 | 2.14 | 205.0 |
| 96.0 kHz | Compact TP | 8x | accesa | - | 208 | 2.17 | 208.0 |
| 96.0 kHz | Zero | 1x | accesa | 0 | 0 | 0.00 | 0 |
| 96.0 kHz | Standard | 1x | spenta | 399 | 399 | 4.16 | 399 |
| 96.0 kHz | Compact TP | 1x | spenta | - | 255 | 2.66 | 255 |

## True peak per frequenza di campionamento (ceiling -1 dBTP, riferimento FFT 32x)

Segnali di stress di M12 con +6 dB di drive; 'rumore denso' = sinusoide 11.025 kHz + rumore bianco con +9 dB di drive.

| fs | OS | Stress v0.2.0 | Stress v0.3 | Rumore denso v0.2.0 | Rumore denso v0.3 | Compact TP v0.3 (stress) |
|---|---|---|---|---|---|---|
| 44.1 kHz | 4x | -0.9683 | -0.9683 | -0.9911 | -0.9910 | -0.9683 |
| 44.1 kHz | 8x | -0.9979 | -0.9979 | -0.9994 | -0.9994 | -0.9979 |
| 48.0 kHz | 4x | -0.9677 | -0.9756 | -0.9915 | -0.9930 | -0.9756 |
| 48.0 kHz | 8x | -0.9977 | -0.9977 | -0.9993 | -0.9994 | -0.9977 |
| 96.0 kHz | 4x | -0.9680 | -0.9910 | -0.9933 | -0.9974 | -0.9910 |
| 96.0 kHz | 8x | -0.9984 | -0.9991 | -0.9989 | -0.9998 | -0.9991 |

## Risposta in frequenza senza riduzione (true peak 4x + band guard; rumore periodico, un periodo a regime, Y/X esatto)

- 44.1 kHz: deviazione massima 20 Hz - 20 kHz 0.00005 dB (v0.2.0: 0.00005 dB), a 20 kHz -0.00000 dB
- 48.0 kHz: deviazione massima 20 Hz - 20 kHz 0.00005 dB (v0.2.0: 0.00005 dB), a 20 kHz -0.00003 dB
- 96.0 kHz: deviazione massima 20 Hz - 20 kHz 0.00002 dB (v0.2.0: 0.00005 dB), a 20 kHz -0.00000 dB

## Delta listen del limiter (true peak + guard, rumore a -30 dBFS, nessuna riduzione)

- delta re segnale: v0.2.0 -1.1 dB, v0.3 -326.6 dB (la v0.2 conteneva la risposta di fase della guardia)

## Regressione contro v0.2.0 (`run_regression_vs_v020.py`: ogni preset di fabbrica e ogni modalità di latenza; programma di 6 s con parlato, rumore rosa forte, colpi e sweep fino a 20 kHz)

Uscite allineate per la latenza riportata e confrontate campione per campione; true peak con riferimento FFT 32x. 'Oltre il ceiling' conta solo i casi con limiter e true peak attivi in modalità Standard (in Compact e Zero il limiter controlla il sample peak; Compact TP non esiste nella v0.2.0).

- 44.1 kHz: 51/156 bit-identici; negli altri cambia solo la tolleranza della verifica true peak (differenza peggiore -101.0 dB sotto il segnale). True peak: 0 casi più alti di oltre 0.001 dB (massimo 0.0003 dB), miglioramento massimo 0.0000 dB; oltre il ceiling al massimo 0.0133 dB nella v0.2.0 e 0.0133 dB nella v0.3. Sample peak sopra il ceiling e sopra la v0.2.0: 0 casi.
- 48.0 kHz: 10/156 bit-identici; negli altri passa la nuova band guard: ritardo frazionario e fase diversi, quindi qui la differenza campione per campione misura la fase (sweep fino a 20 kHz), non il livello (differenza peggiore -2.4 dB sotto il segnale). True peak: 3 casi più alti di oltre 0.001 dB (massimo 0.0083 dB), miglioramento massimo 0.2335 dB; oltre il ceiling al massimo 0.0166 dB nella v0.2.0 e 0.0122 dB nella v0.3. Sample peak sopra il ceiling e sopra la v0.2.0: 0 casi.
- 96.0 kHz: 10/156 bit-identici; negli altri passa la nuova band guard: ritardo frazionario e fase diversi, quindi qui la differenza campione per campione misura la fase (sweep fino a 20 kHz), non il livello (differenza peggiore -3.0 dB sotto il segnale). True peak: 0 casi più alti di oltre 0.001 dB (massimo 0.0002 dB), miglioramento massimo 0.0165 dB; oltre il ceiling al massimo 0.0151 dB nella v0.2.0 e 0.0048 dB nella v0.3. Sample peak sopra il ceiling e sopra la v0.2.0: 0 casi.

## Voice Focus (`run_voice_gate.py`, parlanti PTDB-TUG esclusi dalla taratura)

Cambio d'energia (dB) per regione rispetto all'ingresso, misura shadow (limiter spento).

| Preset | Voice Focus | Voce | Voce debole | Non sonora | Consonanti iniziali | Eventi | Pause | Commutazioni/s | Code (sintetiche) |
|---|---|---|---|---|---|---|---|---|---|
| Adaptive Threshold Gate | 0 % | -0.00 | -0.03 | -0.01 | -0.06 | -0.40 | -4.03 | 0.67 | -1.26 |
| Adaptive Threshold Gate | 50 % | -0.00 | -0.04 | -0.01 | -0.07 | -1.57 | -4.25 | 0.57 | -0.84 |
| Adaptive Threshold Gate | 100 % | -0.00 | -0.07 | -0.01 | -0.18 | -3.44 | -7.71 | 0.42 | -0.88 |
| Podcast Complete | 0 % | -0.00 | -0.04 | -0.01 | -0.07 | -0.40 | -4.27 | 0.72 | -1.28 |
| Podcast Complete | 50 % | -0.00 | -0.04 | -0.01 | -0.08 | -2.18 | -4.29 | 0.55 | -1.00 |
| Podcast Complete | 100 % | -0.00 | -0.10 | -0.02 | -0.33 | -5.10 | -9.54 | 0.35 | -0.95 |
| Voice Focus Podcast | 0 % | -0.00 | -0.03 | -0.01 | -0.07 | -0.40 | -4.17 | 0.73 | -1.14 |
| Voice Focus Podcast | come nel preset | -0.00 | -0.09 | -0.02 | -0.21 | -4.04 | -8.78 | 0.38 | -0.89 |
| Keyboard and Click Rejection | 0 % | -0.00 | -0.07 | -0.01 | -0.10 | -0.56 | -5.20 | 0.68 | -1.68 |
| Keyboard and Click Rejection | come nel preset | -0.00 | -0.12 | -0.02 | -0.24 | -4.18 | -9.54 | 0.38 | -1.46 |

## Studio limiter multibanda (`research/multiband_limiter_study.py`): non adottato

- speech with plosive pops: voce (250 Hz-4 kHz) durante gli eventi bassi, wideband -2.79 / due bande -1.18 dB; loudness -15.35 / -14.97 LUFS
- singing over a kick: voce (250 Hz-4 kHz) durante gli eventi bassi, wideband -2.34 / due bande -2.12 dB; loudness -10.95 / -10.90 LUFS
- two-tone IMD: wideband -61.94 dB, due bande -56.53 dB

## CPU (`run_cpu_comparison.py`: v0.2.0 e v0.3 alternati, minimo di ogni configurazione, 48 kHz stereo, % di un core)

| Configurazione | v0.2.0 | v0.3 | Variazione | v0.3 solo SSE2 |
|---|---|---|---|---|
| all modules off | 3.38 | 2.70 | -20 % | 2.85 |
| gate only | 3.53 | 3.27 | -7 % | 3.21 |
| gate + expander | 3.77 | 3.47 | -8 % | 3.59 |
| limiter, sample peak | 6.21 | 5.44 | -12 % | 5.49 |
| limiter, true peak 4x | 7.10 | 6.20 | -13 % | 6.22 |
| limiter, true peak 8x | 11.28 | 6.74 | -40 % | 7.08 |
| Podcast defaults (TP 4x) | 7.49 | 6.84 | -9 % | 6.40 |
| Podcast, editor closed | - | 5.96 | - | 5.75 |
| Podcast, Compact latency | 5.80 | 4.88 | -16 % | 4.89 |
| Podcast + soft clip 4x | 9.43 | 8.16 | -13 % | 7.80 |
| heaviest (8x, soft clip, 5 ms) | 11.87 | 10.19 | -14 % | 10.69 |

## Confronto con i concorrenti (`run_competitor_comparison.py`)

Stesso host VST3 (JUCE), 48 kHz, blocchi da 512, stessi file; plug-in installati su questa macchina con le loro licenze.

### Limiter (ceiling -1 dB, +6 dB di drive)

| Plug-in | True peak 32x (dBTP) | Lettura meter 4x (dBTP) | THD 100 Hz (dB) | IMD SMPTE (dB) | Pre-colpo (dB) | Dopo il colpo (dB) | Loudness parlato (LUFS) | Latenza (campioni) | CPU (%) |
|---|---|---|---|---|---|---|---|---|---|
| ZYGOTE GATE 0.3, Standard 0.3.0 | -0.976 | -0.999 | -168.4 | -99.2 | -0.74 | -0.59 | -17.94 | 216 | 5.94 |
| ZYGOTE GATE 0.3, Compact TP 0.3.0 | -0.976 | -0.999 | -168.4 | -99.2 | -0.74 | -0.59 | -17.94 | 144 | 6.15 |
| FabFilter Pro-L 2 2.2.5.0 | -0.220 | -0.349 | -59.4 | -44.7 | 11.49 | -1.03 | -18.80 | 3138 | 6.24 |
| iZotope Ozone 12 Maximizer 12.0.2 | 2.860 | 2.837 | -22.6 | -17.0 | -1.04 | -1.03 | -18.80 | 810 | 0.92 |
| Sonible smart:limit 1.1.6 | -0.552 | -0.650 | -158.8 | -76.8 | 8.04 | -0.14 | -17.87 | 2720 | 8.51 |
| Sonible pure:limit 1.0.2 | -0.706 | -0.724 | -123.5 | -110.1 | 7.03 | -2.06 | -18.10 | 2720 | 9.17 |
| IK Multimedia Brickwall Limiter 6.3.0 | 0.158 | 0.158 | -29.8 | -24.8 | 8.72 | -1.50 | -18.97 | 75 | 2.47 |

### Gate (parlato reale con click, colpi e fruscii nelle pause; cambio d'energia per regione, dB)

| Plug-in | Voce | Voce debole | Consonanti iniziali | Eventi | Rumore nelle pause | Code | Aperture/s | Latenza | CPU (%) |
|---|---|---|---|---|---|---|---|---|---|
| ZYGOTE GATE 0.3, Voice Focus 0 % | -0.00 | -0.00 | -0.00 | -0.01 | -3.84 | 0.00 | 0.31 | 216 | 3.43 |
| ZYGOTE GATE 0.3, Voice Focus 100 % | -0.00 | -0.06 | -0.24 | -4.35 | -11.42 | -0.00 | 0.18 | 216 | 4.84 |
| ZYGOTE GATE 0.3, Voice Focus 100 % + expander | -0.00 | -0.14 | -0.33 | -4.39 | -15.48 | -0.01 | 0.30 | 216 | 6.77 |
| iZotope Nectar 4 Gate (threshold -48) | -0.00 | -0.01 | -0.01 | -0.05 | -6.37 | -0.00 | 1.30 | 47 | 0.61 |
| iZotope Neutron 5 Gate (threshold -48) | -0.00 | -0.00 | -0.01 | -0.07 | -3.84 | -0.00 | 0.70 | 0 | 0.66 |
| iZotope Nectar 4 Gate (threshold -42) | -0.00 | -0.03 | -0.03 | -0.12 | -9.82 | -0.00 | 0.58 | 47 | 0.59 |
| iZotope Neutron 5 Gate (threshold -42) | -0.00 | -0.01 | -0.05 | -0.10 | -5.21 | -0.00 | 0.39 | 0 | 0.55 |
| iZotope Nectar 4 Gate (threshold -36) | -0.00 | -0.10 | -0.05 | -0.38 | -11.74 | -0.02 | 0.49 | 47 | 0.54 |
| iZotope Neutron 5 Gate (threshold -36) | -0.00 | -0.03 | -0.07 | -0.17 | -5.55 | -0.01 | 0.33 | 0 | 0.75 |
| Accentize VoiceGate 2 (sensitivity 25) | -0.00 | -0.04 | -0.08 | -17.72 | -24.24 | -0.05 | 1.38 | 5120 | 22.07 |
| Accentize VoiceGate 2 (sensitivity 50) | -0.01 | -0.06 | -0.10 | -19.24 | -24.31 | -0.09 | 1.32 | 5120 | 42.95 |
| Accentize VoiceGate 2 (sensitivity 75) | -0.01 | -0.11 | -0.13 | -20.44 | -24.33 | -0.13 | 1.51 | 5120 | 25.07 |
| FabFilter Pro-G (Classic) (threshold -48) | -0.00 | -0.00 | -0.00 | -0.00 | -0.63 | -0.00 | 0.24 | 480 | 1.21 |
| FabFilter Pro-G (Classic) (threshold -42) | -0.00 | -0.00 | -0.00 | -0.01 | -4.81 | -0.00 | 0.38 | 480 | 0.77 |
| FabFilter Pro-G (Classic) (threshold -36) | -0.00 | -0.01 | -0.01 | -0.03 | -5.56 | -0.00 | 0.34 | 480 | 0.76 |

## Limiti di queste misure

- Le registrazioni reali usate sono parlato in studio (PTDB-TUG) e canto (VocalSet) con rumore aggiunto: nessun ascolto in cieco è stato eseguito (MEASUREMENT_PROTOCOL sezione 6).
- Le baseline di M12 sono implementazioni di riferimento da manuale; i prodotti commerciali sono nella sezione del confronto, con le loro impostazioni documentate.
- La CPU dipende dalla macchina e dal carico: i confronti tra versioni sono stati misurati uno dopo l'altro sulla stessa macchina.

