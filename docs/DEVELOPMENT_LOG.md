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
