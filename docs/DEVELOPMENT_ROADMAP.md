# ZYGOTE GATE — Development roadmap

Stato delle milestone della specifica. "Fatto" significa implementato **e** verificato da test o misure
riproducibili; ciò che manca è elencato esplicitamente.

| Milestone | Contenuto | Stato |
|---|---|---|
| M1 Research | Circuiti di riferimento, limiting digitale, true-peak, noise floor, stereo, psicoacustica | In corso (ricerca parallela) |
| M2 Foundation | Progetto JUCE/CMake, VST3 + Standalone pass-through, parametri, stato, test | Fatto |
| M3 Baselines | Gate, expander, limiter convenzionali di riferimento + harness di misura | Da fare |
| M4 ZSCA | Signal Analysis Engine + Signal State Memory | Da fare |
| M5 Gate | Gate adattivo + Vocal Tail Preservation | Da fare |
| M6 Expander | Espansione downward + Dynamic Floor Management | Da fare |
| M7 Limiter | Peak/true-peak limiting, oversampling, Transient-Aware Limiting | Da fare |
| M8 Coordination | Gain Coordination Engine, tutte le combinazioni di moduli | Da fare |
| M9 Stereo | Link parziale, stabilità dell'immagine | Da fare |
| M10 Presets | 120-150 preset di fabbrica testati | Da fare |
| M11 GUI | Interfaccia completa (stile ZYGOTE COMP) | Da fare |
| M12 Validation | Test automatici, misure, confronto con baseline, test in host | Da fare |
| M13 Release | Build ottimizzate, pacchetti, documentazione, release GitHub | Da fare |

Regole di rilascio (dal proprietario, 2026-12-20): ogni blocco di lavoro viene committato e pushato su GitHub; a ogni
aggiornamento importante si pubblica una release GitHub **normale (non pre-release)** con changelog in inglese,
VST3 e i file necessari.
