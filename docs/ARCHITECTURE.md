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
| A Signal Analysis Engine | `DSP/SignalAnalysis/SignalAnalysis.h` | detector per canale (peak veloce/lento, RMS AES17), livello short-term, onset, pendenza, modulazione, 3 bande |
| B Signal State Memory | `DSP/SignalMemory/SignalMemory.h` | noise floor (DFM), floor per banda, attività con hangover, livello di programma, confidenze, densità di onset, coda |
| C Gate Engine | `DSP/Gate/GateEngine.h` | macchina a stati con isteresi, curva S di apertura, chiusura lineare in dB, Vocal Tail Preservation, respiri, floor target |
| D Expander Engine | `DSP/Expander/ExpanderEngine.h` | curva downward con knee e range, caratteri, Adaptive (relativo al floor), release adattivo |
| E Limiter Engine | `DSP/Limiter/LimiterEngine.*` | soft clip sovracampionato, detection sample/true peak, due percorsi d'attacco sicuri, hold di release, release a due stadi, verifica true peak, clamp contato |
| F Gain Coordination | `DSP/ZSCA/ZscaProcessor.cpp` | combinazione coordinata o seriale, commutatori senza click, neutralità esatta |
| G Verifica e metering | `DSP/ZSCA/ZscaProcessor.cpp`, `DSP/Meters/Telemetry.h` | true peak d'uscita, conteggio superamenti, telemetria per campione e per blocco |
| Strategie dei modi | `DSP/ZSCA/ZscaStrategy.*` | costanti interne per modo e impostazioni suggerite |
| Primitive | `DSP/Core/*`, `DSP/Filters/*` | ritardi, massimo mobile, HoldAverage, filtri SVF, FIR Kaiser polifase, stimatore true peak |
| Baseline | `DSP/Baselines/Baselines.h` | gate, expander, limiter convenzionali per il confronto |

Flusso e latenza: `docs/DSP_MATHEMATICS.md` sezione 1.

## 3. Lato plugin (JUCE)

- `PluginProcessor/` — adattatore host: bus principale mono/stereo + sidechain esterna opzionale, lettura
  parametri una volta per blocco (`ParameterReader`, puntatori atomici in cache), pubblicazione meter senza lock
  (`MeterState`), latenza riportata dal message thread (timer 4 Hz) quando lookahead/oversampling cambiano,
  undo/redo (`UndoManager` sull'albero dei parametri), confronto A/B, reset ai default.
- `Parameters/ParameterLayout.*` — 46 parametri con ID stabili (mai rinominare), formattazione dei valori,
  `applyModeDefaults`, esclusioni dai preset (bypass, sorgente sidechain, listen).
- `Presets/PresetManager.*` — preset JSON versionati (`zygote-gate-preset` v1), di fabbrica incorporati nel binario,
  utente in `Documenti/ZYGOTE GATE/Presets/User`, preferiti, ricerca, operazioni utente (i preset di fabbrica non
  possono essere sovrascritti, rinominati o cancellati; la cancellazione usa il cestino).
- `Utilities/AutoController.*` — modalità AUTO (message thread, 2 Hz): statistiche pubblicate dal DSP,
  raccomandazioni, isteresi, confidenza, override manuale.
- `PluginEditor/`, `UI/` — interfaccia nello stile grafico di ZYGOTE COMP (stessi colori, knob, meter, preset bar),
  ridimensionabile; legge i meter a 50 Hz.

### Thread
| Thread | Lavoro |
|---|---|
| Audio | `processBlock` → `ZscaProcessor::process`; scrive solo atomics |
| Message | GUI, preset (file), AUTO, latenza (`setLatencySamples`), undo/redo |

## 4. Stato e compatibilità

Stato salvato come XML dell'albero dei parametri con attributo `stateVersion` (1). Gli ID dei parametri sono
permanenti; i preset con parametri mancanti usano i default, quindi restano validi quando se ne aggiungono.

## 5. Test e strumenti

- `Tests/Unit` (DSP): primitive (garanzie del massimo mobile e di HoldAverage, interpolazione, true peak), baseline,
  ZSCA (neutralità bit-exact, tutte le 8 combinazioni di moduli senza allocazioni e invarianti alla dimensione dei
  blocchi, VTP, curva dell'expander, ceiling a 44.1-192 kHz senza clamp, true peak, floor, latenza, stereo).
- `Tests/Integration`: parametri, stato, layout dei bus, preset (libreria completa, render sicuro di ogni preset,
  operazioni utente), hosting reale del VST3 compilato tramite l'host VST3 di JUCE.
- `Tools/`: `zygate_render` (renderer offline per l'harness Python), `zygate_perf` (CPU), `zygate_ui_snapshot`
  (render della GUI fuori schermo).
- `Analysis/Python/`: harness di misura (`zg`), campagna M12, diagnostiche.

## 6. Licenze

ZYGOTE GATE è AGPL-3.0-only. JUCE 9.0.7 è usato con l'opzione AGPLv3 della sua doppia licenza; i componenti inclusi
in JUCE sono elencati in `THIRD_PARTY_NOTICES.md`. Catch2 (BSL-1.0) e NumPy/SciPy/Matplotlib servono solo allo
sviluppo e non vengono distribuiti col plugin. Nessuna implementazione commerciale è stata copiata; i prodotti citati
(DS201, Dyna-mite, dbx 160, console SSL) sono solo riferimenti ingegneristici della ricerca.
