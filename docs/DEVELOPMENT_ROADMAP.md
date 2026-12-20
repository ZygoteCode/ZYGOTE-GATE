# ZYGOTE GATE — Development roadmap

Stato delle milestone della specifica. "Fatto" significa implementato **e** verificato da test o misure
riproducibili; ciò che manca è elencato esplicitamente.

| Milestone | Contenuto | Stato |
|---|---|---|
| M1 Research | Circuiti di riferimento, limiting digitale, true-peak, noise floor, stereo, psicoacustica | Fatto per 3 temi su 4 (`docs/RESEARCH.md`); il filone stereo/psicoacustica/metodologia d'ascolto si è bloccato ed è stato interrotto: da ripetere |
| M2 Foundation | Progetto JUCE/CMake, VST3 + Standalone, parametri, stato, test | Fatto |
| M3 Baselines | Gate, expander, limiter convenzionali + harness di misura | Fatto |
| M4 ZSCA | Signal Analysis Engine + Signal State Memory | Fatto |
| M5 Gate | Gate adattivo + Vocal Tail Preservation | Fatto (validato su corpus sintetico) |
| M6 Expander | Espansione downward + Dynamic Floor Management | Fatto |
| M7 Limiter | Peak/true-peak, oversampling, Transient-Aware Limiting, verifica true peak | Fatto (limite dichiarato: rumore fino a Nyquist) |
| M8 Coordination | Gain Coordination Engine, tutte le combinazioni di moduli | Fatto |
| M9 Stereo | Link parziale, stabilità dell'immagine | Fatto (misurato) |
| M10 Presets | 144 preset di fabbrica testati | Fatto |
| M11 GUI | Interfaccia completa (stile ZYGOTE COMP), undo/redo, A/B, ricerca, vista engineering | Fatto |
| M12 Validation | Test automatici, misure, confronto con baseline | Fatto su segnali sintetici; mancano corpus reale e ascolti in A/B, test negli host dell'utente |
| M13 Release | Build, pacchetti, documentazione, release GitHub | v0.1.0 |

## Aperti dopo v0.1.0
- Ricerca stereo linking, psicoacustica degli artefatti, metodologia dei listening test e corpora con licenza (filone M1 interrotto).
- Corpus di registrazioni reali con licenza esplicita (o registrazioni proprie) e ascolti in cieco a loudness allineata.
- Test negli host dell'utente; validatori esterni (pluginval, Steinberg VST3 validator) da scaricare previa approvazione.
- True peak per contenuto a banda larga fino a Nyquist (stimatore più largo o filtro di banda, con più latenza).
- Installer (richiede uno strumento esterno, es. Inno Setup: da approvare).

Regole di rilascio (dal proprietario, 2026-12-20): ogni blocco di lavoro viene committato e pushato su GitHub; a ogni
aggiornamento importante si pubblica una release GitHub **normale (non pre-release)** con changelog in inglese,
VST3 e i file necessari.
