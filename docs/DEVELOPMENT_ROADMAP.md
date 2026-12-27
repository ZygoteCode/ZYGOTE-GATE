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
| M7 Limiter | Peak/true-peak, oversampling, Transient-Aware Limiting, verifica true peak | Fatto; in v0.2 risolto il limite sul rumore fino a Nyquist (band guard) |
| M8 Coordination | Gain Coordination Engine, tutte le combinazioni di moduli | Fatto |
| M9 Stereo | Link parziale, stabilità dell'immagine | Fatto (misurato) |
| M10 Presets | Preset di fabbrica testati | Fatto (150 in v0.2, valutati su registrazioni reali) |
| M11 GUI | Interfaccia completa (stile ZYGOTE COMP), undo/redo, A/B, ricerca, vista engineering | Fatto |
| M12 Validation | Test automatici, misure, confronto con baseline | Fatto su segnali sintetici e (v0.2) su registrazioni reali con rumore aggiunto; mancano ascolti in cieco e test negli host dell'utente |
| M13 Release | Build, pacchetti, documentazione, release GitHub | v0.1.0, v0.2.0 |

## v0.2.0 (lista del proprietario del 2026-12-20, sezioni Validazione e Distribuzione escluse)

| Voce | Stato |
|---|---|
| True peak su rumore a banda larga | Fatto: band guard Chebyshev II + stimatore 0.465/0.535 fs (caso peggiore +0.032 dB a 4×, +0.002 dB a 8×) |
| Confidenza del floor "learning…" | Fatto |
| Output gain sopra 0 dB oltre il ceiling | Fatto: uscita sicura (default) + avviso |
| Latenza fissa | Fatto |
| Stress test del floor su canto/musica continui | Fatto: trovato e corretto un difetto (sovrastima 11 / 27 dB → nessuna) |
| Soglia adattiva, Duck, key EQ, respiri e consonanti, chattering | Fatto |
| Expander multibanda (solo se misurato utile) | Misurato, non adottato (≤ 0.2 dB di beneficio con crossover realizzabili) |
| Upward expansion | Fatto |
| Bypass a loudness allineata, misuratore LUFS | Fatto |
| ADAA sul soft clipper, lookahead condiviso (Compact), bassa latenza (Zero), stili di release | Fatto |
| M/S, surround | Fatto (fino a 7.1) |
| Delta listen, curve di trasferimento, soglie trascinabili, zoom/freeze | Fatto |
| HiDPI, palette per daltonici, tastiera | Fatto (test automatico a 1× e 2×) |
| Ritaratura dei preset su registrazioni reali, bundle, morph A/B | Fatto |
| SIMD e cascate halfband, analisi ridotta a moduli spenti | Fatto (CPU −44 % sul preset Podcast, misurato) |

## v0.3.0 (lista del proprietario del 2026-12-22)
| Voce | Stato |
|---|---|
| Gate che riconosce la voce (armonicità e forma spettrale, deterministico) | Fatto: Voice Focus (valutato su parlanti esclusi dalla taratura) |
| True peak in Compact | Fatto: modalità Compact TP (144 campioni a 48 kHz, Podcast) |
| Standard con meno latenza | Fatto: 48 kHz 255 → 216, 96 kHz 399 → 335 (44.1 kHz invariata: nessuna riduzione esatta possibile) |
| Limiter multibanda (solo se misurato utile) | Misurato, non adottato (IMD 5-11 dB peggiore, beneficio quasi solo sulle plosive) |
| AVX con scelta automatica | Fatto, bit-identico a SSE2; la riduzione di CPU viene dalle ottimizzazioni misurate |
| Confronto misurato con i concorrenti | Fatto (FabFilter, iZotope, Sonible, IK, Accentize; Waves non ospitabile) |

## v0.4.0 (27 dicembre 2026: gate neurale facoltativo)
| Voce | Stato |
|---|---|
| Ricerca: latenza e qualità, reti efficienti, addestramento veloce, perdite, dati, concorrenti | Fatto (fonti in `NEURAL_DESIGN.md`) |
| Formulazione: la rete regola le soglie di un banco di gate logistici | Fatto; versione 2 corretta prima di addestrare |
| Esame fisso di 124 scene mai sentite, misure dirette, tetti teorici, confronto con DSP e concorrenti | Fatto (`exam.py`, `ideal.py`; i risultati dei prodotti altrui restano privati) |
| Prove pilota: velocità, a memoria, tassi, parti, larghezze | Fatte il 24 dicembre 2026: 64 canali, tasso dimezzato, quattro buchi nelle scene trovati e corretti |
| Addestramento: kernel CUDA propri, blocco con gradiente a mano, scene sulla scheda, trainer a tempo fisso | Fatto e verificato |
| Motore C++ (SSE2/AVX, 44,1-192 kHz) | Fatto anche per la versione 2: uguale al codice di addestramento entro 2·10⁻⁷ |
| Integrazione nel processore, 7 parametri, striscia NEURAL | Fatto: spenta, 504 render su 504 identici alla v0.3.0 |
| Dati: ARCA23K e AVID scaricati, filtrati, divisi per autore; voci ripulite dal loro fondo | Fatto (`NEURAL_DATA.md`) |
| Addestramento sulla scheda grafica | Fatto il 27 dicembre 2026, 90 minuti, per ordine del proprietario |
| Valutazione su materiale mai sentito e contro i prodotti installati | Fatta (`DEVELOPMENT_LOG.md`); punto debole: urli e note altissime, quasi pure |
| Ascolto del proprietario | Fatto il 27 dicembre 2026: "Suona bene" |
| Rifinitura breve per le voci altissime | Proposta e non voluta per la 0.4.0: il limite è scritto nel manuale, nel README e nelle note di rilascio |
| Preset neurali, manuale, release | Fatto: categoria *Neural* con dodici preset che accendono la rete; uscendone, interruttore e latenza tornano com'erano |

## Aperti dopo v0.4.0
- Gate neurale: urli, registro di fischio e note quasi pure sopra 1 kHz circa presi per bip. Rimedio studiato: voci vere alzate di un'ottava e mezza fra le scene e una rifinitura di circa
  20 minuti dalla rete attuale (il programma di addestramento non sa ancora ripartire da una rete finita). Parte solo per ordine del proprietario.
- Gate neurale: pause meno profonde con rumore fortissimo (3-9 dB sotto la voce), grida nel rumore tagliate più del parlato, carico sul processore da misurare quando il proprietario lo chiede.

## Aperti dopo v0.3.0
- Waves: verificare in una DAW (la shell richiede WMIC.exe).
- IMD: Sonible pure:limit misura −110 dB contro −99 dB (inudibili entrambi).
- Rumori nelle pause: chiuso dalla v0.4 con il gate neurale (da 0 ms).
- CPU: Ozone 12 Maximizer e IK Brickwall usano meno CPU (0.9 / 2.5 % contro 5.9 %), senza tenere il true peak.
- Loudness: Sonible smart:limit è 0.07 LU più forte allo stesso ceiling.
- True peak a 48 kHz: 3 render di regressione su 468 leggono fino a 0.008 dB più della v0.2 (nessuno oltre il caso
  peggiore della v0.2).
- Ricerca stereo linking, psicoacustica degli artefatti, metodologia dei listening test (filone M1 interrotto).
- Ascolti in cieco a loudness allineata su registrazioni reali.
- Test negli host dell'utente; validatori esterni (pluginval, Steinberg VST3 validator) da scaricare previa approvazione.
- Installer, firma del codice, altre piattaforme (esclusi da questo giro su indicazione del proprietario).

Regole di rilascio (dal proprietario, 2026-12-20): ogni blocco di lavoro viene committato e pushato su GitHub; a ogni
aggiornamento importante si pubblica una release GitHub **normale (non pre-release)** con changelog in inglese,
VST3 e i file necessari.
