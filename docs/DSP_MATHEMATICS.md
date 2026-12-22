# ZYGOTE GATE — Matematica del DSP (ZSCA)

Specifica matematica di ogni elaborazione (versione 0.2). I riferimenti al codice indicano dove la formula è
implementata; i valori numerici marcati "misurato" provengono da `Analysis/Reports/V020_REPORT.md` (v0.2) o, se
indicato, da `Analysis/Reports/M12_REPORT.md` (v0.1).

## 0. Convenzioni

- Frequenza di campionamento `fs`; stato dei filtri e dei detector in doppia precisione, buffer audio float.
- Livelli in dB: potenza `L = 10 log10(max(e, 1e-12))`, ampiezza `L = 20 log10(max(|a|, 1e-6))` (minimo −120 dB).
- **Scala AES17** per tutti i detector: un seno a fondo scala legge 0 dBFS sia in peak sia in RMS
  (`RMS = 10 log10(2 x²)`). Le soglie significano quindi la stessa cosa in Peak, RMS e Hybrid per toni stazionari.
- Guadagni in dB: `g ≤ 0` è attenuazione; la riduzione del limiter è indicata come `GR ≥ 0`.
- Filtro a un polo: `a = exp(−1/(τ fs))`, `y[n] = u[n] + a (y[n−1] − u[n])` (63 % dopo τ, 10-90 % in τ ln 9).
- Mappa di confidenza `S(x; lo, hi)`: 0 sotto `lo`, 1 sopra `hi`, `t²(3 − 2t)` in mezzo (C¹, monotona).
- Codice: `Source/DSP/Core/MathUtils.h`, `OnePole.h`.

## 1. Topologia e latenza

```
input -> guadagno d'ingresso -> [M/S] -> sidechain (interna o esterna; HPF, LPF, key EQ a campana)
      -> A analisi -> B memoria di stato -> C gate (o duck), D expander (dB) -> F coordinamento -> g_D
audio -> x g_pre -> ritardo di lookahead L_g -> x 10^(g_D/20) -> [M/S -> L/R] -> E limiter -> x g_post
      -> [pad della latenza fissa] -> listen / delta / bypass (con loudness match) -> G verifica e loudness
```

Ordine fisso e documentato: gate/expander prima del limiter (i loro detector vedono il livello della sorgente,
non quello già limitato; il limiter è l'ultimo stadio che può garantire il ceiling).

**Uscita sicura** (`outputSafe`, default attivo): il guadagno d'uscita `g_out` è diviso in `g_pre = max(1, g_out)`,
applicato prima del limiter (dentro la sua garanzia), e `g_post = min(1, g_out / g_pre[n − L])`, dove
`g_pre[n − L]` è il guadagno ricevuto dal campione che esce ora (storia di `g_pre` ritardata della latenza di
elaborazione). Senza limitazione l'uscita resta esattamente `x · g_out`; con limitazione il ceiling regge anche con
`Output > 0 dB` (misurato: +6 dB di output su rumore forte, picco −1.000 dBFS contro +5 dBFS senza uscita sicura).
Un aumento del guadagno sopra 0 dB arriva quindi in uscita al più con `L` campioni di ritardo.

### 1.1 Topologie di latenza (`LatencyMode`, sezione 9 del codice di `ZscaProcessor`)
- **Standard**: `L = L_g + L_lim`, `L_g = round(lookahead · fs)` (0-10 ms),
  `L_lim = K_os,up + K_os,down + K_tp + W + K_v + W_v` (sezione 7.8); costante finché lookahead e oversampling
  non cambiano, indipendente dai commutatori di moduli, true peak e soft clip.
- **Compact** (solo sample peak): il limiter condivide il ritardo del gate. Riceve il segnale *prima* dei
  guadagni downward (ognuno ≤ 0 dB, quindi la sua richiesta è un limite superiore di quella reale) e il ritardo
  comune è `D = max(L_g, W + K_os)`; il guadagno del gate è ritardato di `D − L_g`, quello del limiter allineato di
  `D − K_os − W`. Un eventuale boost dell'expander upward è applicato prima del ritardo (senza lookahead), così la
  richiesta resta un limite superiore; in M/S il link del limiter è forzato a 1 (vedi sezione 9). `L = D`
  (misurato: 72 campioni invece di 255 a 48 kHz con 1.5 ms + 1.5 ms).
- **Compact TP** (v0.3): la stessa topologia con detection true peak: `D = max(L_g, W + K_os + K_tp)`; la verifica
  true peak (sezione 7.6) gira sul segnale finale, *dopo* i guadagni downward (le loro rampe veloci possono creare
  picchi inter-campione propri), e aggiunge `K_v + W_v`: `L = D + K_v + W_v`. Misurato a 48 kHz, preset Podcast:
  144 campioni (3.0 ms) contro 216 di Standard; true peak sui segnali di stress come Standard. È una quarta scelta
  in coda all'elenco, così gli indici salvati delle altre modalità non cambiano.
- **Zero**: nessun lookahead (`L_g = 0`, `W = 0`), sample peak, 1×: `L = 0`; il limiter con `W = 0` applica a
  ogni campione la propria richiesta (nessuno sforamento, attacco istantaneo).
- **Latenza fissa** (`fixedLatency`): la latenza riportata è sempre la massima possibile
  `L_max = ceil(10 ms · fs) + L_lim(10 ms, 8×)`; la differenza `L_max − L` è un ritardo puro in uscita, così
  l'host non deve mai riallineare la sessione.
Un cambio di latenza è applicato in fondo a una dissolvenza di 5 ms (uscita → 0, riconfigurazione, uscita → 1).

## 3. Baseline di riferimento (`Source/DSP/Baselines/Baselines.h`)

- Gate: detector peak (attacco istantaneo, rilascio 10 ms) o RMS; aperto se `L > T`, resta aperto (hold
  riarmato) finché `L ≥ T − H`, chiude dopo `hold` sotto `T − H`; guadagno lineare a un polo verso 1 (attack) o
  verso `10^(−R/20)` (release).
- Expander: RMS 10 ms, curva della sezione 6.1, smoothing in dB a rami (attack = recupero).
- Limiter semplice: `GR = max(0, L_pk − C)` filtrata con attack 0.1 ms e release a un polo (sfora per costruzione).
- Limiter lookahead: audio ritardato di W, `GR` tenuta sul massimo di W campioni, attacco a un polo `τ = W/3`
  (raggiunge circa il 95 % della richiesta in tempo: sfora di qualche decimo di dB, misurato +0.36 dB).

## 4. A — Signal Analysis Engine (`Source/DSP/SignalAnalysis/SignalAnalysis.h`)

Per canale, sul segnale di detection `s` (sidechain filtrata):
- peak veloce `e_f = max(|s|, a_f e_f)` (rilascio τ_f, decisioni di apertura);
- peak lento `e_s = max(|s|, a_s e_s)` (τ_s ≥ τ_f; chiusura in Hybrid: attraversa le valli delle forme d'onda
  a bassa frequenza e del tremolo, quindi niente chattering);
- RMS `e_r = 2 s² + a_r (e_r − 2 s²)`.
Modalità detector: Peak (`L_open = L_close = L_f`), RMS (`= L_r`), Hybrid (`L_open = L_f`, `L_close = L_s`).

Caratteristiche condivise (sul massimo di potenza tra i canali e sulla media per le bande):
- `L_st`: potenza media 20 ms; `onset = L(2 ms) − L(30 ms)`;
- pendenza `D = (L_st[n] − L_st[n − 20 ms]) / 0.02 s` filtrata 10 ms (dB/s);
- modulazione `μ = media_250ms |L_st − L_100ms|` (dB): alta con la modulazione sillabica (2-8 Hz), quasi nulla col
  rumore stazionario, breve picco a un gradino di livello (sostituisce la deviazione standard, che rispondeva ai
  gradini per secondi: bug trovato in M4);
- bande `L_LF` (LP 250 Hz), `L_MID` (BP 1 kHz, Q 0.5), `L_HF` (HP 4 kHz), media 20 ms;
- `hfOnset = L_HF(2 ms) − L_HF(30 ms)`; inclinazione `tilt = L_HF − L_MID` (voce sonora −20...−35 dB, respiri
  −12...−3 dB, fricative ≥ 0 dB). Bande, `hfOnset` e `tilt` sono convertiti in dB ogni 8 campioni (le potenze sono
  filtrate a ogni campione); l'onset usa un solo logaritmo del rapporto `10 log10(e_2ms / e_30ms)`.
Costo: 3 SVF e circa 12 filtri a un polo per campione, nessuna FFT.

### 4.3 Segnali di respiro e consonante (`ZscaProcessor::process`)
- respiro `b = S(L_st − F; 4, 9) · S(tilt; −20, −10)`: contenuto con spettro da rumore (non sonoro) chiaramente
  sopra il floor sulla scala RMS. Sostituisce `S(L_close − F; 6, 12)` di v0.1, che dava sollievo anche ai picchi
  del rumore nelle pause e ai suoni sonori deboli (misurato: pause 0.45 dB più profonde con breath 60 %, respiri
  preservati come prima: −2.11 dB contro −2.10 dB);
- consonante `c = S(hfOnset; 3, 9) · S(L_HF − F_HF; 10, 18)` con `F_HF` floor della banda alta: inizio di energia
  acuta (fricative, burst delle occlusive) sopra il proprio floor.

### 4.4 Armonicità (`SharedAnalysis`)
Sul segnale della banda media, decimato a circa 6 kHz con media a blocchi (`D = round(fs / 6000)`), ogni 10 ms:
`h = max_τ r(τ) / sqrt(e_0 e_τ)` per `τ` tra i periodi di 800 e 80 Hz, finestra 25 ms (multiplo di 8 per il
prodotto scalare SIMD), energia della finestra ritardata aggiornata in modo scorrevole; `h` filtrata 50 ms.
Misurato: rumore ≤ 0.27, accordi ≥ 0.5, voci e strumenti solisti 0.8-0.99. Serve al floor tracker (sezione 6.2).
**Voicing** `v_s` (v0.3): la stessa autocorrelazione grezza filtrata 15 ms invece di 50 ms (nessun calcolo in più):
segue la sonorità delle sillabe (sezione 4.5).

### 4.5 Voice Focus (`ZscaProcessor::process`, `GateEngine`)
Con `V ∈ [0, 1]` (parametro Voice Focus; `V = 0` è il gate a livello della v0.2, bit-identico):
- periodicità delle pause `h_p`: media mobile (τ = 1 s) di `v_s` mentre il floor tracker non vede attività (rumore,
  ronzio, ventole hanno la loro periodicità);
- evidenza di voce `e = S(v_s − h_p; 0.15, 0.35) · S(L_MID − F_MID; 0, 6)`: periodico più delle pause **e** energia
  nella banda della voce sopra il suo floor;
- contesto `x = max(e, a x)` (τ = 300 ms): sonorità recente;
- soglia `T_o' = T_o − V R_v e + V U_v (1 − x)`, `R_v = 12 dB`, `U_v = 18 dB`: le sillabe sonore sotto soglia aprono
  il gate, i rumori lontani dalla voce (click, colpi, fruscii) devono essere fino a 18 dB più forti; la regola della
  coda e le regole delle consonanti (5.3) richiedono `x ≥ 0.25 V`.
Taratura su metà dei parlanti PTDB-TUG, valutazione sull'altra metà (`run_voice_gate.py`, rumore rosa a −60 dBFS
con eventi nelle pause, misura shadow). Valutazione, preset Podcast Complete con `V = 1`: eventi da −0.40 a
−5.10 dB, rumore nelle pause da −4.27 a −9.54 dB, commutazioni da 0.72 a 0.35/s; voce sonora invariata, voce debole
da −0.04 a −0.10 dB, consonanti a inizio frase da −0.07 a −0.33 dB; code riverberanti sintetiche meglio preservate
(da −1.28 a −0.95 dB). Con `V = 0.5` le consonanti non cambiano (−0.08 dB) e gli eventi scendono a −2.18 dB.
Varianti scartate in taratura (misurate): esenzione delle consonanti dal rialzo (i click e i fruscii sono inizi di
energia acuta come le fricative: eventi solo −3.8 dB), esenzione delle fricative sostenute (eventi −2.6 dB).
Limite: il parlato sussurrato non ha sonorità e con `V` alto viene trattato come rumore.

## 5. C — Gate e Vocal Tail Preservation (`Source/DSP/Gate/GateEngine.h`)

### 5.1 Soglie, stati, rampe
`T_o` soglia di apertura, `T_c = T_o − H`. Stati: CLOSED → OPENING → OPEN → HOLD → (TAIL) → CLOSING → CLOSED.
- Apertura a **curva S**: con `p` che cresce linearmente in `A·(1 − g_start)/(1 − g_floor)` secondi,
  `g = g_start + (1 − g_start) S(p; 0, 1)` in ampiezza lineare. Continuità di valore e pendenza agli estremi:
  meno splatter di una rampa lineare o a un polo della stessa durata (misurato: −102 dB contro −83 dB di energia
  sopra 8 kHz a 1 ms; pari a 0.2 ms).
- Chiusura lineare in dB: `g ← max(−R_closed, g − R/(Rel · fs))`: il release è il tempo per percorrere tutto il
  range, indipendente dal punto di partenza (decadimento esponenziale in ampiezza, come un decay naturale).
- Il lookahead `L_g` anticipa apertura e chiusura; l'hold effettivo include `L_g`, così la chiusura avviene nello
  stesso istante audio che senza lookahead.

### 5.2 Profondità effettiva
- Floor target `F_t` (opzionale): `R_eff = min(R, max(0, F − F_t))`: il rumore viene attenuato solo fino al
  livello `F_t` (letto della stima del floor `F`), e per nulla se è già sotto.
- Respiri (`B ∈ [0,1]`): negli stati chiusi `R_closed = R_eff (1 − B · b)`, filtrato 20 ms, con `b` segnale di
  respiro (sezione 4.3).
- **Soglia adattiva**: `T_o = clamp(F + offset, −90, −6)`, aggiornata a ogni campione con la stima del floor
  (misurato: rumore a −50 dBFS, offset 18 dB: rumore −30 dB con 0 transizioni/s, voce 0 dB).
- **Duck**: `g_duck = −R − g_gate` (`g_gate ∈ [−R, 0]`): attenuazione di `R` mentre la key (di solito il sidechain
  esterno) è sopra soglia; floor target e sollievo dei respiri sono disattivati.

### 5.3 Vocal Tail Preservation (`P ∈ [0,1]`; con `P = 0` è un gate classico)
- **Regola della coda**: in HOLD/TAIL il gate resta aperto finché `L_close > T_tail` **e** il livello sta ancora
  decadendo in modo coerente (`D < −D_min`) oppure una banda è ≥ 12 dB sopra il proprio floor:
  `T_tail = T_c − P · max(0, T_c − (F + m_t))`. Un plateau (rumore, room tone) termina la coda: una `T_tail` bassa
  non tiene mai aperto il gate sul rumore. Durata massima `tailMax` per modo.
- **Hold adattivo**: `hold_eff = hold + L_g + P · k_g · g_med`, con `g_med` mediana (passi di 5 ms, 20-250 ms) dei
  gap tra parole (< 0.35 s) misurati su questo segnale: i gap tipici di questo parlatore vengono colmati.
- **Finestra di riapertura**: per `w = reopenWindow (0.5 + P)` dopo l'inizio della chiusura la soglia di apertura è
  `T_ro = max(T_o − P · d_ro, F + m_t + 3)`: le consonanti finali deboli riaprono il gate.
- **Consonanti** (`P > 0`): con `c > 0.5` (sezione 4.3) l'hold viene rinnovato in HOLD, la coda torna in HOLD in
  TAIL, e dentro la finestra di riapertura il gate si riapre anche se il livello resta sotto `T_ro`
  (misurato: burst debole 150 ms dopo una vocale con impostazioni veloci: −0.32 dB contro −14.73 dB senza).
  Con Voice Focus la regola della coda e queste regole richiedono sonorità recente (sezione 4.5).
- **Chattering**: le riaperture meno di 100 ms dopo l'inizio di una chiusura sono contate con un integratore a
  perdita (τ = 1 s), che legge eventi al secondo; ≥ 3 significa che il gate sbatte vicino alla soglia (spia
  CHATTER nell'interfaccia).
Nessuna fonte pubblicata descrive un gate che segue il decadimento coerente (ricerca M1): la regola è originale ed
è validata dalle misure (test `Vocal Tail Preservation keeps a coherent decay`, corpus M12).

## 6. D — Expander e Dynamic Floor Management

### 6.1 Curva (`Source/DSP/Expander/ExpanderEngine.h`)
Espansione downward: sotto `T` ogni dB in meno in ingresso dà `R` dB in meno in uscita.
```
g(x) = 0                                  x ≥ T + K/2
g(x) = −(R − 1)(T + K/2 − x)² / (2K)      |x − T| < K/2
g(x) = −(R − 1)(T − x)                    x ≤ T − K/2
g    = max(g, −range)
```
Valore e pendenza continui ai bordi del knee (verifica: errore massimo misurato 0.11 dB su 2:1 e 4:1/K 12).
Caratteri: Custom (R, K impostati), Gentle 1.5:1 K 12, Moderate 2.5:1 K 8, Aggressive 5:1 K 4, Adaptive:
`T = F + offset`, `R = clamp(1 + range/max(offset, 3), 1.2, 8)`, `K = 6`: il floor stesso viene attenuato di
tutto il range. Smoothing in dB: attack = recupero (livello in salita), release = attenuazione.
Release adattivo: `τ_R,eff = τ_R (1 + (k_max − 1) · a · c_tail)` (coda coerente → release più lento).

**Upward** (curva separata): sopra `T` ogni dB in più in ingresso dà `R` dB in più in uscita, knee speculare,
boost limitato a `min(range, 12 dB)`:
```
g(x) = 0                                  x ≤ T − K/2
g(x) = (R − 1)(x − T + K/2)² / (2K)       |x − T| < K/2
g(x) = (R − 1)(x − T)                     x ≥ T + K/2
```
Caratteri: Custom (R limitato a 1-4), Gentle 1.2:1 K 12, Moderate 1.5:1 K 8, Aggressive 2:1 K 4, Adaptive
(`T` = livello di programma appreso, 1.5:1, K 6). Il boost si somma al guadagno del gate (coordinamento: sezione 8).

**Multibanda: misurato e non adottato.** Un expander a 3 bande (crossover realizzabili a bassa latenza) toglie solo
0.05-0.2 dB di rumore in più durante il parlato reale (PTDB-TUG con rumore aggiunto, misura shadow) e attenua meno
il rumore rosa nelle pause; anche bande ideali non causali danno al massimo 1.3-3.4 dB. Non vale il costo di fase,
latenza e CPU (`Analysis/Python/research/multiband_expander_study.py`).

### 6.2 Dynamic Floor Management (`Source/DSP/SignalMemory/SignalMemory.h`)
1. Minimo a finestra: `L_st` decimato a blocchi di 10 ms (minimo del blocco), minimo mobile su `W` s (3 s di
   default, 2.5-5 per modo); in acquisizione (primo secondo) finestra di 0.4 s e velocità ×10; i primi 50 ms (avvio
   del filtro da silenzio) sono esclusi.
2. Correzione del bias (minimum statistics): il minimo di un livello fluttuante legge basso di circa `k σ`, con
   `σ` deviazione standard di `L_st` nelle pause (≥ 300 ms dentro una pausa): `bias = clamp(2.5 σ, 0.5, 4) dB`.
   Misurato: errore medio da −2.3 dB (bias fisso) a +0.06 dB su rumore rosa.
3. Inseguimento a velocità limitata: `F ← F + clamp(target − F, −ρ_down dt, ρ_up dt (1 − ε))`, con evidenza di
   attività `ε = max(ε_mod, ε_ton)`:
   - `ε_mod = S(L_st − F; 6, 12) · S(μ; 1, 2.5)` (parlato, musica ritmica);
   - `ε_ton = S(L_st − F; 6, 12) · S(h; 0.35, 0.5) · (1 − S(T_stat; 1.5, 3 s))`, con `h` armonicità (sezione 4.4) e
     `T_stat` il tempo per cui la deviazione standard su 2 s del livello medio a blocchi di 10 ms è rimasta sotto
     1 dB (isteresi 1 / 1.5 dB).
   Il canto sostenuto e la musica legata (poca modulazione sillabica, chiaramente tonali, che cambiano) congelano la
   salita; una nuova sorgente di rumore stazionario viene acquisita (misurato: gradino di +15 dB seguito in 7.5 s,
   invariato), e così un ronzio o un buzz stazionario dopo qualche secondo (misurato: 6.9 s).
   Problema trovato nello stress test di v0.2 (canto continuo VocalSet e musica continua con rumore a −60 dBFS):
   con la sola `ε_mod` il floor saliva in media di 11 / 27 dB sopra il vero e i passaggi piano venivano attenuati
   fino a 9 dB; con `ε_ton` il floor non viene più sovrastimato e il guadagno sul programma è 0.0 dB.
4. Tetto: `F ≤ A − D_A`, con `A` mediana del livello di programma, appresa dopo ≥ 1 s di attività modulata oppure
   ≥ 3 s di attività tonale che cambia (`T_stat < 0.5 s`; il gradino d'inizio di un ronzio tiene alta la
   deviazione per 2 s e non deve insegnarlo come programma), accumulatori con costante di 5 s, dimenticata dopo 10 s
   senza programma.
5. Confidenza `c = S(frazione di tempo vicino al floor su ~3 s; 0.03, 0.15) · S(A − F; 8, 20)`.
6. Modi: Auto, Hold (congelato), Manual (valore utente). Floor di banda: stesso minimo a finestra per banda.

Attività: on se `L_st > F + 9 dB` (e > −80 dBFS), off dopo 200 ms sotto `F + 6 dB` (hangover tipo ITU-T P.56).

## 7. E — Limiter (`Source/DSP/Limiter/LimiterEngine.h/.cpp`)

### 7.1 Computer di guadagno
Con `T_eff = min(T, C)`: hard (`T_eff = C`) `GR = max(0, L − C)`; soft `y = T + (C − T) tanh((L − T)/(C − T))`
per `L > T`, `GR = L − y` (sempre `> L − C`). A ogni richiesta positiva si somma una guardia di 1e-6 dB (copre gli
arrotondamenti di log/exp e delle somme mobili: bug trovato a 96/192 kHz).

### 7.2 Detection e band guard
Sample peak `|x[j]|`, oppure in modalità true peak `p_j = max(|x[j]|, TP[j−1], TP[j])`, dove `TP[j]` è il picco
inter-campione dell'intervallo `[j, j+1)` stimato con interpolazione `max(4, M)`× (cascata halfband, sezione 7.9;
bordi di banda 0.465 / 0.535 fs, 80 dB) seguita da raffinamento parabolico di ogni estremo locale (vertice della
parabola per l'estremo e i suoi vicini). Errore < 0.05 dB su seni 1-20.4 kHz (test).

**Band guard** (`tpGuard`, solo in true peak): il contenuto tra 0.475 fs e Nyquist non può essere interpolato con
precisione da nessun filtro corto (il ricostruttore dovrebbe separarlo dalle sue immagini a fs − f), quindi davanti
alla detection c'è un passa-basso Chebyshev II di ordine 14 (banda di arresto da 0.475 fs, −80 dB), progettato a run
time dal prototipo analogico (`ε = 1/sqrt(10^(A/10) − 1)`, `μ = asinh(1/ε)/N`, poli `1/q_k`, zeri `j/cos θ_k`,
pre-warping del bordo di arresto, trasformazione bilineare, sezioni normalizzate a guadagno DC 1). Banda passante
−0.01 dB a 0.4636 fs (20.4 kHz a 44.1 kHz), ritardo di gruppo a bassa frequenza 0.27 campioni; inserimento e
rimozione con dissolvenza di 10 ms. Misurato sui segnali di stress (riferimento FFT 32×): caso peggiore −0.968 dBTP
a 4× e −0.998 dBTP a 8× con ceiling −1 (senza guardia −0.385 dBTP); simulazione su rumore bianco: errore dello
stimatore da 0.99 a 0.03 dB.

**Banda della catena true peak per frequenza di campionamento** (v0.3, `LimiterEngine::tpBandFor`). La guardia passa
20.45 kHz (−0.011 dB) a ogni frequenza. A 44.1 kHz e sotto resta il progetto v0.2 (ordine 14, arresto a 0.475 fs:
uscita bit-identica alla v0.2 su tutti i preset). Sopra, l'arresto è la frequenza più bassa ≥ 20.95 kHz che un
progetto di ordine pari ≤ 16 raggiunge con un ritardo di gruppo a bassa frequenza ≤ 12.5 µs (passi di 25 Hz; ordine
dalla formula di Chebyshev II con pre-warping); gli interpolatori di detection e verifica hanno il bordo di banda
passante a quell'arresto (invece di 0.465 fs) e l'oversampler a 20.45 kHz: transizioni più larghe, filtri più corti.
A 48 kHz: arresto 21.35 kHz, ordine 16, 12.3 µs, `K_tp` da 39 a 26, `K_v` da 36 a 23. Il vincolo sul ritardo nasce
da una misura: senza, a 96 kHz il progetto più ripido ritardava le basse di 3 campioni (33 µs) con 10 campioni di
dispersione nella banda audio (somme in parallelo e delta listen peggiori della v0.2). Misurato: true peak peggiore
uguale o migliore a ogni frequenza sui segnali di stress (96 kHz 4×: da −0.968 a −0.991 dBTP; rumore denso limitato di
9 dB a 48 kHz 4×: da −0.992 a −0.993), latenza del limiter a 48 kHz 4× da 247 a 190 campioni, a 96 kHz da 319 a 205.
Arresti per frequenza: 21.35 kHz a 48 kHz (ordine 16), 36.65 kHz a 88.2 kHz e 39.2 kHz a 96 kHz (ordine 8), 64.25 kHz
a 176.4 kHz e 67.92 kHz a 192 kHz (ordine 6).

**Guardia spenta sopra 44.1 kHz: interpolatori a banda intera.** Senza guardia niente toglie il contenuto sopra la banda
audio, e gli interpolatori progettati per quella banda lo leggono male: nella prima build v0.3 il rumore brillante a
96 kHz senza guardia arrivava a −0.088 dBTP contro −0.543 della v0.2 (48 kHz: −0.240 contro −0.385). Per questo il
limiter tiene pronto anche il set a banda intera della v0.2 (`tp`/`verifyTp` [2..3], bordi 0.465 / 0.535 fs) e il
processore lo seleziona con la guardia spenta in Standard e Compact TP (`LatencyPlan::fullBandTp`, `Config::fullBandTp`):
precisione e latenza della v0.2 in quel caso (48 kHz Podcast 255 campioni, 96 kHz 399), mentre con la guardia accesa
restano quelle nuove. Sopra 44.1 kHz l'interruttore della guardia è quindi un cambio di latenza (dissolvenza di 5 ms,
come l'oversampling); a 44.1 kHz e sotto i due set coincidono e la guardia resta una dissolvenza di 10 ms senza cambio
di latenza. In Compact (sample peak) e Zero la catena true peak non entra nella latenza e la guardia non la cambia.
L'oversampler del soft clip resta progettato per la banda audio con la guardia in entrambi gli stati: non entra nella
stima del true peak.

### 7.3 Attacco: garanzia senza sforamento
`HoldAverage`: massimo mobile su `W+1` campioni seguito da media mobile su `W+1`. Con l'audio ritardato di `W`,
l'uscita all'istante `n` è la media di `W+1` massimi ciascuno dei quali copre `d[n − W]` (la richiesta del campione
che esce), quindi `GR_att[n] ≥ d[n − W]`. Percorso corto (`W_s = f W`) sulle richieste ritardate di `W − W_s`:
allineato allo stesso campione. Ogni combinazione convessa `α GR_s + (1 − α) GR_l` e ogni stadio successivo che può
solo aumentare `GR` mantengono la garanzia.

### 7.4 Hold di release
`GR_h = maxmobile_H(GR_att)` con `H` = 10 ms di default (5-15 ms per modo), almeno mezzo periodo del fondamentale
più basso di interesse: il guadagno non oscilla tra i picchi di una forma d'onda bassa sostenuta. Misurato con 6 dB
di riduzione: THD a 100 Hz da −38 dB a −163 dB (limite numerico), IMD SMPTE da −34 a −69 dB (baseline −40 dB).

### 7.5 Release a due stadi e Transient-Aware Limiting
`GR_f = max(GR_h, a_f GR_f[n−1])` (release esponenziale in dB); `GR_2` integra `GR_f` (30 ms) e rilascia con
`τ_R · slowFactor`; `GR = max(GR_f, A · GR_2)`, con `A` = transient awareness.
Transientness `τ_x = S(crest; 6, 12) (1 − S(durata della richiesta; 5, 20 ms))` (crest = picco veloce rispetto a
RMS 20 ms); `α = A τ_x` sceglie la finestra d'attacco corta per i picchi brevi, e `τ_f = τ_R (1 − (1 − fastFactor) A τ_x)`
accelera il release dopo di essi. Misurato su burst percussivi: energia 3 ms prima del colpo −0.10 dB con A = 1
contro −0.39 dB con A = 0 (baseline −0.54 dB).
**Stili di release** (`releaseStyle`, sostituiscono le costanti della strategia del modo): Mode (quelle del modo),
Clean (hold 15 ms, lento ×4, veloce ×0.6: poca distorsione), Smooth (20 ms, ×8, ×0.8: lento, senza pompaggio),
Punchy (6 ms, ×2.5, ×0.2: recupero rapido dopo i picchi brevi), Dense (3 ms, ×1.5, ×0.15: denso, più distorsione sui
bassi). Valori euristici scelti per intenzione d'ascolto; la garanzia del ceiling è indipendente dallo stile (test:
nessun clamp con tutti gli stili).

### 7.6 Verifica true peak
Applicare a frequenza base un guadagno che cambia rapidamente crea nuovi picchi inter-campione. Un secondo stadio
stima di nuovo il true peak del segnale limitato, `d_v = max(0, L(p_v) − C) + guardia`, e lo rimuove con il proprio
percorso `HoldAverage` (`W_v = max(16, K_v)`: la rampa di correzione copre almeno metà del nucleo di
interpolazione) e release di 20 ms. Le sue variazioni di guadagno sono piccole, quindi crea pochissimi nuovi picchi.
A true peak spento è un ritardo puro. (Provato in v0.3: `W_v = 16` a ogni frequenza lascia invariati i segnali di
stress ma su rumore denso limitato di 9 dB a 48 kHz sfora di 0.14 dB: rampe più veloci creano picchi propri.
Scartato.) In Compact TP la verifica gira dopo i guadagni downward e non riusa la stima della detection.
**Tolleranza della verifica** (v0.3): detection (cascata halfband) e verifica (polifase diretto) differiscono di
poco nella banda passante; su un segnale stazionario tenuto dalla detection esattamente al ceiling la verifica può
leggere un minimo sforamento che è solo rumore di stima. Correggerlo modulava ogni picco dei toni stazionari
(misurato: v0.2 a 48 kHz, terza armonica a −149 dB per 300 Hz; la prima build v0.3, con la banda a 48 kHz più
stretta, −122 dB a 100 Hz). Gli sforamenti apparenti sotto `5e-5` (0.0004 dB) non vengono corretti. Scansione misurata
della tolleranza (0, 5e-5, 1e-4, 2e-4, 4e-4): 5e-5 è la più piccola che toglie la modulazione (THD sotto riduzione
peggiore −151.9 dB, 100 Hz-3 kHz, 44.1/48/96 kHz) e con essa il true peak peggiore sui segnali di stress è
esattamente quello senza tolleranza (4e-4 lo peggiorava di 0.0026 dB a 8×).
Mentre il segnale limitato esce con guadagno esattamente unitario da `2 K_v + 1` campioni, è il segnale rilevato
ritardato di `K_tp + W`: la verifica riusa allora la stima della detection dello stesso intervallo (letta da una
storia ritardata di `K_v + W`) invece di interpolare di nuovo; lo stimatore della verifica è polifase diretto, che
resta caldo memorizzando solo l'ingresso e riparte all'istante. Il limite v0.1 sul rumore a banda larga (+0.71 dB a
4×, +0.51 dB a 8×) è risolto dalla band guard (sezione 7.2).

### 7.7 Soft clipper, ADAA e oversampling
L'oversampler gira solo intorno al soft clip (v0.3): con il clipper spento si usa il ritardo esatto (come in v0.2) e
i filtri si fermano dopo 50 ms; acceso a metà flusso riparte da fermo e la sua uscita è usata quando i filtri sono
pieni (`2 K_os + 16` campioni; intanto suona il ritardo esatto, identico sotto il livello di clip). Con il clipper
acceso dall'inizio il comportamento è quello della v0.2.
Prima del limiter (mai come ceiling finale): `u = |v|/c`, lineare fino a `k = 0.6`, poi
`y = u − (u − k)²/(4(1 − k))` fino a `u = 2 − k`, quindi 1 (C¹). Livello di clip `c = C · 10^((1 − s)·6/20)`.
Calcolato a `M` volte la frequenza base (cascate halfband 90 dB, sezione 7.9); con `s = 0` il percorso è un ritardo
esatto della stessa latenza.

**ADAA sul residuo** (anti-aliasing con antiderivata del primo ordine, Parker et al., DAFx 2016, applicato solo alla
distorsione): con `r(v) = f(v) − v` e la sua antiderivata `R` (pari; `0` sotto il knee,
`−(|v| − kc)³ / (12 (1 − k) c)` nel knee, `−(2/3)(1 − k)² c² + c(|v| − (2 − k)c) − (v² − ((2 − k)c)²)/2` sopra),
`y = v + (R(v) − R(v_1)) / (v − v_1)` (o `f(m) − m` con `m` medio se `|v − v_1|` è minimo). La parte lineare passa
senza filtro e senza ritardo, il residuo (tutte le armoniche) è anti-aliasato: misurato a 1× (7.3 kHz, 6 dB sopra il
livello di clip) alias da −32.7 a −57.6 dB (11.5 kHz) e da −45.5 a −67.3 dB (3.1 kHz). Limite: alle alte frequenze il
residuo è filtrato da `cos(π f / fs)` e spostato di mezzo campione, quindi un clipping pesante degli acuti risulta un
po' più morbido (la fondamentale a 7.3 kHz resta 1.7 dB più alta); il limiter dopo il clipper garantisce comunque il
ceiling. A frequenze tipiche (1.2 kHz) il contenuto armonico non cambia (< 0.1 dB).

### 7.8 Clamp di sicurezza e latenza
Clamp finale al ceiling contato (`safetyClamps`): non deve mai agire (test: zero interventi a 44.1-192 kHz, anche in
Compact e Zero).
`L_lim = K_os,up + K_os,down + K_tp + W + K_v + W_v` (v0.3, 48 kHz, lookahead 1.5 ms: 144 campioni a 1×, 190 a 4×,
193 a 8×; con il lookahead del gate di 1.5 ms la latenza totale è 216 / 262 / 265 campioni, v0.2: 255 / 319 / 322;
44.1 kHz invariata: 243 / 307 / 310; 96 kHz 335 / 349 / 352, v0.2 399 / 463 / 466).

### 7.9 Cascate halfband (`Source/DSP/Filters/Halfband.h`)
Un passa-basso halfband di lunghezza `N = 4J + 1` (sinc con finestra di Kaiser, taglio a un quarto della propria
frequenza, guadagno DC 1) ha a zero ogni coefficiente a distanza pari dal centro, tranne il centro (1/2). Per
interpolare per 2 basta un prodotto scalare di `2J` coefficienti per campione d'ingresso (l'altra uscita è
l'ingresso ritardato di `J`); per decimare per 2 un prodotto scalare di `2J` più il centro. Lo stadio `s` lavora a
`2^s` volte la frequenza base; le immagini del contenuto a `f` cadono a `2^s − f`, quindi con bordo di banda `p` la
sua transizione va da `p` a `2^s − p` (semi-larghezza `(2^s − 2p) / 2^(s+1)` della sua frequenza d'uscita): solo il
primo stadio è ripido. `J_s` è arrotondato a un multiplo di `2^s`, così ogni stadio ha latenza intera `J_s / 2^s` in
campioni base. True peak 4× a 80 dB, `p = 0.465`: `J = 36, 6`, latenza 39, 96 moltiplicazioni per campione base
(progetto polifase diretto: 219); 8×: `J = 36, 6, 4`, latenza 40, 128 moltiplicazioni (diretto: 511). Coefficienti e
storie in singola precisione con prodotti scalari SSE2 (base x86-64, nessun dispatch), ordine di somma fisso.

## 8. F — Coordinamento dei guadagni

Domini: `g_G, g_E ≤ 0` dB per canale; commutatori `m_G, m_E, m_L ∈ [0,1]` a rampa di 10 ms.
- **Coordinated** (default): `g_E' = m_E g_E (1 − r P m_G [gate in HOLD/TAIL])`, `g_D = min(m_G g_G, g_E')`:
  si applica l'attenuazione più profonda; una coda preservata dal gate protegge anche dall'expander.
- **Serial**: `g_D = m_G g_G + m_E g_E` (prodotto dei guadagni lineari). Misurato: nelle pause −54 dB contro −40 dB
  (range del gate) del coordinato: il seriale supera il range impostato.
- Expander upward: il boost (≥ 0) si somma sempre al guadagno del gate, `g_D = m_G g_G + m_E g_E^up`, perché
  l'attenuazione del gate e il boost dei picchi sono indipendenti.
- Limiter: `y = m_L · lim(z) + (1 − m_L) · z[n − L_lim]`. Un limiter spento non viene calcolato; alla riaccensione
  viene azzerato e incrociato solo dopo `L_lim` campioni (niente buco durante il riempimento).
Neutralità: con un modulo spento e il commutatore a 0 il contributo è esattamente 0 dB (test bit-exact: tutti i
moduli spenti = ingresso ritardato della latenza).

## 9. Stereo

Gate/expander: link dei livelli in dB `L_c' = λ max_c L + (1 − λ) L_c` per ogni detector. Con `λ = 1` livelli e stati
identici ⇒ guadagni identici (test: differenza 0.00 dB su segnale asimmetrico).
Limiter: `d_c' = λ_L max_c d + (1 − λ_L) d_c ≥ d_c`: il link parziale può solo aumentare la riduzione di un canale,
quindi il ceiling resta garantito per ogni `λ_L` (stessa forma nello stadio di verifica).

**Mid/Side** (`stereoMode`, solo bus stereo): `M = (L + R)/2`, `S = (L − R)/2` dopo il guadagno d'ingresso;
detection, gate ed expander lavorano su M e S (con il link `λ` tra i due), poi `L = M + S`, `R = M − S` prima del
limiter, che resta su L/R (il ceiling è sui canali d'uscita). Con guadagni ≤ 1 su M e S vale
`max(|L'|, |R'|) = |g_M M| + |g_S S| ≤ |M| + |S| = max(|L|, |R|)`: in Compact la richiesta calcolata su L/R è un limite
superiore solo con link pieno, che viene quindi forzato.
**Surround** fino a 7.1 (LCR, quad, 5.0, 5.1, 7.0, 7.1): tutti i canali legati dallo stesso link; un sidechain con
meno canali del bus è usato come key mono (media).

## 10. Modi (strategie, `Source/DSP/ZSCA/ZscaStrategy.cpp`)

| Modo | Differenze principali rispetto a Vocal Cleanup |
|---|---|
| Vocal Cleanup | base: detector 8/50/10 ms, floor 3 s, coda F+6 dB, tailMax 1.2 s, riapertura 180 ms, hold release 10 ms |
| Podcast | coda F+5 dB, tailMax 1.5 s, riapertura 220 ms, gap ×1.4, release adattivo ×3.5 |
| Broadcast | coda F+8 dB, tailMax 0.8 s, release lento ×5, finestra corta 30 % |
| Singing | peak lento 80 ms, coda F+4 dB, D_min 6 dB/s, tailMax 3 s, floor 5 s / 8 dB/s / tetto 18 dB, hold 12 ms |
| Streaming | floor 2.5 s, salita 12 dB/s, gap ×1.5 |
| Instrumental | detector 5/40/5 ms, tailMax 2 s, riapertura 100 ms |
| Transient Control | detector 3/25/3 ms, coda F+8 dB, D_min 20 dB/s, release rapido ×0.25, finestra 15 %, hold 5 ms |
| Transparent | gap ×1.3, release adattivo ×2, release ×0.5/×3, hold 15 ms |

## 11. AUTO (`Source/Utilities/AutoController.cpp`)

Statistiche: floor `F` e confidenza, livello di programma `A`, 95° percentile dei picchi d'ingresso attivi
(istogramma a 1 dB), densità di onset. Raccomandazioni: `T_gate = F + clamp(0.4 (A − F), 8, A − F − 6)`,
`R_gate = clamp(A − F − 10, 12, 40)`, isteresi 6 dB (8 con floor incerto), offset expander `clamp(0.3 (A − F), 6, 18)`,
range expander `clamp(0.5 (A − F), 6, 24)`, drive limiter `clamp(C − 2 − P95, −12, 12)`, transient awareness da
densità. Applicate solo con confidenza ≥ 0.5, miscelate dai valori del modo con Auto Amount, con isteresi; un
parametro mosso dall'utente non viene più toccato fino ad "Apply recommended".

## 12. G — Verifica e metering

Meter true peak d'uscita (cascata halfband 4×, 60 dB, bordo 0.40 fs: solo misura), picchi sample, RMS, conteggio dei
campioni oltre il ceiling (con limiter attivo, uscita sicura o guadagno d'uscita ≤ 0 dB, niente bypass, listen o
delta; contati prima del pad della latenza fissa), interventi del clamp di sicurezza, latenza, chattering, stato di
apprendimento del floor ("learning" nei primi 3 s, o finché non è stata vista una pausa con confidenza quasi nulla).
Tutto pubblicato senza lock (atomics, massimi accumulati con compare-exchange).

## 13. Loudness (`Source/DSP/Meters/Loudness.h`, ITU-R BS.1770-5 / EBU R128)

- Pesatura K: high-shelf (`f0 = 1681.97 Hz`, `G = 4.00 dB`, `Q = 0.7072`) seguito dal passa-alto RLB
  (`f0 = 38.135 Hz`, `Q = 0.5003`), ricavati a ogni frequenza di campionamento dai parametri analogici con la
  bilineare pre-warpata (a 48 kHz riproducono i coefficienti della norma entro 0.01 dB, test).
- Pesi di canale 1 per L, R, C, 1.41 per i surround, 0 per l'LFE (ordine dei canali di JUCE).
- Energia accumulata in sotto-blocchi di 100 ms (il passo del 75 % di sovrapposizione dei blocchi di 400 ms):
  momentary `−0.691 + 10 log10(media degli ultimi 4)`, short-term (ultimi 30, 3 s), integrated con gate assoluto
  (−70 LUFS) e relativo (−10 LU) su un istogramma a 0.05 LU (−70...+10 LUFS): media gated esatta per bin, costo
  `O(bin)` ogni 100 ms, nessuna allocazione, nessun limite di durata. Verificato sui casi EBU Tech 3341 1, 3, 4
  (entro 0.1 LU a 44.1 e 48 kHz).
- **Bypass a loudness allineata**: due misuratori seguono il segnale elaborato (prima del bypass) e quello
  originale; loudness gated degli ultimi 10 s (stessi due gate), guadagno di match
  `G ← G + 0.1 (clamp(L_elab − L_orig, ±24) − G)` ogni 100 ms (circa 1 s), applicato al percorso dry quando il bypass
  è attivo. Con tutti i moduli spenti il match è esattamente `g_in · g_out`.

## 14. Delta listen
Segnali differenza allineati nel tempo: downward `x_a − x_a 10^(g_D/20)` (con `x_a` l'audio all'istante in cui il
guadagno è applicato, ritardato fino all'uscita del limiter in Standard), limiter `z_senza limiter − z` (il percorso
senza limiter è già disponibile alla stessa latenza), totale = somma. Uscita elaborata + delta = ingresso (test:
errore < 1e-5 in Standard e Compact, anche in M/S). In true peak (v0.3) il riferimento senza limiter passa per la
stessa band guard (una seconda istanza, avviata con la dissolvenza del delta): il delta contiene il lavoro del
limiter e non la risposta di fase della guardia (misurato a 48 kHz su rumore bianco a −30 dBFS senza riduzione: il
delta della v0.2 era solo 1.1 dB sotto il segnale stesso, quello della v0.3 è silenzio numerico).

## 15. Costo (CPU)
Misurato con `zygate_perf` (migliore di 5 ripetizioni) uno dopo l'altro sulla stessa macchina carica, v0.2 rispetto
alla prima build v0.2 senza ottimizzazioni: preset Podcast −44 %, true peak 8× −56 %, configurazione più pesante
−58 %, tutti i moduli spenti −22 %. Ottimizzazioni: cascate halfband in float SSE2, riuso della stima nella verifica,
moduli spenti (e assestati), filtri della key spenti e misuratori del match non calcolati, meno logaritmi per
campione. Valori assoluti in `V020_REPORT.md` (dipendono dalla macchina e dal carico).

**v0.3** (`run_cpu_comparison.py`: `zygate_perf` v0.2.0 e v0.3 alternati per 4 giri, minimo per configurazione,
48 kHz stereo): tutti i moduli spenti −20 %, limiter sample peak −12 %, true peak 4× −13 %, true peak 8× −40 %,
preset Podcast −9 % (con l'editor chiuso, senza il meter true peak di visualizzazione, circa −21 %), Compact −16 %,
soft clip 4× −13 %, configurazione più pesante −14 %. Profilo per blocchi (`zygate_perf --components`): il costo era
nei logaritmi ed esponenziali per campione e nei filtri tenuti caldi, non nei prodotti scalari: i kernel AVX
(bit-identici a SSE2) non danno da soli una differenza misurabile su questa macchina. Ottimizzazioni, tutte
bit-identiche: conversioni dB/lineare in cache nel limiter, nessun logaritmo sotto il livello in cui il computer di
guadagno non agisce, logaritmi del crest solo nella zona 6-12 dB che conta, raffinamento parabolico del true peak
saltato dove non può raggiungere la soglia (`pushAbove`: limite del vertice 1.25 volte il massimo dei tre campioni),
percorso rapido del massimo mobile (un valore ≥ del massimo svuota la coda), un logaritmo per detector con link
pieno (le conversioni sono monotone), aggiornamenti di finestre e bias del floor solo al cambio, oversampler del
soft clip fermo a clipper spento, meter true peak d'uscita solo con l'editor aperto.
