# ZYGOTE GATE — Development log

Registro cronologico delle decisioni e dei risultati. Le misure citate sono riproducibili con gli strumenti del
repository; ciò che non è stato misurato è indicato come tale.

## 2026-12-20 — Avvio (M1/M2)

- Ispezione ambiente: Visual Studio 2026 (MSVC 14.52) con CMake 4.3.1 + Ninja 1.13.2 inclusi, Git, GitHub CLI
  (account ZygoteCode), Python 3.11 + uv. Nessun repository preesistente per ZYGOTE GATE.
- Dipendenze: JUCE 9.0.7 (AGPLv3 o licenza commerciale) e Catch2 v3.16.1 (BSL-1.0), copiate dalla copia locale
  già verificata di ZYGOTE COMP (stessi tag); `scripts/fetch_dependencies.ps1` le scarica ai tag fissati.
- Licenza: AGPL-3.0-only, come ZYGOTE COMP (JUCE usato con l'opzione AGPLv3). Repository pubblico
  ZygoteCode/ZYGOTE-GATE.
- Ricerca (M1): quattro agenti in parallelo su circuiti analogici di riferimento (DS201, Dyna-mite, dbx 160,
  VCA/RMS THAT), limiting digitale e true-peak (BS.1770, oversampling, soft clip), gate/expander digitali e stima
  del noise floor (minimum statistics, VAD, code delle parole, respiri), stereo link e psicoacustica degli
  artefatti. Le note vanno in `docs/research/research_notes/`, il rapporto in `docs/research/reports/` e poi in
  `docs/RESEARCH.md`.
- M2 fondazione: libreria DSP indipendente da JUCE (`zygote_gate_dsp`), plugin VST3 + Standalone pass-through con
  gain di ingresso/uscita e bypass senza click, 46 parametri con ID stabili (globali, gate, expander, limiter),
  bus sidechain esterno opzionale, stato versionato. Build Release pulita, 9/9 test (inclusi caricamento e
  processing del VST3 compilato tramite l'host VST3 di JUCE a 44.1/48/96/192 kHz).

## 2026-12-20 — M3: primitive e baseline

- `DelayLine`, `SlidingMax` (coda monotona, O(1) ammortizzato) e `HoldAverage` (massimo mobile + media mobile su
  W+1 campioni). Garanzia dimostrata e testata: con l'audio ritardato di W, l'uscita non scende mai sotto la
  richiesta del campione che esce dal ritardo.
- FIR Kaiser progettati a run time (nessuna tabella di coefficienti copiata), interpolatore/decimatore polifase
  a latenza intera, stimatore true-peak 4x/8x con raffinamento parabolico degli estremi: errore < 0.05 dB su
  sinusoidi 1-19 kHz a 44.1/48 kHz (test).
- Baseline da manuale: gate a isteresi (rampe one-pole), expander a rapporto con knee, limiter "semplice" (senza
  lookahead) e "lookahead" (hold + attacco esponenziale). Bug trovato nel gate baseline: l'hold non veniva
  riarmato sopra la soglia di chiusura; corretto secondo il comportamento classico.

## 2026-12-20 — M4-M8: motori ZSCA

- Analisi (detector peak veloce/lento e RMS su scala AES17, livello short-term, onset, pendenza di decadimento,
  modulazione, 3 bande), memoria di stato (floor DFM, attività con hangover tipo P.56, livello di programma,
  confidenze), gate con Vocal Tail Preservation, expander con caratteri e Adaptive, limiter a due percorsi di
  attacco provabilmente sicuri, coordinamento "vince l'attenuazione più profonda" o seriale.
- Bug trovati dai test: (1) contatore delle clamp di sicurezza del limiter a 96/192 kHz: arrotondamento di
  log/exp a livello di 1 ulp → guardia di 1e-6 dB; (2) floor bloccato a -72 dB: il rumore stazionario veniva
  scambiato per "programma" e il cap "floor <= programma - 15 dB" impediva la convergenza → l'evidenza di
  attività ora richiede modulazione sillabica, il livello di programma si apprende solo con >= 1 s di attività
  modulata, e la deviazione standard è stata sostituita da una misura di modulazione robusta ai gradini.

## 2026-12-20 — M10/M11: GUI, preset, AUTO

- GUI nello stile di ZYGOTE COMP (stessi colori, knob, meter, preset bar), undo/redo, A/B, ricerca preset,
  vista engineering. 144 preset in 11 categorie, tutti testati (caricamento, render, ceiling, parlato preservato).
- L'hold adattivo imparava anche le pause tra le frasi (gap fino a 0.6 s) e teneva il gate aperto: ora impara
  solo i gap tra parole (< 0.35 s, limitato a 20-250 ms).

## 2026-12-20 — M12: misure e correzioni guidate dalle misure

Report: `Analysis/Reports/M12_REPORT.md` (script `Analysis/Python/run_m12_measurements.py`).
- Rampa di apertura del gate: la rampa lineare generava più splatter della one-pole della baseline a 0.2 ms →
  curva S (smoothstep): ora -102 dB vs -83 dB a 1 ms, -120 vs -92 a 3 ms, pari a 0.2 ms.
- THD del limiter a 100 Hz con 6 dB di riduzione: -38 dB (peggio della baseline, -51) per il ripple del guadagno
  tra i picchi della forma d'onda → hold di release (10 ms di default, almeno mezzo periodo del fondamentale più
  basso): ora -163 dB (limite numerico); IMD SMPTE da -34 a -69 dB (baseline -40).
- True peak: lo stimatore era corretto, ma l'applicazione di un guadagno che cambia rapidamente crea nuovi picchi
  inter-campione → stadio di verifica true-peak a valle (secondo percorso provabilmente sicuro sul segnale già
  limitato). Inoltre il riferimento di misura (scipy resample_poly) leggeva fino a +0.33 dB in più vicino al bordo
  di banda: sostituito con interpolazione FFT validata (<= 0.002 dB). Risultato: -1.000 dBTP su sinusoidi HF,
  parlato, impulsi; con rumore bianco esteso fino a Nyquist resta uno sforamento di +0.3...+0.7 dB, perché lo
  stimatore (come il meter ITU-R BS.1770) è limitato in banda a 0.45 fs: limite dichiarato.
- Floor DFM: bias del minimo a finestra -2.3 dB su rumore rosa → correzione adattiva proporzionale alla
  fluttuazione del livello nelle pause (minimum statistics): errore medio 0.06 dB.
- CPU (Podcast, 48 kHz stereo, questa macchina): da 8 % a 4.4 % di un core (fase 0 del TP senza calcolo, prodotti
  scalari a 4 accumulatori, limiter spento a costo zero con warm-up prima del crossfade, meter TP più corto,
  oversampling 1x di default perché il TP resta comunque 4x).

## 2026-12-20 — Chiusura della ricerca (M1)

- Il quarto agente di ricerca (stereo linking, psicoacustica degli artefatti, metodologia d'ascolto, corpora) è
  rimasto bloccato per circa due ore e mezza senza produrre note: interrotto su richiesta del proprietario.
- Rapporto finale scritto dalle tre note complete (circuiti analogici; limiting digitale e true peak; gate,
  expander e noise floor): `docs/RESEARCH.md` (copia di `docs/research/reports/`), con le etichette di prova delle
  note e una sezione esplicita sul filone mancante. Lo script delle simulazioni true-peak della ricerca è in
  `Analysis/Python/research/tp_sim.py`.
- Le tre "decisioni aperte" segnalate dal rapporto erano già risolte nell'implementazione: combinazione
  "vince l'attenuazione più profonda" tra gate ed expander con il limiter sopra; detector Hybrid (picco veloce per
  aprire, picco lento per chiudere) con isteresi di default 6 dB; profondità del gate per modo (12-50 dB).
- 8×: stimatore true-peak a banda più larga (0.475 fs): sforamento peggiore sul rumore bianco fino a Nyquist da
  +0.71 a +0.51 dB a 48 kHz.
