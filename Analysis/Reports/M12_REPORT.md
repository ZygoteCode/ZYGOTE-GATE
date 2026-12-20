# M12 - Misure e confronto con le baseline

Generato da `Analysis/Python/run_m12_measurements.py` (motore DSP 0.1.0). Tutti i valori provengono da questa esecuzione; i segnali sono sintetici e deterministici (seed fissi). Corpus vocale reale: non ancora disponibile (vedi limiti).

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
| ZSCA gate, preserve 60 %, breath 60 % | -0.00 | -0.02 | -0.00 | 0.00 | -2.10 | -39.46 | 2.01 | 0.93 |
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
- tempo per seguire il gradino di +15 dB: 7.47 s; errore 25-30 s: 0.88 dB
- confidenza media dopo 5 s: 0.82

## Limiter - picchi massimi su segnali di stress (ceiling -1 dBFS, +6 dB di drive, 44.1/48/96 kHz)

| Limiter | Sample peak max (dBFS) | True peak max (dBTP, riferimento 32x) |
|---|---|---|
| ZSCA sample-peak | -1.000 | 2.384 |
| ZSCA true-peak 4x | -1.000 | -0.287 |
| ZSCA true-peak 8x | -1.000 | -0.490 |
| Baseline simple | 6.649 | 6.650 |
| Baseline lookahead | -0.636 | 1.856 |

## Limiter - distorsione con 6 dB di riduzione

- THD 100 Hz, 6 dB GR (dB): ZSCA transient 0 % -163.1, ZSCA transient 100 % -163.1, Baseline lookahead -50.7, Baseline simple -39.6
- THD 1000 Hz, 6 dB GR (dB): ZSCA transient 0 % -159.5, ZSCA transient 100 % -159.5, Baseline lookahead -155.2, Baseline simple -59.3
- SMPTE IMD 60 Hz + 7 kHz, 6 dB GR (dB): ZSCA transient 0 % -68.8, ZSCA transient 100 % -68.3, Baseline lookahead -39.5

## Limiter - risposta in frequenza senza riduzione e latenza (48 kHz)

| Configurazione | Latenza (campioni) | Deviazione max 40 Hz-18 kHz (dB) |
|---|---|---|
| OS 1x, soft clip 0 % | 150 | 0.000 |
| OS 1x, soft clip 20 % | 150 | 0.000 |
| OS 4x, soft clip 0 % | 208 | 0.000 |
| OS 4x, soft clip 20 % | 208 | 0.000 |
| OS 8x, soft clip 0 % | 283 | 0.000 |
| OS 8x, soft clip 20 % | 283 | 0.000 |

## Stereo - differenza di guadagno tra i canali (segnale asimmetrico)

- link 0 %: p95 22.99 dB, max 30.00 dB
- link 50 %: p95 6.84 dB, max 20.36 dB
- link 100 %: p95 0.00 dB, max 0.00 dB

## Transienti (burst percussivi, circa 6 dB di riduzione)

- ZSCA transient awareness 100 %: 3 ms prima del colpo -0.09 dB, 100 ms dopo -1.54 dB, picco in uscita -1.17 dBFS
- ZSCA transient awareness 0 %: 3 ms prima del colpo -0.39 dB, 100 ms dopo -1.49 dB, picco in uscita -1.17 dBFS
- Baseline lookahead limiter: 3 ms prima del colpo -0.54 dB, 100 ms dopo -1.16 dB, picco in uscita -0.90 dBFS

## CPU (zygate_perf, questa macchina)

```
zygate_perf (DSP 0.1.0): real-time load in % of one core, stereo, 512-sample blocks
configuration                        44.1 kHz     48 kHz     96 kHz    192 kHz
all modules off                         1.74%      1.85%      3.78%      7.55%
Podcast defaults (TP 4x)                4.18%      4.56%     10.77%     24.25%
Podcast + soft clip 4x                  5.59%      5.90%     12.06%     23.72%
heaviest (8x, soft clip, 5 ms)         13.84%     15.03%     30.26%     51.77%
```

## Limiti di queste misure

- Segnali sintetici: il corpus vocale reale con licenza adeguata non è ancora stato acquisito; le conclusioni percettive richiedono ascolti in A/B a loudness allineata (MEASUREMENT_PROTOCOL sezione 6).
- Le baseline sono implementazioni di riferimento da manuale, non prodotti commerciali.
- La CPU dipende dalla macchina.

