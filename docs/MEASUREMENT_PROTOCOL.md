# ZYGOTE GATE — Protocollo di misura

Ogni affermazione prestazionale di ZYGOTE GATE deve essere riproducibile con questo protocollo. Gli strumenti sono
nel repository; i risultati correnti sono in `Analysis/Reports/V020_REPORT.md` (v0.2) e
`Analysis/Reports/M12_REPORT.md` (v0.1), generati, mai scritti a mano.

## 1. Strumenti

- `zygate_render` (`Tools/RenderTool`): elabora WAV con ZSCA o con le baseline, scrive l'uscita (latenza inclusa) e la
  telemetria per campione con un JSON (colonne, impostazioni complete, latenza, versione del motore DSP).
- Harness Python (`Analysis/Python/zg`): generatori di segnali, wrapper del renderer con compensazione della latenza,
  metriche. Ambiente: `.venv` con NumPy 2.4.6, SciPy 1.17.1, Matplotlib 3.11.2.
- Campagna completa v0.2: `.venv\Scripts\python.exe Analysis\Python\run_v020_measurements.py` (ripete le misure
  di M12 e aggiunge quelle della sezione 4.6-4.10; legge i JSON degli studi separati).
- Studi separati: `run_floor_stress.py --write`, `run_real_recordings.py --write [--after]`,
  `research\multiband_expander_study.py --write`.
- CPU: `zygate_perf [--repeats N] [--median]`: per ogni configurazione il **minimo** di N ripetizioni (il carico della
  macchina può solo gonfiare i tempi). Confronti tra versioni: eseguire i due binari uno dopo l'altro sulla stessa
  macchina nello stesso stato; indicare sempre la macchina e il carico.
- `zygate_render --tel-columns a,b,...` scrive solo le colonne di telemetria richieste (render lunghi).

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
  true peak ≤ ceiling + 0.05 dB con la band guard (anche per rumore fino a Nyquist); senza guardia il rumore a banda
  larga sfora (misurato fino a +0.6 dB). Confronto guardia accesa/spenta a 4× e 8×.
- THD con 6 dB di riduzione (100 Hz, 1 kHz) e IMD SMPTE (60 Hz + 7 kHz, 4:1).
- Risposta in frequenza senza riduzione (sweep 20 Hz-20 kHz, −12 dBFS) e latenza per oversampling 1×/4×/8×.
- Transienti: variazione di energia nei 3 ms prima e nei 100 ms dopo ogni colpo (burst percussivi).

### Sistema
- Tutte le 8 combinazioni di moduli: uscita finita, nessuna allocazione, invarianza alla dimensione dei blocchi (test).
- Stereo: differenza di guadagno tra i canali (p95, massimo) su segnale asimmetrico per link 0/50/100 %.
- Neutralità: tutti i moduli spenti ⇒ ingresso ritardato della latenza, bit per bit (test, anche in 5.1).
- Latenza: ritardo misurato di un impulso = latenza riportata per Standard (band guard spenta: il passa-basso IIR
  sparge un impulso su due campioni), Compact, Zero e latenza fissa (test e report).

### 4.6 Funzioni del gate (v0.2)
- Consonanti: vocale, 150 ms di silenzio, burst acuto debole (25 ms, −47 dBFS RMS) sotto la soglia di riapertura;
  impostazioni veloci (RMS, hold 20 ms, preservazione 30 %); livello del burst in uscita con e senza il segnale di
  consonante (interruttore diagnostico del solo renderer `diag.consonantCue`).
- Respiri: corpus etichettato con breath 60 %, pause e respiri, con e senza il segnale spettrale
  (`diag.spectralBreathCue`).
- Duck: tappeto tonale con key vocale sul sidechain esterno: attenuazione durante la key, ritorno entro 0.5 dB.
- Soglia adattiva: rumore bianco −50 dBFS poi una vocale: rumore, voce, transizioni/s, soglia rispetto al floor.
- Chattering: livello che alterna ±6 dB attorno alla soglia ogni 60 ms (≥ 3 eventi/s) contro parlato (< 2) (test).

### 4.7 Limiter e uscita (v0.2)
- Uscita sicura: +6 dB di output dopo un limiter sample peak a −1 dBFS su rumore forte, picco con e senza.
- Topologie di latenza: latenza riportata e misurata (impulso) in Standard 1×/4×/8×, Compact, Zero, fissa.
- ADAA: alias della quinta e della settima armonica (7.3 kHz a 48 kHz, 6 dB sopra il clip) con e senza (test).

### 4.8 Floor su programma continuo (`run_floor_stress.py`)
Canto continuo (VocalSet, scale, arpeggi e note tenute di quattro voci, silenzi rimossi, uniti con dissolvenze di
20 ms), musica sintetica continua (accordo con tremolo e crescendo), parlato con pause come riferimento, rumore
iniziale seguito da canto continuo, ronzio stazionario che compare a 10 s; rumore rosa −60 dBFS (floor vero −57 dB
AES17). Misure: errore della stima (media, massimo, tempo oltre +6 dB), guadagno downward applicato al programma
(media, 5° percentile), tempo di acquisizione del ronzio.

### 4.9 Preset su registrazioni reali (`run_real_recordings.py`)
Parlato PTDB-TUG (4 parlatori × 4 frasi, picchi −11…−5 dBFS, pause 0.4-1.2 s) con rumore rosa a −70, −62, −54 dBFS;
canto VocalSet (estratti cantati di 4 voci) con rumore a −70 e −60 dBFS. **Misura shadow**: la traiettoria dei
guadagni downward è calcolata sulla miscela (limiter spento) e applicata separatamente alla voce pulita e al rumore:
variazione della voce (parti attive entro 45 dB dal picco), della voce debole (tra 45 e 25 dB sotto il picco: fini di
parola, code, consonanti), riduzione del rumore nelle pause (150 ms dopo ogni frase esclusi), transizioni/s.
I dataset sono letti dalla copia locale di ZYGOTE-TUNE e non vengono ridistribuiti.

### 4.10 Expander multibanda (`research/multiband_expander_study.py`)
Misura shadow su parlato sintetico e reale con rumore bianco e rosa: rumore tolto durante il parlato e nelle pause,
variazione delle alte del parlato, per expander wideband e a 3 bande (crossover sottrattivi LR4 realizzabili e bande
ideali non causali come limite superiore).

## 5. Test automatici

`scripts\build.ps1` esegue tutti i test (Catch2, CTest): unità DSP, integrazione plugin, libreria preset (render di
ognuno dei 150 preset), editor a ogni scheda e densità, hosting reale del VST3. Una modifica che cambia i risultati
deve aggiornare il report v0.2.

## 6. Ascolto (da eseguire, non ancora svolto)

- A/B a loudness allineata (ITU-R BS.1770 integrata, ±0.1 LU) tra ZSCA, baseline e bypass, in cieco (ABX o
  MUSHRA ridotto secondo ITU-R BS.1534), su registrazioni reali con licenza adeguata (parlato silenzioso e forte,
  canto, sussurro, respiri, plosive, sibilanti, rumore di stanza e ventola, voci di sottofondo, riverbero, distanze
  diverse, strumenti).
- Criteri: naturalezza, attenuazione del rumore, code delle parole, respiri, transienti, picchi, stabilità stereo,
  artefatti. Annotare i casi di fallimento.
- Stato: le misure oggettive usano ora registrazioni reali (sezione 4.9); gli ascolti in cieco non sono ancora stati
  svolti.
