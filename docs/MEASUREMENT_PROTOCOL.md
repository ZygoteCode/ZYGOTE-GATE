# ZYGOTE GATE — Protocollo di misura

Ogni affermazione prestazionale di ZYGOTE GATE deve essere riproducibile con questo protocollo. Gli strumenti sono
nel repository; i risultati correnti sono in `Analysis/Reports/M12_REPORT.md` (generato, mai scritto a mano).

## 1. Strumenti

- `zygate_render` (`Tools/RenderTool`): elabora WAV con ZSCA o con le baseline, scrive l'uscita (latenza inclusa) e la
  telemetria per campione con un JSON (colonne, impostazioni complete, latenza, versione del motore DSP).
- Harness Python (`Analysis/Python/zg`): generatori di segnali, wrapper del renderer con compensazione della latenza,
  metriche. Ambiente: `.venv` con NumPy 2.4.6, SciPy 1.17.1, Matplotlib 3.11.2.
- Campagna completa: `.venv\Scripts\python.exe Analysis\Python\run_m12_measurements.py`.
- CPU: `zygate_perf` (dipende dalla macchina: indicare sempre la macchina).

## 2. Regole

1. Nessun numero viene scritto a mano: report e JSON vengono rigenerati dallo script.
2. Seed fissi per tutti i segnali casuali; i risultati sono deterministici.
3. Confronti con le baseline a parità di impostazioni (soglia, range, hold, tempi equivalenti; per i one-pole della
   baseline il tempo 10-90 % o "intero range" è reso uguale a quello di ZSCA).
4. True peak di riferimento: interpolazione FFT 32× su blocchi sovrapposti, metà centrale, bordi del segnale esclusi
   (validata: ≤ 0.002 dB su seni sfumati fino a 21 kHz). Non usare `scipy.signal.resample_poly` con il filtro di
   default: legge fino a +0.33 dB in più vicino al bordo di banda (`diag_truepeak.py`).
5. Uscite allineate con la latenza riportata dal renderer.

## 3. Segnali di prova (`zg/signals.py`)

Impulsi, gradini, seni a gradini, sweep logaritmici, multitono, rumore bianco/rosa, rumore tipo ventola, burst
transitori (tono smorzato + click), parlato sintetico etichettato (parole a 2-4 sillabe con fine naturale, code
riverberanti esponenziali a T60 dato, fricative finali deboli, respiri 200-450 ms a −54…−44 dBFS RMS cioè 16-29 dB
sotto le parole, pause con rumore stazionario), stereo asimmetrico. Etichette: word, tail, late_tail (parte della coda
tra la soglia di chiusura − 6 dB e floor + 10 dB), consonant, breath, pause (solo rumore, dopo la coda e prima del
respiro successivo).

## 4. Misure

### Gate
- Soglie e isteresi: rampa lenta di seno 1 kHz (−80 → −20 → −80 dBFS in 12 s), livello d'ingresso quando il guadagno
  attraversa −range/2 in salita e in discesa, per Peak/RMS/Hybrid. Tolleranza: ±0.5 dB rispetto a `T` e `T − H`.
- Attack/hold/release/range: burst a −20 dBFS dopo −90 dBFS; attack = tempo da inizio apertura a 0 dB; hold = da
  detector sotto `T − H` a inizio chiusura; release = da inizio chiusura a −range. Tolleranza ±5 %.
- Click: energia sopra 8 kHz in una finestra attorno all'apertura su un tono di 1 kHz, ZSCA contro baseline a
  parità di durata 10-90 %.
- Preservazione: corpus etichettato (4 voci × 20 s, floor −56…−70 dBFS, T60 0.15-0.4 s): variazione di livello per
  etichetta, deviazione standard del livello in pausa (pumping/chatter), transizioni aperto/chiuso al secondo.

### Expander
- Curva statica: seno a gradini −80…0 dBFS, guadagno misurato contro la formula (sezione 6.1 della matematica).
  Tolleranza ±0.25 dB.
- Floor: rumore rosa −70 dBFS + parlato, gradino a −55 dBFS: errore medio, tempo di inseguimento, confidenza.

### Limiter
- Picchi massimi (sample e true peak) su segnali di stress a 44.1/48/96 kHz con +6 dB di drive: rumore brillante a
  burst, seno 11.025 kHz + rumore, seno 15.5 kHz modulato, impulsi, parlato. Requisito: sample peak ≤ ceiling sempre;
  true peak ≤ ceiling + 0.03 dB per contenuto sotto 0.45 fs (limite dichiarato per rumore fino a Nyquist: ≤ +0.71 dB a 4×,
  ≤ +0.51 dB a 8×).
- THD con 6 dB di riduzione (100 Hz, 1 kHz) e IMD SMPTE (60 Hz + 7 kHz, 4:1).
- Risposta in frequenza senza riduzione (sweep 20 Hz-20 kHz, −12 dBFS) e latenza per oversampling 1×/4×/8×.
- Transienti: variazione di energia nei 3 ms prima e nei 100 ms dopo ogni colpo (burst percussivi).

### Sistema
- Tutte le 8 combinazioni di moduli: uscita finita, nessuna allocazione, invarianza alla dimensione dei blocchi (test).
- Stereo: differenza di guadagno tra i canali (p95, massimo) su segnale asimmetrico per link 0/50/100 %.
- Neutralità: tutti i moduli spenti ⇒ ingresso ritardato della latenza, bit per bit (test).
- Latenza: ritardo misurato di un impulso = latenza riportata (test).

## 5. Test automatici

`scripts\build.ps1` esegue tutti i test (Catch2, CTest): unità DSP, integrazione plugin, libreria preset (render di
ognuno dei 144 preset), hosting reale del VST3. Una modifica che cambia i risultati deve aggiornare il report M12.

## 6. Ascolto (da eseguire, non ancora svolto)

- A/B a loudness allineata (ITU-R BS.1770 integrata, ±0.1 LU) tra ZSCA, baseline e bypass, in cieco (ABX o
  MUSHRA ridotto secondo ITU-R BS.1534), su registrazioni reali con licenza adeguata (parlato silenzioso e forte,
  canto, sussurro, respiri, plosive, sibilanti, rumore di stanza e ventola, voci di sottofondo, riverbero, distanze
  diverse, strumenti).
- Criteri: naturalezza, attenuazione del rumore, code delle parole, respiri, transienti, picchi, stabilità stereo,
  artefatti. Annotare i casi di fallimento.
- Stato: corpus reale non ancora acquisito (serve una scelta di dataset con licenza esplicita o registrazioni proprie).
