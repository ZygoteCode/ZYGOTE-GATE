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

## 2026-12-20/21 — v0.2.0

Lista di miglioramenti del proprietario (tutte le voci tranne Validazione e Distribuzione), in blocchi committati.

- **Limiter.** Band guard Chebyshev II di ordine 14 prima della detection true peak (simulazione: errore dello
  stimatore su rumore bianco da 0.99 a 0.03 dB; misurato: caso peggiore −0.968 dBTP a 4× e −0.998 a 8× contro
  −0.385 senza guardia, ceiling −1). Il test d'impulso della latenza va fatto a guardia spenta: l'IIR sparge
  l'impulso su due campioni (0.27 campioni di ritardo di gruppo). Uscita sicura, topologie Compact e Zero, latenza
  fissa, stili di release, ADAA sul residuo del soft clipper (alias −22...−25 dB; a frequenze alte il clipping
  pesante è un po' più morbido, documentato).
- **Gate.** Soglia adattiva, Duck, key EQ, segnale di respiro spettrale (pause 0.45 dB più profonde, respiri
  invariati), segnale di consonante (il corpus sintetico non lo distingueva: le consonanti erano già protette
  dall'hold adattivo; scenario mirato con occlusione di 150 ms e impostazioni veloci), indicatore di chattering.
- **Expander.** Upward come curva separata (boost sommato al gate; in Compact applicato prima del ritardo per
  mantenere il limite superiore). Multibanda: prototipo con misura shadow su parlato sintetico e reale: beneficio
  trascurabile con crossover realizzabili → non adottato.
- **Stereo.** M/S (link del limiter forzato a 1 in Compact + M/S per la garanzia), surround fino a 7.1.
- **Loudness.** Misuratore BS.1770 (casi EBU 3341 entro 0.1 LU), bypass a loudness allineata, delta listen.
- **CPU.** Profilato con `zygate_perf` (minimo di N ripetizioni: la macchina era al 80-100 % per altri processi,
  confronti sempre back-to-back). Float SSE2, riuso della stima nella verifica, moduli e filtri spenti non
  calcolati, meno logaritmi (−33 %), poi cascate halfband (Podcast −44 % totale, 8× −56 %).
- **GUI.** Schede, curve, soglie trascinabili, LUFS, delta/match, palette, tastiera, test a 1×/2×; dimensione
  minima alzata a 1160×780 perché a 1040×700 i testi delle combo venivano troncati.
- **Floor su programma continuo.** Lo stress test (canto VocalSet continuo, musica continua) ha mostrato una
  sovrastima del floor di 11 / 27 dB e fino a 9 dB di attenuazione sui passaggi piano: l'evidenza di attività
  richiedeva modulazione sillabica. Aggiunte armonicità (autocorrelazione della banda media) e stazionarietà a lungo
  termine; il ronzio veniva acquisito in 18 s perché il suo gradino d'inizio veniva appreso come "programma" →
  apprendimento del programma tonale solo dopo 3 s di materiale che cambia: 6.9 s. Il test standard del floor è
  rimasto identico.
- **Preset.** 150 preset (6 nuovi per le funzioni v0.2), bundle, morph A/B, valutazione su registrazioni reali
  (PTDB-TUG, VocalSet, copie locali di ZYGOTE-TUNE) a più livelli di rumore e ritaratura (vedi V020_REPORT).

## 2026-12-22 — v0.3.0

Lista del proprietario per la v0.3: gate che riconosce la voce, true peak in Compact, Standard con meno latenza,
limiter multibanda solo se misurato utile, AVX con scelta automatica, confronto misurato con i concorrenti
installati. Regola di questo giro: nessuna regressione; per verificarla il renderer della v0.2.0 è stato compilato
dal tag git e confrontato su ogni preset (`run_regression_vs_v020.py`).

- **Latenza.** Le uniche riduzioni esatte possibili in Standard erano dentro la catena true peak: il lookahead del
  gate non si può sovrapporre a quello del limiter senza che il limiter veda il segnale non ancora attenuato
  (provato a ragionamento: sovra-limitazione su duck e sugli attacchi del gate). La catena era progettata in
  proporzione a fs (0.465/0.535): a 48 kHz e oltre interpolava con fatica una banda inutile. Progetto per la banda
  audio: guardia che passa 20.45 kHz ovunque. Prima versione: arresto il più basso possibile con ordine ≤ 16 → a
  96 kHz 3 campioni di ritardo di gruppo e dispersione forte (il confronto di regressione mostrava null di +2 dB:
  non era un cambio di livello ma di fase) → vincolo ≤ 12.5 µs. Finestra di verifica fissa a 16 campioni provata e
  scartata (rumore denso limitato di 9 dB: +0.14 dB a 48 kHz).
- **Compact TP.** Nuova modalità invece di attivare il true peak in Compact: con l'interruttore true peak acceso di
  default, le sessioni e i preset in Compact avrebbero cambiato latenza.
- **Regressione trovata dal confronto con i concorrenti.** THD sotto riduzione con true peak a 48 kHz −122 dB
  (v0.2 −167.6): la verifica correggeva la differenza di ondulazione tra i due interpolatori a ogni picco. Il
  difetto c'era già nella v0.2 in forma minore (300 Hz: −149 dB). Prima scelta: tolleranza di 4e-4 sugli
  sforamenti apparenti; la campagna v0.3 ha poi mostrato il true peak a 8× peggiorato di 0.0026 dB → scansione della
  tolleranza: 5e-5 basta per la THD (< −150 dB ovunque) e lascia il true peak identico al caso senza tolleranza.
  Nello stesso giro una "deviazione" della risposta di 0.0074 dB a 20 kHz si è rivelata un artefatto del metodo
  Welch (il ritardo di gruppo della guardia porta parte di ogni segmento d'uscita fuori dalla sua finestra): con
  rumore periodico a regime la risposta è piatta entro 0.00005 dB, come nella v0.2.
- **CPU.** AVX bit-identico a SSE2 implementato, ma da solo non dava un guadagno misurabile: il profilo per blocchi
  (`zygate_perf --components`) mostrava che il costo era nei logaritmi/esponenziali per campione e nei filtri tenuti
  caldi. Ottimizzazioni tutte bit-identiche (verificate con il confronto con la v0.2 e AVX/SSE2).
- **Voice Focus.** Taratura su metà dei parlanti, valutazione sull'altra metà. L'esenzione delle consonanti dal
  rialzo della soglia annullava l'effetto sui click (sono inizi di energia acuta come le fricative): tolta; costo
  misurato sulle consonanti a inizio frase 0.26 dB a Voice 100 %. Il preset "Voice Focus Gentle" (50 %) è stato
  tolto: −0.65 dB sugli eventi non giustificano un preset.
- **Multibanda.** Prototipo "prima la banda bassa", quattro varianti: utile sulle plosive (voce schiacciata 2.8 →
  1.2 dB), da −0.6 a +0.2 dB sotto una cassa, 5-11 dB di IMD in più anche con l'hold di release → non adottato.
- **Confronto con i concorrenti.** Host VST3 proprio (`zygate_host`): la nostra latenza veniva letta prima
  dell'aggiornamento (timer 4 Hz sul message thread) → dispatch loop prima della lettura. Waves non misurabile: la
  WaveShell 16.7 cerca `WMIC.exe`, assente su questo Windows 11, e si blocca durante la scansione.
- **Regressione finale** (motore definitivo, 468 render: ogni preset e modalità a 44.1/48/96 kHz): a 44.1 kHz 51/156
  bit-identici, gli altri entro −101 dB (solo la tolleranza della verifica); nessun sample peak sopra il ceiling o
  sopra la v0.2; true peak oltre il ceiling al massimo 0.0133 dB contro 0.0166 dB della v0.2; a 48 kHz 3 render su
  156 leggono fino a 0.008 dB di true peak in più (nessuno oltre il caso peggiore della v0.2), molti fino a 0.23 dB
  in meno.
- **Regressione trovata nella revisione finale: guardia spenta.** Il confronto guardia accesa/spenta della campagna
  mostrava, solo con la guardia spenta, il true peak peggiore della v0.2 a 48 e 96 kHz (rumore brillante a 96 kHz:
  −0.088 contro −0.543 dBTP; 48 kHz −0.240 contro −0.385): senza guardia il contenuto sopra la banda audio arriva agli
  interpolatori, che ora erano progettati solo per la banda audio. Correzione: il limiter prepara anche il set a banda
  intera della v0.2 e il processore lo usa con la guardia spenta in Standard e Compact TP sopra 44.1 kHz (latenza della
  v0.2 in quel caso; l'interruttore diventa un cambio di latenza, come l'oversampling). Verificato: con la guardia
  accesa uscita bit-identica alla build precedente su tutti i preset; con la guardia spenta 96 kHz −0.960 dBTP invece
  di −0.517 (test). Anche la tabella delle latenze misurava con la guardia spenta: ora con la guardia accesa (true
  peak spento, o pendenza di fase meno il ritardo della guardia in Compact TP), più righe a guardia spenta.
- **Revisione finale dei testi**: i tooltip di Latency, Lookahead, TRUE PEAK e GUARD descrivevano ancora la v0.2
  (niente Compact TP, guardia "da 0.475 fs") → aggiornati prima della build finale; nota di installazione con la
  latenza della v0.3.

## 2026-12-23 — v0.4, gate neurale: tutto tranne l'addestramento

- Ricerca su quattro filoni; formulazione in `NEURAL_DESIGN.md`. Idea guida: il guadagno di Wiener è la logistica del rapporto segnale/rumore, quindi una rete può limitarsi a
  regolare soglia, pendenza e rilascio di 32 gate.
- Addestramento: il collo di bottiglia non erano le moltiplicazioni ma il ciclo nel tempo e le passate sulla memoria. Kernel compilati a runtime, corsie da 16 byte, gradiente a mano:
  da 1,3 a 4,4 TFLOP/s. Poi il collo si è spostato sulle scene (258 → 46 ms).
- Errori trovati dai test, tutti prima di addestrare: un indice che faceva sentire alla rete l'hop successivo; una matrice trasposta passata a un kernel senza riordinarla (visibile solo
  separando 16 e 32 bit); il fruscio delle voci "pulite" lasciato nel bersaglio; scene lunghe più grandi delle fette in memoria; un hop di latenza in più in STUDIO; la media dei pesi
  aggiornata dentro il grafo.
- Uno scarto di 10⁻³ fra C++ e Python sembrava arrotondamento e non lo era: partivano da un frame diverso. Allineati: 10⁻⁷.
- La scheda grafica è condivisa con altri addestramenti: il trainer e il cronometro non partono se qualcun altro calcola, e i tempi misurati insieme ad altri non valgono.

## 2026-12-23 — v0.4, dati per la rete

- Scaricati con l'approvazione del proprietario ARCA23K (8,86 GB) e AVID (2,41 GB) da Zenodo; MD5 giusti per tutti i file. Restano compressi: `archives.py` legge anche gli archivi
  divisi in parti, che `zipfile` rifiuta, e controlla il CRC di ogni membro.
- Regole in `collect.py`, provenienza e numeri in `NEURAL_DATA.md`, elenco degli autori in `data/sounds_used.csv`. Nessun addestramento avviato.
- Difetti trovati nei dati che c'erano già, tutti corretti:
  (1) la divisione fra addestramento e misure finali era per nome di file, e 544 registrazioni DNS avevano pezzi da entrambe le parti → ora per autore o per registrazione;
  (2) un quinto dei pezzi di rumore con colpi e tasti aveva i picchi tagliati, perché regolati sul valore efficace → ora il picco resta sotto il fondo scala;
  (3) il fondo delle voci "pulite" restava quasi tutto nel bersaglio: nelle pause di VCTK −52 dBFS invece di −51, per il rimbombo sotto i 45 Hz → pulizia per registrazione prima
  dell'addestramento, −103 dBFS, frasi invariate (0,02 dB);
  (4) le stanze misurate venivano tutte dallo stesso ambiente → 370 risposte da otto raccolte più 2 273 calcolate.
- Un'ipotesi sbagliata, smentita dalla misura: i libri letti non finiscono a 16 kHz ma quasi tutti a 20.
- 720 file FLAC della copia di FSD50K sul disco sono vuoti (0 byte): saltati.

## 2026-12-23 — v0.4, versione 2 della rete: errori trovati prima di addestrare

Il proprietario ha chiesto di cercare gli errori **prima** del training, non dopo. Sei ricerche in parallelo, una revisione indipendente del codice, un esame fisso e una misura nuova: che cosa farebbe
la struttura con guadagni perfetti (`ideal.py`). Quella misura ha trovato il difetto più grave, invisibile a tutti i test.

- **Il filtro a fase minima scuoteva la voce.** Con guadagni perfetti l'errore era −8 dB: i gate fra le armoniche di un cantante si aprono e chiudono, e la fase li segue. Nuovo filtro: modulo esatto,
  fase comprata con pochi campioni di ritardo; −20 dB a 2,7 ms.
- **I gate LIVE restavano aperti**: il limite dell'innovazione era pensato per i decibel e valeva anche per le probabilità.
- **Sopra i 2 kHz i gate avrebbero imparato ad aprirsi 2,7 ms in ritardo** (tempi del bersaglio sbagliati di un hop).
- **Due perdite si contraddicevano** (a −10 dB una voleva −18 dB di guadagno, l'altra −9,5): il guadagno è ora una potenza imparata della quota.
- **Dati**: voci sotto i 94 Hz lette a 97; respiri senza etichetta nelle stanze; fruscio di AVID; rapporto voce/rumore falsato dal rimbombo; ronzio che ondeggiava come un cantante; scene lunghe con un
  terzo delle pause.
- **Ottimizzatore**: poteva scrivere numeri non validi nei pesi senza fermarsi. Ora ogni passo è controllato sulla scheda.
- **Prova generale**: dopo un'interruzione la ripresa falliva alla fine, dopo tutto il tempo di calcolo (istantanee su due dispositivi). Trovato con 50 passi a tasso zero.
- **Correzione di una nostra affermazione**: "la rete regola le soglie" non è un'idea nuova, esiste dal 2023; il documento ora lo dice.
- **Scheda condivisa**: gli addestramenti sul processore di altri progetti sembravano occupare la scheda; e una nostra corsa avrebbe tolto memoria a chi arrivava dopo. La coda ora li distingue e cede il posto.
- **Un gate per riga anche in LIVE?** Provato con guadagni perfetti: quasi nessun vantaggio, non adottato.
- Nota di metodo: il rendering di otto prodotti altrui sull'esame intero è stato un errore di misura del lavoro (42 minuti); ne bastavano quattro, e sono stati fermati lì.
- **Motore C++ portato alla versione 2** prima delle prove, non dopo: uguale al codice di addestramento entro 2·10⁻⁷ al primo confronto. Mettere le due versioni fianco a fianco ha trovato un
  errore nell'addestramento: il filtro corto di STUDIO non si riduceva quando un gate lascia passare un fondo (nel plug-in sì).
- **Prova di tutta la catena con la rete non addestrata**: esportazione, motore del plug-in, esame, voti. Ha trovato un difetto del plug-in: all'avvio i rilevatori del fondo partivano da una finestra
  piena per un ottavo, e un fondo che parte troppo basso impiega più di 10 secondi a risalire (scena 81: rumore a −25 dB invece di −30). Ora la rete riparte a ogni passo finché la prima finestra
  non è piena, come in addestramento. La prova nuova lo misura: 0,04 di differenza, prima 2,1.
- **LIVE a 1,3 ms.** Con guadagni perfetti 64 campioni di ritardo portano l'errore da 10 a 20 dB sotto la voce (2,7 ms: 22,5): quasi tutto il vantaggio per metà della latenza. Nessuna testa in più
  nella rete: si usa la media fra 0 e 2,7 ms. Cinque latenze LIVE, tutte uguali al codice di addestramento entro 2·10⁻⁷.
- **44,1 kHz**: le otto righe intorno a ogni banda e i periodi dell'altezza erano contati come a 48 kHz, 8 % fuori posto. Corretto; una prova nuova trova l'altezza nello stesso gruppo a cinque
  frequenze di campionamento. **Clip separate da silenzio digitale**: provate con la rete non addestrata, il rumore resta chiuso dal primo millisecondo dopo il vuoto.
- **Picco di calcolo dal vivo**: con le soglie del passo precedente il lavoro del tronco si distribuisce sui campioni fra un passo e l'altro (12 fette per blocco); soglie identiche bit per bit. Così una
  rete più larga resta usabile con buffer da 32-64 campioni.

### Seconda revisione, due lettori indipendenti (23 dicembre, sera)

Tutto trovato e corretto **prima** della prima prova sulla scheda; la coda sarebbe fallita per intero.

- **Memoria**: un passo a 64 canali chiedeva 5,3 GB su 4,8 disponibili. Tre prodotti su cui si appoggia il gradiente si ricalcolano invece di conservarli: 3,7 GB, stessi gradienti.
- **96 canali**: i kernel sommano a coppie e vogliono una potenza di due; con 96 un gettone veniva normalizzato con pezzi di un'altra scena, senza alcun errore visibile. Ora è vietato.
- **Confronti fra prove**: chi aveva le teste intermedie pagava un termine in più; ora ogni controllo somma le stesse parti con gli stessi pesi. L'auto-arresto non sarebbe mai scattato (bastavano due
  costanti per superarlo): ora chiede il 42 % della strada dei gate a un quarto del tempo.
- **Il metro**: guadagno per scena che nascondeva la voce ammutolita; esame rapido senza stanze; punti per un taglio delle basse; fruscio di AVID contato come voce; nessun sussurro vero né frasi piano dopo
  frasi forti. Corretti; 16 scene nuove; le prime 108 miscele sono identiche bit per bit.
- **Dati**: registrazioni DNS di addestramento vicine per numero (quindi quasi sempre della stessa persona) a quelle dell'esame, escluse; metà delle stanze estratte è misurata; più brani con parole; un terzo
  delle scene comincia con il solo rumore; rapporti voce/rumore più difficili. Tempo senza voce: 42 % (esame 40 %, prima 27 %).
- **Respiri**: quelli naturali delle registrazioni erano etichettati "non respiro". Ora non vengono giudicati.
- **Ordine sbagliato, corretto dal proprietario**: le prove erano già in coda mentre si trovavano ancora errori. Coda fermata prima che partisse; riparte solo quando non resta nulla da correggere.
- **La rete impara**, provato senza scheda: quattro scene brevi a memoria, 94 % della strada in 40 passi, 99 % in 200 (con sole costanti 54 %). Prima questo controllo durava troppo e non era mai stato
  portato a termine.
- **Voci fra i suoni del corpo**: tosse, rutti e applausi erano esentati dal controllo dei testi; 359 clip con una voce accanto (un canto di gola, un annuncio, risate) escluse, insieme rifatto.
- **Controlli sulla scheda a pesi fermi**: kernel, blocchi a 64 e 128 canali, rete intera contro il processore (scarti ≤ 10⁻⁴ in 32 bit), programma completo con interruzione e ripresa.

### Terza tornata: altri due lettori nuovi (23 dicembre, notte)

Sul codice di addestramento: nulla di sbagliato in rete, perdita e scene; sei difetti nella coda, nella ripresa, nei limiti di memoria e nella scelta finale. Sul motore: nove difetti nell'uso reale.

- **Clip con dissolvenze**: una dissolvenza in uscita trascinava giù i fondi, che poi impiegano 10 secondi a risalire: dopo un taglio il rumore passava quasi intero (riduzione da −8,6 a −0,5 dB). Il
  motore ricorda il fondo dei 2 secondi prima del silenzio digitale e lo restituisce: −8,6 dB con ogni dissolvenza. In più una scena di addestramento su dieci contiene ora un montaggio così.
- **STUDIO nel silenzio digitale**: i rilevatori delle righe non dormivano (fondo 50 dB troppo basso, 19 dopo 8 s). Ora dormono.
- **Click al cambio di modalità**: la dissolvenza finiva prima che le linee di ritardo fossero piene. Ora l'uscita aspetta. Vale per ogni cambio di latenza, anche senza rete.
- **Suono vecchio**: STUDIO in mono, spento e riacceso, suonava 18 ms della posizione precedente; dopo uno stop si sentivano fino a 94 ms. Il plug-in ora svuota i ritardi quando l'host si ferma.
- **Respiri**: STUDIO li attenuava 16 ms in ritardo, e dietro un gate chiuso l'attenuazione raddoppiava. **Voce nel silenzio digitale**: la probabilità restava a 0,98. **Campioni assurdi** (3·10³⁸): STUDIO
  non si riprendeva. **File di modello rovinati**: il lettore andava in errore invece di rifiutarli. **Latenza** di una modalità scelta a host fermo: ora nota prima della partenza.
- **Il passo era lento per come era scritto**, non per la rete: 74 estrazioni da tensori grandi costavano 40 ms, trenta copie di numeri minuscoli aspettavano ogni volta la scheda. Riscritti giudice,
  STUDIO e scene: stessa perdita, stessi gradienti (10⁻⁷), file di confronto del motore identici bit per bit.
- **Scelta finale**: `finish()` poteva sostituire una rete migliore con una peggiore, o con numeri non validi. **Ripresa**: le istantanee finivano sulla scheda (fino a 382 MB). **Coda**: il primo passo
  poteva chiuderla se un altro programma apriva la scheda.
- Memoria con lotti veri: 8 scene da 8 s a 64 canali, 3,98 GB su 4,8.
- **Plug-in completo provato come in una DAW** con la rete non addestrata incorporata: VST3 in un host, tutte le modalità, prove di integrazione, finestra. Il confronto con il motore ha mostrato che il
  momento della partenza cambiava il suono dei primi secondi: ogni rilevatore nasceva da un solo istante. Ora i primi 128 ms fanno media (kernel, versione di riferimento e motore C++): due partenze
  vicine differiscono di −42 dB nel primo secondo (prima −10) e di −90 dopo cinque.

### La prova generale del programma di training (23 dicembre, notte)

- **Memoria**: le quattro scene fisse si imparano anche sul codice finale: gate 99 % della strada, STUDIO 99 %, righe 96 % (con sole costanti 49, 65 e 62 %).
- **Durata**: `--minutes` contava solo i passi. Ora è il tempo intero, dall'avvio alla rete finita; l'attesa della scheda non ne fa parte. La stima dei controlli finali non si basa più sul primo lotto, che
  compila anche i kernel. Una corsa di un minuto la verifica (`test_trainer.py --minute`): a scheda libera 55 secondi (le prime due versioni avevano dato 48 e 28).
- **Media finale**: con due sole istantanee i coefficienti sommavano a 0,72-1,04 e i pesi uscivano riscalati. Con le cento di una corsa vera la somma era già 1,0000; ora lo è per costruzione.
- **Scheda piena**: un passo che non trova memoria viene saltato, la corsa continua (provato con un errore finto).
- **Lavoro del processore**: un passo chiede circa 870 operazioni in avanti, 450 all'indietro, 550 per le scene e 245 per l'ottimizzatore. Sono poche: a regime decide la scheda.
- **Scheda condivisa**: un programma altrui sotto 1 GB può restare accanto a una prova; con uno più grande la prova si ferma e riprende dopo.

### 44,1 kHz, prima delle prove (24 dicembre)

ZYGOTE REPAIR ha scoperto a training finito che la sua rete, addestrata a 48 kHz, perdeva qualità a 44,1. Controllato qui prima di addestrare: **il difetto c'era**.

- La correzione di ieri aveva riportato in hertz le bande, le otto righe vicine e i periodi dell'altezza. Le 128 righe delle armoniche però si contano in linee della trasformata e in hertz non possono
  stare: a 44,1 kHz il pettine di una voce sarebbe stato fuori posto rispetto all'altezza dell'8,8 % per armonica, mezza armonica alla sesta. In addestramento le due cose vanno sempre d'accordo.
- Ora ogni tabella usa la frequenza nominale (`NeuralNet::nominalRate`): 44,1 kHz è un 48 kHz che corre l'8,8 % più in fretta, dentro le varianti di velocità dell'addestramento (0,83-1,2). Vale per la
  rete, per STUDIO e per il filtro che applica i gate. A 48, 96 e 192 kHz non cambia nulla: motore e codice di addestramento coincidono come prima (≤ 2·10⁻⁷).
- Prova nuova: gli stessi campioni a 44,1 e a 48 kHz (e 88,2/96, 176,4/192), in LIVE e in STUDIO, con un silenzio digitale nel mezzo, danno lo stesso suono bit per bit. Con le tabelle vecchie falliva in
  tutti e sei i casi.
- `run_neural_exam.py --rate 44100` ripete l'esame in una sessione a 44,1 kHz: lo scarto dai 48 kHz si misurerà con la prima rete addestrata.
- L'altro avviso di REPAIR (un tasso di apprendimento pieno rovina una rete che parte da pesi già buoni) non riguarda GATE: si parte da zero con una salita dal 5 %, e una corsa interrotta riprende rete,
  ottimizzatore e punto del programma.

### Le prove: regole di scelta, scritte prima dei risultati (24 dicembre, 21:14)

Otto corse da circa 600 passi, un solo seme. Ogni effetto è la media di quattro corse contro quattro; la colonna `chance` non appartiene a nessuna domanda e dice quanto pesa il caso. Con un solo valore di
confronto nessun effetto si può dire dimostrato: le regole servono a non scegliere guardando i numeri.

| Domanda | Regola |
|---|---|
| Voto (`check`) | La stessa somma, con gli stessi pesi, per ogni corsa. Un effetto più piccolo di `chance` vale come un pareggio. |
| `volume`, `near` | Restano, salvo che peggiorino il voto più di `chance`. In pareggio restano: costano poco al plug-in, e una corsa breve sottovaluta ciò che aggiunge capacità. |
| `early` | Resta solo se migliora il voto più di `chance`: aiuta soprattutto la partenza, che in una corsa breve pesa troppo. |
| `late` | Alleggerisce i picchi di calcolo ma invecchia le soglie di un passo (5,3 ms). Entra solo se il voto e gli inizi di frase in LIVE peggiorano meno di `chance`. |
| `loud` | Il voto la svantaggia per costruzione. Entra solo se in LIVE 2,7 ms e in STUDIO toglie almeno 1 dB in più di rumore, nelle pause o sotto la voce, senza tagliare più voce (al massimo 0,5 punti). |
| `fast` | Il tasso con il voto migliore. In pareggio la media geometrica dei due (0,053): se due tassi valgono uguale, il migliore sta in mezzo. |
| Larghezza | A pari tempo; in pareggio 128 canali, perché una corsa breve favorisce la rete piccola. |
| Durata | Dai voti a 600 e a circa 1380 passi della stessa ricetta si ricava quanto rende ogni raddoppio del tempo. |

### Le otto prove brevi: che cosa hanno deciso (24 dicembre, 21:12-21:45)

`volume`: i 4 gettoni dello spettro intero regolano ogni canale di ogni banda. `near`: ogni banda vede le 8 righe intorno al suo centro. `early`: gate leggibili dopo ogni blocco, solo in addestramento.
`late`: soglie vecchie di un passo. `loud`: i termini del suono contano sei volte. `fast`: tasso 0,08 invece di 0,035.

600 passi, 3,5 minuti di apprendimento ciascuna, scheda libera, nessuna interruzione. Prima dell'addestramento il voto era 1,57-1,60; dopo sta fra 0,689 e 0,736, cioè il 57-60 % della strada verso le migliori
probabilità possibili per i gate, il 60-66 % per STUDIO e per le righe.

| Parte | Effetto sul voto (meno è meglio) | In volte il caso | LIVE 2,7 ms: pause / sotto la voce / voce tagliata / inizi | Decisione |
|---|---|---|---|---|
| `volume` | +0,0099 | 2,5 | 0,0 dB / −0,1 dB / +0,5 punti / 0,0 dB | **fuori**: peggiora, e pesa 82.000 numeri |
| `near` | −0,0027 | 0,7 | +0,5 / 0,0 / 0,0 / 0,0 | resta (pareggio) |
| `early` | +0,0038 | 1,0 | +0,3 / 0,0 / −0,3 / +0,1 | **fuori**: nessun guadagno |
| `late` | +0,0048 | 1,2 | +0,8 / +0,3 / 0,0 / −0,4 | **fuori**: inizi di frase più rovinati, voto peggiore |
| `loud` | −0,0001 | 0,0 | −0,9 / −0,2 / +0,2 / −0,2 | **fuori**: non arriva a 1 dB |
| `fast` (0,08 contro 0,035) | +0,0280 | 7,1 | −1,6 / −0,7 / **+2,0** / −0,1 | tasso basso |
| `chance` | +0,0040 | 1 | +0,1 / 0,0 / +0,3 / +0,1 | misura del caso |

- La risposta più forte è il tasso: quello alto toglie più rumore ma taglia due punti di voce in più. Il migliore dei due sta però al bordo di ciò che è stato provato, e un ottimo al bordo non è una risposta: serie
  `rate`, la ricetta scelta con 0,035 e con la metà.
- Il taglio medio del canto (circa 10 %) viene da una scena sola su nove, con un rumore costante 3 dB sotto la voce: lì è del 55 %; nelle altre otto fra 0 e 7 %. Grida e risate: tre scene su cinque oltre il 20 %. Sono i due
  punti da guardare nelle reti più lunghe.

**Regola della larghezza, corretta prima delle due corse (21:50).** La regola scritta sopra dava il pareggio ai 128 canali e dimenticava il plug-in. Il tronco a 128 canali costa circa tre volte il calcolo; con le
soglie calcolate subito un passo intero cade in un solo buffer, e con buffer da 64 campioni un computer come questo non ce la farebbe. A 128 canali serve quindi `late`, che costa 0,005. I 128 canali
entrano solo se battono i 64 di almeno 0,009, cioè quel costo più il caso; altrimenti 64, calcolo tre volte più leggero e soglie sempre fresche.

### Tasso, larghezza ed esame nel motore vero (24 dicembre, 21:46-22:13)

- **Tasso.** Stessa ricetta, 600 passi: 0,0175 dà 0,6722, 0,035 dà 0,6752, un pareggio. La parabola per i tre tassi provati ha il minimo a **0,022**. Con la radice del rapporto dei passi un'ora chiede circa 0,005: il
  valore di serie del programma (0,01) era il doppio del giusto.
- **Larghezza.** A pari tempo (7,8 minuti) 64 canali 0,6116, 128 canali 0,6233. La regola chiedeva ai 128 un vantaggio di 0,009 e sono peggio di 0,012: **64 canali**, 230.045 pesi.
- **Quanto rende il tempo.** Da 600 a 1380 passi il voto scende da circa 0,671 a 0,612. La parte che manca al minimo possibile cala come i passi alla −0,16: ogni raddoppio del tempo ne toglie circa il 10 %, e a questo
  punto non c'è ancora saturazione.

L'esame (44 scene, motore C++), con la rete da 3,4 e quella da 7,8 minuti:

| | Pause | Sotto la voce | Voce tagliata | Inizi | PESQ |
|---|---|---|---|---|---|
| gate senza rete, preset per rumore di fondo | −8,0 dB | −0,7 dB | 2,6 % | −2,7 dB | 2,24 |
| LIVE 2,7 ms, 3,4 minuti | −11,5 | −4,6 | 3,1 | −3,2 | 2,50 |
| LIVE 2,7 ms, 7,8 minuti | −16,1 | −6,1 | 3,9 | −4,2 | 2,56 |
| STUDIO, 3,4 minuti | −16,6 | −7,2 | 5,7 | −4,6 | 2,66 |
| STUDIO, 7,8 minuti | −21,4 | −8,9 | 5,0 | −5,6 | 2,71 |
| STUDIO, 7,8 minuti, e dietro il gate di quel preset | **−29,1** | −8,9 | 5,0 | −6,4 | 2,68 |

**Il gate classico dietro la rete vale 8 dB nelle pause senza tagliare un punto di voce in più**: la rete abbassa il fondo, e il gate trova finalmente una distanza netta fra voce e rumore.

Controlli di robustezza, con una rete addestrata: 30 dB più piano stessi risultati (pause −11,5, PESQ 2,50); a 44,1 kHz pure (−11,3, 2,50); 44 scene di seguito in un'unica registrazione di 12 minuti e mezzo, nessuna
deriva (PESQ 2,49 contro 2,50); motore C++ contro Python con i pesi veri, suono entro 3·10⁻⁶.

### Quattro buchi trovati dalle prove, corretti prima dell'addestramento (24 dicembre, 22:15-22:30)

Confrontando la rete da 3,4 minuti con quella da 7,8, quasi tutto migliora. Alcune cose no, e un addestramento più lungo le avrebbe solo indurite.

| Buco | Misura | Causa | Correzione |
|---|---|---|---|
| **Sussurri veri** presi per rumore | con rumore 21 dB sotto: tagliato il 22 % della voce, contro il 6 % del parlato e dei sussurri *calcolati* | quelli calcolati erano un'altra cosa: 16 dB troppo cupi, attacchi molli (13 dB in 10 ms contro 22). La rete aveva imparato l'imitazione | generatore nuovo (`whispered`): senza corde vocali la vocale diventa chiara e debole, `s`, `t` e `k` restano uguali. Spettro entro 2 dB dai veri fra 200 Hz e 6 kHz, brillantezza −0,6 contro −0,3 dB, attacchi 20 contro 22 |
| **Grida e risate** | tagliate dal 7 all'11 % | 20 minuti di suoni veri in tutto, il 5 % delle scene | quota da 7 a 12 % delle voci parlate |
| **Bip**, metronomo, telefono, sirene passano interi (0 dB) | toni da 300 a 2.765 Hz, anche dopo 7,8 minuti | ogni tono calcolato sfumava; nessuno partiva e si fermava di colpo | generatore `beeps`: toni di livello costante, a gruppi, doppi, sirene; nel 12 % delle scene. Ronzii e fischi che partono all'improvviso: da 12 a 35 % |
| **Canto a bocca chiusa** tolto di 10-19 dB | "mmm" a 150 Hz | nessuna raccolta ne contiene; la rete lo prende per un motore | filtro di bocca chiusa sul 6 % delle voci |

Le note tenute, dritte o con vibrato, da 100 a 880 Hz, restano intatte (0,0 dB dopo 7 secondi). Le sonde stanno in `ML/zgml/probe.py` e si ripetono su ogni rete nuova.

**Due corse di conferma** (stessa ricetta, 1380 passi, 7,8 minuti; cambiano solo le scene). La prima con sussurri, bip e bocca chiusa corretti; la seconda anche con 66 registrazioni in più di grida, risate e
sussurri, scartate all'inizio per un fondo fra 20 e 30 dB sotto la voce che la pulizia toglie comunque (`felt` passa da 206 a 272 registrazioni, da 19 a 29 minuti; controlli ed esame non cambiano).

| | Prima | Prima corsa | Seconda corsa |
|---|---|---|---|
| sussurri veri tagliati, rumore a 21 dB, LIVE / STUDIO | 31 / 22 % | 13 / 7 % | **15 / 8 %** |
| sussurri veri tagliati, rumore a 12 dB | 45 / 34 % | 27 / 16 % | **24 / 14 %** |
| grida e risate tagliate, rumore a 21 dB | 16 / 10 % | 10 / 7 % | **9 / 6 %** |
| parlato tagliato, rumore a 21 dB | 6,3 / 4,2 % | 5,3 / 3,1 % | 4,9 / 3,0 % |
| bocca chiusa a 150 Hz, dopo 4,5 s | −21 / −21 dB | −0,4 / −0,4 | **−3,6 / −3,6 dB** |
| bip a 2,8 kHz | −3 / −1 dB | −10 / −8 | **−16 / −14 dB** |
| melodia di un telefono | 0 / 0 dB | −4 / −3 | −8 / −7 dB |
| bip a 1 kHz, due toni insieme | 0 dB | 0 dB | −2 / −1 dB |
| sirena, fischio a 640 Hz | 0 dB | 0 dB | 0 dB |
| esame, LIVE 2,7 ms: pause / sotto la voce / voce tagliata / PESQ | −16,1 / −6,1 / 3,9 / 2,56 | −15,5 / −5,7 / 3,0 / 2,55 | −15,2 / −5,7 / **2,8** / 2,55 |
| esame, STUDIO | −21,4 / −8,9 / 5,0 / 2,71 | −19,8 / −8,2 / 4,0 / 2,71 | −20,5 / −8,3 / **3,7** / 2,70 |
| esame, solo grida e risate: voce tagliata, LIVE / STUDIO | 7,0 / 11,5 % | 5,2 / 8,4 % | **2,1 / 2,5 %** |

**Quanto pesa davvero il caso.** I voti delle tre corse sono 0,6116, 0,5887 e 0,6055: media 0,602, sparpagliamento 0,012. La colonna `chance` delle otto prove (0,004) confrontava corse con le stesse scene ed era
troppo ottimista. Sul voto generale le correzioni non hanno quindi un effetto dimostrabile, né buono né cattivo; sull'esame la voce tagliata scende di 1,1 punti in LIVE (intervallo al 95 %: da 0,2 a 2,1) e le pause
perdono 0,9 dB. I difetti cercati sono migliorati in entrambe le corse. Rilette con questo metro, le risposte su `near`, `early`, `late` e `loud` sono pareggi; tasso alto e larghezza restano decisi.

Restano aperti: toni puri sotto 1,5 kHz, che un soprano può cantare davvero (nel dubbio un gate per voci resta aperto), e i sussurri veri, ancora tagliati più del parlato.

### La ricetta e la durata dell'addestramento vero

64 canali, 3 blocchi più 2 per STUDIO, sola parte facoltativa `near`; 8 scene da 8 s per passo; tasso 0,022 per 600 passi, diviso per la radice del rapporto dei passi. `python -m zgml.pilot --long 90` scrive il comando.

La parte che manca al minimo possibile cala come i passi alla −0,18 (0,671 a 600 passi, 0,602 a 1380). Stima, non promessa: gli stessi conti su PESQ e pause, dalle reti da 3,4 e 7,8 minuti.

| Durata | Passi | Voto | LIVE 2,7 ms: pause | STUDIO: pause | STUDIO: PESQ |
|---|---|---|---|---|---|
| 7,8 minuti (misurato) | 1.380 | 0,60 | −15 dB | −20 dB | 2,70 |
| 60 minuti | 10.200 | 0,47 | −25 | −30 | 2,8 |
| **90 minuti** | **15.400** | **0,45** | **−26** | **−32** | **2,8-2,85** |
| 180 minuti | 30.900 | 0,42 | −29 | −35 | 2,85-2,9 |

Con il gate classico dietro la rete, in STUDIO altri 6-8 dB nelle pause. **90 minuti** sono il punto consigliato: il raddoppio successivo vale circa 3 dB.

### L'addestramento ufficiale: 90 minuti (27 dicembre 2026, 12:56-14:26)

Ordinato dal proprietario. `python -m zgml.train --name gate --minutes 90 --no-volume --no-early --turn 0.0043 --rate 0.00043 --lean 2`: 15.400 passi, nessuna interruzione, 10 passi scartati, 230.045 pesi.

| Minuto | 4 | 8 | 16 | 29 | 45 | 62 | **74** | 78 | 82 | 87 |
|---|---|---|---|---|---|---|---|---|---|---|
| Voto (più basso è meglio) | 0,779 | 0,672 | 0,554 | 0,510 | 0,478 | 0,442 | **0,431** | 0,432 | 0,437 | 0,439 |

La stima era 0,45. **L'ultimo sesto, con scene da 32 s, non ha reso nulla**: il voto migliore è quello del minuto 74, appena prima, e nessuna media dei pesi finali lo batte (0,436). È la rete di quel momento che si
usa. L'esame con 44 scene di seguito non mostra derive: le scene lunghe si possono accorciare, la prossima volta.

**L'esame, tutte le 124 scene** (motore C++ del plug-in, 48 kHz; media delle 112 con rumore; persone, rumori e stanze mai sentiti in addestramento):

| | Pause | Sotto la voce | Voce tagliata | Frasi perse | Inizi | PESQ |
|---|---|---|---|---|---|---|
| LIVE, 0 ms | −25,6 dB | −8,7 dB | 2,9 % | 1,9 % | −4,9 dB | 2,72 |
| LIVE, 2,7 ms | −27,9 | −9,8 | 2,8 | 1,7 | −4,7 | 2,81 |
| STUDIO, 43 ms | −32,4 | −12,9 | **1,8** | 1,9 | −3,8 | **3,18** |
| STUDIO, e dietro il gate del preset per rumore di fondo | **−39,8** | −12,9 | 1,8 | 2,8 | −4,7 | 3,14 |

Le 44 scene delle prove, per il confronto con le reti brevi:

| | Pause | Sotto la voce | Voce tagliata | Inizi | PESQ |
|---|---|---|---|---|---|
| gate senza rete, preset per rumore di fondo | −8,0 dB | −0,7 dB | 2,6 % | −2,7 dB | 2,24 |
| LIVE 2,7 ms: 7,8 minuti, stesse scene di addestramento | −15,2 | −5,7 | 2,8 | −3,7 | 2,55 |
| LIVE 2,7 ms: **ufficiale** | −28,3 | −9,7 | 3,3 | −4,1 | 2,75 |
| LIVE 2,7 ms: ufficiale, e dietro il gate | −31,5 | −9,7 | 3,3 | −4,9 | 2,71 |
| STUDIO: 7,8 minuti | −20,5 | −8,3 | 3,7 | −5,4 | 2,70 |
| STUDIO: **ufficiale** | −32,0 | −12,6 | 2,0 | −3,8 | 3,08 |
| STUDIO: ufficiale, e dietro il gate | **−39,3** | −12,6 | 2,0 | −4,6 | 3,05 |

Le stime per 90 minuti erano: LIVE −26 dB nelle pause, STUDIO −32 e −39 col gate, taglio 3-5 %, PESQ 2,8-2,85. Pause come previsto, taglio e PESQ migliori.

Per tipo di voce, STUDIO (voce tagliata / PESQ): parlato 1,0 % / 3,32; piano dopo forte 0,5 / 3,86; sussurri veri 4,1 / 3,33; voce piano 1,7 / 2,53; fortissima 0,7 / 3,42; canto 1,5 / 2,97; **grida e risate 6,7 / 2,73**.

`Sensitivity`, sulle 44 scene (pause / sotto la voce / voce tagliata / PESQ):

| | +3 dB | 0 | −3 dB | −6 dB |
|---|---|---|---|---|
| LIVE 2,7 ms | – | −28,3 / −9,7 / 3,3 / 2,75 | −32,4 / −12,1 / 5,2 / 2,78 | −36,3 / −14,7 / 8,0 / 2,76 |
| STUDIO | −29,6 / −10,4 / 1,2 / 2,98 | −32,0 / −12,6 / 2,0 / 3,08 | −34,4 / −14,8 / 3,2 / **3,14** | −36,8 / −17,2 / 4,8 / 3,15 |

Per avere le pause più pulite conviene accendere il gate dietro, non spingere la rete: 7 dB senza toccare la voce, contro 5 dB al prezzo di 2,8 punti di voce.

Robustezza: 30 dB più piano, stessi risultati (STUDIO, pause −32,1, PESQ 3,07); a 44,1 kHz pure (LIVE, −27,6, 2,75); 44 scene di seguito, nessuna deriva (STUDIO, −34,4, 3,06). Motore C++ contro Python con questi pesi:
suono entro 1,5·10⁻⁵, sotto −96 dBFS.

**Le sonde.** I buchi del 24 dicembre: bip a 1 kHz da −2 a −25/−32 dB (LIVE/STUDIO), telefono da −1 a −22/−27, melodia da −8 a −22/−23, fischio a 640 Hz da 0 a −18, sirena da 0 a −7; sussurri veri tagliati, rumore a
21 dB, dal 15/8 al 7/2 %.

**Un falso allarme e un punto debole vero.** Le note tenute *calcolate* a 520 e 880 Hz, la «u» e la bocca chiusa perdono ora da 11 a 61 dB: la rete le crede macchine. Lo stesso su voci vere (quattro cantanti di VocalSet
mai sentiti) non succede: 80 note tenute perdono 0,0 dB, la peggiore 0,5 con rumore. Due errori di misura avevano fatto sembrare grave anche la bocca chiusa: un filtro più cupo di qualunque voce (−80 dB
a 3-6 kHz; una «m» vera, misurata su parlato e canzoni, sta a −35/−42) e il rimbombo a 12-26 Hz delle registrazioni, che la rete toglie giustamente e che il conto prendeva per voce persa. `probe.py` ora
prova anche cantanti veri, senza rimbombo:

| Cantanti mai sentiti, senza rumore | LIVE 2,7 ms: perdita, mezzi secondi oltre 3 / 10 dB | STUDIO |
|---|---|---|
| come sono | −0,02 dB, 2 / 0 % | −0,01 dB, 0 / 0 % |
| bocca chiusa come in una «m» | −0,05, 3 / 0 | −0,04, 1 / 0 |
| più cupa | −0,1, 4 / 0 | −0,1, 2 / 0 |
| più cupa di qualunque «m» | −0,9, 12 / 5 | −1,0, 10 / 6 |
| donne, un'ottava sopra | −0,1, 2 / 0 | −0,1, 0 / 0 |
| **donne, un'ottava e mezza sopra** | −0,9, **26 / 7** | −0,6, **16 / 2** |
| **e quasi una sola armonica** | −1,4, **39 / 10** | −0,8, **24 / 5** |

Il punto debole è quindi la voce altissima e quasi pura: urli, registro di fischio. Nell'esame una scena su 124, senza alcun rumore, contiene un urlo fra 1,4 e 1,7 kHz che sparisce per un secondo e mezzo. Anche le grida
nel rumore sono tagliate più che dalla rete breve (rumore a 21 dB: LIVE 14 contro 9 %, STUDIO 9 contro 6 %). Causa: `beeps` insegna toni puri da 300 Hz a 7,5 kHz e sirene, e fra le voci dell'addestramento quasi nessuna
sale così in alto; più la rete è sicura, più decide per la macchina. Rimedio possibile: voci vere alzate di un'ottava e mezza fra le scene, e una rifinitura breve da questa rete. Non fatta: serve un nuovo ordine.

Manca il giudizio che conta: l'ascolto.

## 2026-12-27 — v0.4.0

**L'ascolto.** Il proprietario ha ascoltato la rete dell'addestramento ufficiale (nove scene, cinque versioni ciascuna, compresi i due punti deboli): «Suona bene». Decisioni sue: nessuna
rifinitura per la 0.4.0 (il limite sulle voci altissime si dichiara), una categoria di preset che accendono la rete da soli, pubblicazione diretta se test e misure reggono.

**I preset che accendono la rete.** Finora nessun preset poteva toccare modalità e latenza. Tre cose sono emerse facendolo:
- Se un preset accende la rete e il successivo non ne sa nulla, chi sfoglia la lista si ritrova la rete davanti a preset mai pensati per lei. Ora lo stato di prima viene ricordato nella sessione e rimesso
  dal primo preset che non porta la rete; se qualcuno ha mosso l'interruttore a mano, decide lui.
- «Zero latency» non era vero: con la rete a 0 ms e tutti i moduli spenti restavano 168 campioni, perché in modalità Standard la latenza del limiter è riservata anche a modulo spento (apposta: accenderlo non
  deve spostare nulla). I preset per il monitoraggio scelgono quindi anche la modalità di latenza Zero: 0, 64 e 128 campioni in tutto.
- Il segnale di prova dei test era un ronzio a 150 Hz: la rete lo toglie, e ha ragione. I preset neurali si provano ora con una voce calcolata (altezza che cade e trema, formanti che si muovono), che la rete
  incorporata deve lasciare entro 1 dB mentre chiude le pause quasi di tutto il Range.

**I dodici preset sull'esame**, così come sono (limiter spento), 18 scene di tutti i tipi con rumore da 3 a 35 dB:

| Preset | Pause, dB | Sotto la voce, dB | Voce tagliata, % | Inizi, dB | PESQ |
|---|---|---|---|---|---|
| Neural Audiobook | −16,5 | −10,1 | 2,0 | −2,6 | 2,91 |
| Neural Noisy Location | −38,4 | −13,9 | 4,6 | −3,7 | 3,16 |
| Neural Pauses Only | −20,7 | −0,8 | 0,4 | −2,4 | 2,35 |
| Neural Podcast | −28,8 | −12,1 | 2,4 | −3,7 | 3,08 |
| Neural Room Tone Dialogue | −8,8 | −6,5 | 1,0 | −1,5 | 2,66 |
| Neural Screams and High Notes | −7,3 | −3,3 | 0,3 | −0,9 | 2,47 |
| Neural Stage Vocal | −18,3 | −8,8 | 3,1 | −3,9 | 2,71 |
| Neural Streaming Voice | −29,7 | −10,1 | 3,1 | −4,2 | 2,83 |
| Neural Studio Vocal | −19,3 | −10,5 | 1,4 | −2,7 | 2,96 |
| Neural Vocal Tracking | −13,8 | −6,2 | 1,4 | −2,7 | 2,59 |
| Neural Whisper and ASMR | −16,0 | −8,2 | 0,9 | −2,1 | 2,80 |
| Neural Zero Latency | −11,6 | −4,8 | 1,4 | −2,6 | 2,51 |

Il taglio più alto è sempre nei sussurri e nelle grida; nel parlato e nel canto sta fra 0 e 2,5 %. Sull'urlo che la rete cancella, *Neural Screams and High Notes* perde al massimo 9,1 dB (mediana 1,6), *Neural Studio
Vocal* 23,5.

**Range.** Le cifre dell'esame valgono a 60 dB. Al valore di serie, 18 dB, sulle 124 scene: LIVE 2,7 ms −14,2 dB nelle pause, 2,3 % di voce tagliata, PESQ 2,70; STUDIO −15,6, 1,5 %, 2,92.

**Verifiche.** 86 test su 86 (71 del DSP, 12 del plug-in e dei preset, 3 con il VST3 vero in un host). Rete spenta: 168 render su 168 a 48 kHz uguali alla v0.3.0, bit per bit; a 44,1 e 96 kHz il confronto
non è stato rifatto su questa build (l'ultimo, 504 su 504 alle tre frequenze, è del 23 dicembre).
