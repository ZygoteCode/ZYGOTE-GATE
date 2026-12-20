# ZYGOTE GATE — Manuale utente

ZYGOTE GATE riunisce un **gate**, un **expander downward** e un **limiter peak/true-peak** in un unico processore
coordinato. Ogni modulo si accende e spegne da solo (senza click) e, spento, non modifica il suono.

## Installazione (Windows 10/11 x64)

Copiare la cartella `ZYGOTE GATE.vst3` in `C:\Program Files\Common Files\VST3\` (servono i diritti di
amministratore) e ripetere la scansione dei plugin nell'host. Il plugin appare come "ZYGOTE GATE" di
"ZygoteCode", categoria Fx | Dynamics. In alternativa si può avviare `ZYGOTE GATE.exe` (standalone).

## Interfaccia

**Intestazione** — browser dei preset (frecce, menu per categorie con preferiti e ricerca, stella preferito, SAVE,
menu `...` con rinomina, duplica, cancella, reset ai default, cartella dei preset), UNDO/REDO, A/B (due impostazioni
complete da confrontare), BYPASS (dissolvenza di 20 ms, latenza mantenuta).

**Modi** — otto strategie di elaborazione: Vocal Cleanup, Podcast, Broadcast, Singing, Streaming, Instrumental,
Transient Control, Transparent. Un clic sceglie il modo e carica le sue impostazioni suggerite; Ctrl+clic cambia solo
la strategia interna mantenendo i controlli. AUTO misura il segnale e regola alcuni parametri (vedi sotto); APPLY
RECOMMENDED applica subito la raccomandazione.

**Meter** — IN, GR (riduzione totale), OUT con lettura del true peak. La **vista dinamica** mostra livello d'ingresso
(area) e d'uscita (linea), soglie del gate (aperta e chiusa), soglia dell'expander, ceiling, stima del noise floor
(verde), fasi di hold e coda (ombreggiatura gialla) e la riduzione applicata colorata per modulo. La riga di stato
indica lo stato del gate con la barra dell'hold, EXPANDING, LIMITING, TAIL, il floor con la sua confidenza e il
true peak. ENGINEERING VIEW sostituisce la vista con le misure dal vivo (floor, livello di programma, stato del gate,
riduzioni, true peak, verifica del ceiling, latenza).

## GATE
- **Threshold**: livello di apertura (dBFS sul detector). **Hysteresis**: la chiusura avviene a threshold − hysteresis.
- **Range**: attenuazione a gate chiuso (massimo = muto). **Attack**: durata della curva di apertura.
  **Hold**: tempo minimo di apertura dopo che il livello scende sotto la soglia di chiusura.
  **Release**: tempo per chiudere su tutto il range.
- **Preserve** (Vocal Tail Preservation): segue i decadimenti coerenti fino al noise floor, colma i gap tipici tra
  le parole di chi parla e lascia riaprire il gate alle consonanti finali deboli. 0 % = gate classico.
- **Breath**: mantiene a profondità ridotta i contenuti a basso livello chiaramente sopra il floor (respiri).
- Avanzati: **Gate Floor** (livello di rumore residuo desiderato: il gate attenua il rumore solo fino a quel
  livello), **Gate Detector** (Peak, RMS, Hybrid = apre sul picco veloce, chiude su un picco lento senza chattering).

## EXPANDER
- **Threshold**, **Ratio** (downward, R:1), **Knee**, **Range**, **Attack** (recupero), **Release** (attenuazione).
- **Character**: Custom (ratio e knee impostati), Gentle 1.5:1, Moderate 2.5:1, Aggressive 5:1, Adaptive (soglia e
  rapporto seguono il noise floor misurato: **Floor** = distanza della soglia dal floor).
- Avanzati: **Exp Detector**, **Adapt Rel** (release più lento sulle code).

## LIMITER
- **Ceiling**: picco massimo d'uscita (sample peak, o true peak con TRUE PEAK attivo). **Input**: drive.
- **Lookahead**: finestra d'attacco (aggiunge latenza). **Release**. **Link**: collegamento stereo (un link parziale
  non porta mai un canale sopra il proprio guadagno sicuro).
- **Threshold**: inizio del limiting morbido sotto il ceiling (uguale al ceiling = limiting duro).
- **Soft Clip**: clipper morbido sovracampionato prima del limiter. **Transient**: Transient-Aware Limiting.
- **Oversampling**: fattore del soft clip e del rilevamento true peak (4× minimo; 8× usa anche uno stimatore a banda
  più larga, più preciso vicino a Nyquist, con più latenza). Cambia la latenza: modificarlo a trasporto fermo.

## Globali (striscia ADVANCED)
Stereo Link (detector di gate ed expander), SC Source (interna o sidechain esterna, se l'host la fornisce), SC HPF/LPF
(filtri del segnale di detection), SC LISTEN (ascolto del segnale di detection), Lookahead di gate/expander,
Coordination (Coordinated: vince l'attenuazione più profonda e le code proteggono anche dall'expander; Serial: le
attenuazioni si sommano), Floor Mode (Auto, Hold, Manual) e Manual Floor, Auto Amount.

## AUTO
Misura noise floor e confidenza, livello di programma, picchi (95° percentile) e densità dei transienti, poi regola
soglia/range/isteresi del gate, offset/range dell'expander, drive e transient awareness del limiter. Agisce solo con
confidenza sufficiente, con isteresi; un controllo mosso a mano non viene più toccato finché non si usa APPLY
RECOMMENDED. Non distingue in modo perfetto voce e rumore: posiziona le soglie rispetto alle statistiche misurate.

## Latenza
Lookahead del gate + latenza del limiter (a 48 kHz con le impostazioni di default circa 4.6 ms), riportata all'host.
Resta costante quando si accendono o spengono i moduli, il true peak o il soft clip; cambia solo con i lookahead e
l'oversampling.

## Limiti noti
- Il gate non separa voce e rumore oltre ciò che il livello e le statistiche consentono: rumore più forte delle
  sillabe più deboli resta indistinguibile per livello.
- True peak: preciso (≤ 0.03 dB misurato) per contenuto sotto 0.45 fs; rumore a banda larga esteso fino a Nyquist
  può superare il ceiling fino a 0.7 dB a 4× e 0.5 dB a 8× (limite comune ai meter conformi a ITU-R BS.1770).
- Guadagno d'uscita sopra 0 dB sposta il picco oltre il ceiling.
- Valutazione su segnali sintetici: gli ascolti su registrazioni reali non sono ancora stati svolti.
