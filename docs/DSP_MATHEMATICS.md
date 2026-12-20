# ZYGOTE GATE — Matematica del DSP (ZSCA)

Specifica matematica di ogni elaborazione. I riferimenti al codice indicano dove la formula è implementata;
i valori numerici marcati "misurato" provengono da `Analysis/Reports/M12_REPORT.md`.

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
input -> guadagno d'ingresso -> sidechain (interna o esterna, HPF/LPF)
      -> A analisi -> B memoria di stato -> C gate, D expander (dB) -> F coordinamento -> g_D
audio -> ritardo di lookahead L_g -> x 10^(g_D/20) -> E limiter (latenza L_lim) -> guadagno d'uscita -> G verifica
```

Ordine fisso e documentato: gate/expander prima del limiter (i loro detector vedono il livello della sorgente,
non quello già limitato; il limiter è l'ultimo stadio che può garantire il ceiling). Il guadagno d'uscita è
successivo al limiter: con `Output > 0 dB` il ceiling viene superato di quel valore (indicato nel manuale).

Latenza totale `L = L_g + L_lim`, `L_g = round(lookahead · fs)` (0-10 ms),
`L_lim = 2 K_os(M) + K_tp + W + K_tp + W_v` (sezione 7.8). È costante finché lookahead e oversampling non
cambiano; i commutatori dei moduli, del true peak e del soft clip non la modificano. Un cambio di latenza è
applicato in fondo a una dissolvenza di 5 ms (uscita → 0, riconfigurazione, uscita → 1).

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
- bande `L_LF` (LP 250 Hz), `L_MID` (BP 1 kHz, Q 0.5), `L_HF` (HP 4 kHz), media 20 ms.
Costo: 3 SVF e circa 10 filtri a un polo per campione, nessuna FFT.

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
- Respiri (`B ∈ [0,1]`): negli stati chiusi `R_closed = R_eff (1 − B · S(L_close − F; 6, 12))`, filtrato 20 ms:
  i contenuti a basso livello chiaramente sopra il floor (respiri, code morbide) restano a profondità ridotta.

### 5.3 Vocal Tail Preservation (`P ∈ [0,1]`; con `P = 0` è un gate classico)
- **Regola della coda**: in HOLD/TAIL il gate resta aperto finché `L_close > T_tail` **e** il livello sta ancora
  decadendo in modo coerente (`D < −D_min`) oppure una banda è ≥ 12 dB sopra il proprio floor:
  `T_tail = T_c − P · max(0, T_c − (F + m_t))`. Un plateau (rumore, room tone) termina la coda: una `T_tail` bassa
  non tiene mai aperto il gate sul rumore. Durata massima `tailMax` per modo.
- **Hold adattivo**: `hold_eff = hold + L_g + P · k_g · g_med`, con `g_med` mediana (passi di 5 ms, 20-250 ms) dei
  gap tra parole (< 0.35 s) misurati su questo segnale: i gap tipici di questo parlatore vengono colmati.
- **Finestra di riapertura**: per `w = reopenWindow (0.5 + P)` dopo l'inizio della chiusura la soglia di apertura è
  `T_ro = max(T_o − P · d_ro, F + m_t + 3)`: le consonanti finali deboli riaprono il gate.
Nessuna fonte pubblicata descrive un gate che segue il decadimento coerente (ricerca M1): la regola è originale ed
è validata dalle misure (test `Vocal Tail Preservation keeps a coherent decay`, corpus M12).

## 6. D — Expander e Dynamic Floor Management

### 6.1 Curva (`Source/DSP/Expander/ExpanderEngine.h`)
Espansione downward (mai upward): sotto `T` ogni dB in meno in ingresso dà `R` dB in meno in uscita.
```
g(x) = 0                                  x ≥ T + K/2
g(x) = −(R − 1)(T + K/2 − x)² / (2K)      |x − T| < K/2
g(x) = −(R − 1)(T − x)                    x ≤ T − K/2
g    = max(g, −range)
```
Valore e pendenza continui ai bordi del knee (verifica: errore massimo misurato 0.09 dB su 2:1 e 4:1/K 12).
Caratteri: Custom (R, K impostati), Gentle 1.5:1 K 12, Moderate 2.5:1 K 8, Aggressive 5:1 K 4, Adaptive:
`T = F + offset`, `R = clamp(1 + range/max(offset, 3), 1.2, 8)`, `K = 6`: il floor stesso viene attenuato di
tutto il range. Smoothing in dB: attack = recupero (livello in salita), release = attenuazione.
Release adattivo: `τ_R,eff = τ_R (1 + (k_max − 1) · a · c_tail)` (coda coerente → release più lento).

### 6.2 Dynamic Floor Management (`Source/DSP/SignalMemory/SignalMemory.h`)
1. Minimo a finestra: `L_st` decimato a blocchi di 10 ms (minimo del blocco), minimo mobile su `W` s (3 s di
   default, 2.5-5 per modo); in acquisizione (primo secondo) finestra di 0.4 s e velocità ×10; i primi 50 ms (avvio
   del filtro da silenzio) sono esclusi.
2. Correzione del bias (minimum statistics): il minimo di un livello fluttuante legge basso di circa `k σ`, con
   `σ` deviazione standard di `L_st` nelle pause (≥ 300 ms dentro una pausa): `bias = clamp(2.5 σ, 0.5, 4) dB`.
   Misurato: errore medio da −2.3 dB (bias fisso) a +0.06 dB su rumore rosa.
3. Inseguimento a velocità limitata: `F ← F + clamp(target − F, −ρ_down dt, ρ_up dt (1 − ε))`, con evidenza di
   attività `ε = S(L_st − F; 6, 12) · S(μ; 1, 2.5)`: solo un segnale chiaramente sopra il floor **e** modulato come
   parlato/musica congela la salita; una nuova sorgente di rumore stazionario viene quindi acquisita (misurato:
   gradino di +15 dB seguito in 7.5 s con parlato continuo).
4. Tetto: `F ≤ A − D_A`, con `A` mediana del livello di programma, appresa solo dopo ≥ 1 s di attività modulata
   (accumulatore con costante di 5 s) e dimenticata dopo 10 s senza programma.
5. Confidenza `c = S(frazione di tempo vicino al floor su ~3 s; 0.03, 0.15) · S(A − F; 8, 20)`.
6. Modi: Auto, Hold (congelato), Manual (valore utente). Floor di banda: stesso minimo a finestra per banda.

Attività: on se `L_st > F + 9 dB` (e > −80 dBFS), off dopo 200 ms sotto `F + 6 dB` (hangover tipo ITU-T P.56).

## 7. E — Limiter (`Source/DSP/Limiter/LimiterEngine.h/.cpp`)

### 7.1 Computer di guadagno
Con `T_eff = min(T, C)`: hard (`T_eff = C`) `GR = max(0, L − C)`; soft `y = T + (C − T) tanh((L − T)/(C − T))`
per `L > T`, `GR = L − y` (sempre `> L − C`). A ogni richiesta positiva si somma una guardia di 1e-6 dB (copre gli
arrotondamenti di log/exp e delle somme mobili: bug trovato a 96/192 kHz).

### 7.2 Detection
Sample peak `|x[j]|`, oppure in modalità true peak `p_j = max(|x[j]|, TP[j−1], TP[j])`, dove `TP[j]` è il picco
inter-campione dell'intervallo `[j, j+1)` stimato con interpolazione polifase `max(4, M)`× (FIR Kaiser lineare in
fase progettato a run time, 80 dB; banda passante 0.45 fs a 4×, 0.475 fs a 8×) seguita da raffinamento parabolico di ogni estremo
locale (vertice della parabola per l'estremo e i suoi vicini). Errore < 0.05 dB su seni 1-19 kHz (test).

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
accelera il release dopo di essi. Misurato su burst percussivi: energia 3 ms prima del colpo −0.09 dB con A = 1
contro −0.39 dB con A = 0 (baseline −0.54 dB).

### 7.6 Verifica true peak
Applicare a frequenza base un guadagno che cambia rapidamente crea nuovi picchi inter-campione. Un secondo stadio
stima di nuovo il true peak del segnale limitato, `d_v = max(0, L(p_v) − C) + guardia`, e lo rimuove con il proprio
percorso `HoldAverage` (`W_v = max(16, K_tp)`) e release di 20 ms. Le sue variazioni di guadagno sono piccole, quindi
crea pochissimi nuovi picchi. A true peak spento è un ritardo puro.
Misurato (riferimento FFT 32×): −1.000 dBTP su seni HF modulati, parlato, impulsi (≤ +0.03 dB); con rumore bianco
esteso fino a Nyquist fino a +0.71 dB a 4× e +0.51 dB a 8×, perché lo stimatore (come il meter ITU-R BS.1770) è
limitato in banda (0.45 / 0.475 fs). Limite dichiarato.

### 7.7 Soft clipper e oversampling
Prima del limiter (mai come ceiling finale): `u = |v|/c`, lineare fino a `k = 0.6`, poi
`y = u − (u − k)²/(4(1 − k))` fino a `u = 2 − k`, quindi 1 (C¹). Livello di clip `c = C · 10^((1 − s)·6/20)`.
Calcolato a `M` volte la frequenza base (interpolatore/decimatore polifase 90 dB, latenza `2 K_os(M)` intera);
con `s = 0` il percorso è un ritardo esatto della stessa latenza.

### 7.8 Clamp di sicurezza e latenza
Clamp finale al ceiling contato (`safetyClamps`): non deve mai agire (test: zero interventi a 44.1-192 kHz).
`L_lim = 2 K_os(M) + K_tp + W + K_tp + W_v` (48 kHz, lookahead 1.5 ms: 150 campioni a 1×, 208 a 4×, 283 a 8×).

## 8. F — Coordinamento dei guadagni

Domini: `g_G, g_E ≤ 0` dB per canale; commutatori `m_G, m_E, m_L ∈ [0,1]` a rampa di 10 ms.
- **Coordinated** (default): `g_E' = m_E g_E (1 − r P m_G [gate in HOLD/TAIL])`, `g_D = min(m_G g_G, g_E')`:
  si applica l'attenuazione più profonda; una coda preservata dal gate protegge anche dall'expander.
- **Serial**: `g_D = m_G g_G + m_E g_E` (prodotto dei guadagni lineari). Misurato: nelle pause −54 dB contro −40 dB
  (range del gate) del coordinato: il seriale supera il range impostato.
- Limiter: `y = m_L · lim(z) + (1 − m_L) · z[n − L_lim]`. Un limiter spento non viene calcolato; alla riaccensione
  viene azzerato e incrociato solo dopo `L_lim` campioni (niente buco durante il riempimento).
Neutralità: con un modulo spento e il commutatore a 0 il contributo è esattamente 0 dB (test bit-exact: tutti i
moduli spenti = ingresso ritardato della latenza).

## 9. Stereo

Gate/expander: link dei livelli in dB `L_c' = λ max_c L + (1 − λ) L_c` per ogni detector. Con `λ = 1` livelli e stati
identici ⇒ guadagni identici (test: differenza 0.00 dB su segnale asimmetrico).
Limiter: `d_c' = λ_L max_c d + (1 − λ_L) d_c ≥ d_c`: il link parziale può solo aumentare la riduzione di un canale,
quindi il ceiling resta garantito per ogni `λ_L` (stessa forma nello stadio di verifica).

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

Meter true peak d'uscita (4×, filtro più corto 60 dB / 0.40-0.60: solo misura), picchi sample, RMS, conteggio dei
campioni oltre il ceiling (solo con limiter attivo, guadagno d'uscita ≤ 0 dB, niente bypass/listen), interventi del
clamp di sicurezza, latenza. Tutto pubblicato senza lock (atomics, massimi accumulati con compare-exchange).
