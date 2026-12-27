# ZYGOTE GATE — Architettura

## 1. Obiettivi architetturali

- Tutta l'elaborazione in una libreria C++20 indipendente da JUCE e dalla GUI (`zygote_gate_dsp`), usata identica
  da plugin, renderer offline e test.
- Tre moduli (Gate, Expander, Limiter) controllabili e disattivabili singolarmente, coordinati da un'architettura
  condivisa (ZSCA) con matematica documentata (`docs/DSP_MATHEMATICS.md`).
- Contratto real-time: nessuna allocazione, lock, I/O o chiamata virtuale per campione nel callback audio.
- Determinismo: stesso ingresso, stessi parametri ⇒ stessa uscita, indipendentemente dalla dimensione dei blocchi.

## 2. ZYGOTE Signal Control Architecture (ZSCA)

| Componente | File | Ruolo |
|---|---|---|
| A Signal Analysis Engine | `DSP/SignalAnalysis/SignalAnalysis.h` | detector per canale (peak veloce/lento, RMS AES17), livello short-term, onset, pendenza, modulazione, 3 bande, onset acuti, inclinazione spettrale, armonicità |
| B Signal State Memory | `DSP/SignalMemory/SignalMemory.h` | noise floor (DFM con evidenza modulata e tonale, stazionarietà a lungo termine), floor per banda, attività con hangover, livello di programma, confidenze, densità di onset, coda, stato di apprendimento |
| C Gate Engine | `DSP/Gate/GateEngine.h` | macchina a stati con isteresi, curva S di apertura, chiusura lineare in dB, Vocal Tail Preservation, segnali di respiro e consonante, Voice Focus (soglia che segue la sonorità), floor target, conteggio del chattering (soglia adattiva, evidenza di voce e duck nel processore) |
| D Expander Engine | `DSP/Expander/ExpanderEngine.h` | curva downward con knee e range, curva upward separata, caratteri, Adaptive (relativo al floor o al programma), release adattivo |
| E Limiter Engine | `DSP/Limiter/LimiterEngine.*` | soft clip sovracampionato con ADAA, band guard con banda della catena true peak per frequenza di campionamento, detection sample/true peak, due percorsi d'attacco sicuri, hold di release e stili, release a due stadi, verifica true peak con riuso della stima, topologie Standard e Compact (sample o true peak, verifica dopo i guadagni downward), conversioni in cache, clamp contato |
| F Gain Coordination | `DSP/ZSCA/ZscaProcessor.cpp` | combinazione coordinata o seriale, boost upward, M/S, uscita sicura, topologie di latenza (Standard, Compact, Compact TP, Zero, fissa), commutatori senza click, neutralità esatta |
| G Verifica e metering | `DSP/ZSCA/ZscaProcessor.cpp`, `DSP/Meters/Telemetry.h`, `DSP/Meters/Loudness.h` | true peak d'uscita (solo mentre l'editor è aperto), conteggio superamenti, loudness BS.1770, bypass a loudness allineata, delta listen (riferimento del limiter attraverso la band guard), telemetria per campione e per blocco |
| N Gate neurale (v0.4, facoltativo) | `DSP/Neural/*` | stadio davanti a tutti gli altri, con latenza propria: front-end, tronco, 32 gate con un filtro che contiene il proprio ritardo, 0-10,7 ms (LIVE), gate per riga (STUDIO), presenza di voce e respiro; spento o senza modello non esegue nulla ([NEURAL_DESIGN](NEURAL_DESIGN.md)) |
| Strategie dei modi | `DSP/ZSCA/ZscaStrategy.*` | costanti interne per modo, stili di release, impostazioni suggerite |
| Primitive | `DSP/Core/*`, `DSP/Filters/*` | ritardi, massimo mobile (con percorso rapido), HoldAverage, filtri SVF (campana per la key EQ), Chebyshev II (ritardo di gruppo in continua), FIR Kaiser polifase (double e float SSE2/AVX), cascate halfband, stimatori true peak (con raffinamento saltato dove non serve) |
| Dispatch SIMD | `DSP/Core/Simd.*`, `DSP/Core/SimdAvx.cpp` | rilevamento AVX (CPUID + XGETBV) all'avvio, kernel AVX in un'unica unità compilata con `/arch:AVX` (senza FMA) con la stessa disposizione delle corsie e lo stesso ordine delle operazioni dei kernel SSE2: risultati bit-identici su ogni CPU; `ZYGOTE_NO_AVX=1` forza SSE2 |
| Baseline | `DSP/Baselines/Baselines.h` | gate, expander, limiter convenzionali per il confronto |

Flusso e latenza: `docs/DSP_MATHEMATICS.md` sezione 1.

## 3. Lato plugin (JUCE)

- `PluginProcessor/` — adattatore host: bus principale mono, stereo o surround fino a 7.1 (stesso layout in e out) +
  sidechain esterna opzionale (mono, stereo o come il bus), lettura parametri una volta per blocco
  (`ParameterReader`, puntatori atomici in cache), pubblicazione meter senza lock (`MeterState`, compresi LUFS,
  chattering e stato del floor), latenza riportata dal message thread (timer 4 Hz), undo/redo (`UndoManager`
  sull'albero dei parametri), confronto A/B con morphing (slot A e B intatti durante il morph), reset ai default,
  azzeramento del loudness integrato, target di loudness salvato con la sessione.
- `Parameters/ParameterLayout.*` — 69 parametri con ID stabili (mai rinominare; v0.3: `gateVoice`, v0.4: `neural*`), formattazione dei valori,
  `applyModeDefaults`, esclusioni dai preset (bypass, sorgente sidechain, listen, delta listen, bypass a loudness
  allineata, modalità di latenza, latenza fissa, modalità e latenze del gate neurale: un preset non deve cambiare la latenza della sessione). Unica eccezione,
  `kNeuralSwitch`: i preset fatti per la rete.
- `Presets/PresetManager.*` — preset JSON versionati (`zygote-gate-preset` v1), di fabbrica incorporati nel binario,
  utente in `Documenti/ZYGOTE GATE/Presets/User`, preferiti, ricerca, operazioni utente (i preset di fabbrica non
  possono essere sovrascritti, rinominati o cancellati; la cancellazione usa il cestino), bundle `.zgbundle`
  (`zygote-gate-bundle` v1) in esportazione e importazione (rinomina sui conflitti, voci non valide saltate).
  Un preset che contiene `neuralMode` (categoria *Neural*, o preset utente salvati con la rete accesa) accende la rete e ne decide la latenza, anche la modalità di latenza se
  la porta. Le posizioni di prima restano nello stato (`neuralBefore`) accanto a quelle date dal preset (`neuralPreset`): il primo preset senza rete le rimette, a meno che
  qualcuno non abbia mosso l'interruttore nel frattempo. Così chi sfoglia la lista non si ritrova la rete accesa davanti a un preset che non la prevede.
- `Utilities/AutoController.*` — modalità AUTO (message thread, 2 Hz): statistiche pubblicate dal DSP,
  raccomandazioni, isteresi, confidenza, override manuale.
- `PluginEditor/`, `UI/` — interfaccia nello stile grafico di ZYGOTE COMP (stessi colori, knob, meter, preset bar),
  ridimensionabile (1160×780 - 2560×1860, base 1280×930); striscia del gate neurale (`UI/NeuralStrip.*`); vista centrale a schede (storico con soglie trascinabili,
  zoom e freeze; curve di trasferimento; misure), misuratore LUFS, palette per daltonici a ruoli di colore
  (preferenza condivisa in `Documenti/ZYGOTE GATE/settings.xml`), navigazione da tastiera; legge i meter a 50 Hz.

### Thread
| Thread | Lavoro |
|---|---|
| Audio | `processBlock` → `ZscaProcessor::process`; scrive solo atomics |
| Message | GUI, preset (file), AUTO, latenza (`setLatencySamples`), undo/redo |

## 4. Stato e compatibilità

Stato salvato come XML dell'albero dei parametri con attributo `stateVersion` (1). Gli ID dei parametri sono
permanenti; i preset con parametri mancanti usano i default, quindi restano validi quando se ne aggiungono.

## 5. Test e strumenti

- `Tests/Unit` (DSP): primitive (garanzie del massimo mobile e di HoldAverage, interpolazione polifase e halfband,
  true peak), baseline, ZSCA (neutralità bit-exact anche in 5.1, tutte le 8 combinazioni di moduli senza allocazioni
  e invarianti alla dimensione dei blocchi, VTP e consonanti, duck, soglia adattiva, key EQ, chattering, curve
  downward e upward, ceiling a 44.1-192 kHz senza clamp in tutte le topologie, true peak su rumore a banda larga,
  band guard, ADAA, uscita sicura, stili di release, floor con programma continuo e ronzio, latenze, loudness EBU
  3341, delta listen, bypass a loudness allineata, M/S).
- `Tests/Integration`: parametri, stato, layout dei bus (fino a 7.1), preset (libreria completa, render sicuro di ogni
  preset, operazioni utente, bundle), morph A/B, editor a ogni scheda alle dimensioni limite e a densità 1× e 2×,
  hosting reale del VST3 compilato tramite l'host VST3 di JUCE.
- `Tools/`: `zygate_render` (renderer offline per l'harness Python; filtro delle colonne di telemetria),
  `zygate_perf` (CPU, migliore di N ripetizioni), `zygate_ui_snapshot` (render della GUI fuori schermo, schede,
  palette, densità; dalla v0.3 `--components`: costo per blocco funzionale), `zygate_host` (host VST3 del confronto
  con i concorrenti: parametri per nome, render compensato in latenza, tempo di elaborazione).
- `Analysis/Python/`: harness di misura (`zg`), campagne M12, v0.2 e v0.3, regressione contro la v0.2.0 (renderer
  compilato dal tag), Voice Focus su PTDB-TUG, confronto con i concorrenti, CPU alternata, stress test del floor,
  preset su registrazioni reali, studi di ricerca (stimatore true peak, expander e limiter multibanda), diagnostiche.

## 6. Licenze

ZYGOTE GATE è AGPL-3.0-only. JUCE 9.0.7 è usato con l'opzione AGPLv3 della sua doppia licenza; i componenti inclusi
in JUCE sono elencati in `THIRD_PARTY_NOTICES.md`. Catch2 (BSL-1.0) e NumPy/SciPy/Matplotlib servono solo allo
sviluppo e non vengono distribuiti col plugin. Nessuna implementazione commerciale è stata copiata; i prodotti citati
(DS201, Dyna-mite, dbx 160, console SSL) sono solo riferimenti ingegneristici della ricerca.
