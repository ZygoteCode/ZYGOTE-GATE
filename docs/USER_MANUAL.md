# ZYGOTE GATE — Manuale utente (v0.4)

ZYGOTE GATE riunisce un **gate** (o ducker), un **expander** downward o upward e un **limiter peak/true-peak** in un
unico processore coordinato. Ogni modulo si accende e spegne da solo (senza click) e, spento, non modifica il suono.
Dalla v0.4 davanti a tutti può stare un **gate neurale** facoltativo, spento finché non lo si accende.

## Installazione (Windows 10/11 x64)

Copiare la cartella `ZYGOTE GATE.vst3` in `C:\Program Files\Common Files\VST3\` (servono i diritti di
amministratore) e ripetere la scansione dei plugin nell'host. Il plugin appare come "ZYGOTE GATE" di
"ZygoteCode", categoria Fx | Dynamics. In alternativa si può avviare `ZYGOTE GATE.exe` (standalone).
Bus supportati: mono, stereo e surround fino a 7.1 (stesso formato in ingresso e in uscita), con sidechain esterno
opzionale.

## Interfaccia

**Intestazione** — browser dei preset (frecce, menu per categorie con preferiti e ricerca, stella preferito, SAVE,
menu `...` con rinomina, duplica, cancella, reset ai default, esportazione e importazione di bundle, cartella dei
preset), UNDO/REDO, A/B (due impostazioni complete da confrontare) con il cursore **morph A ↔ B**, BYPASS
(dissolvenza di 20 ms, latenza mantenuta).

**Riga dei modi** — otto strategie di elaborazione: Vocal Cleanup, Podcast, Broadcast, Singing, Streaming,
Instrumental, Transient Control, Transparent. Un clic sceglie il modo e carica le sue impostazioni suggerite;
Ctrl+clic cambia solo la strategia interna mantenendo i controlli. **MATCH** attiva il bypass a loudness allineata;
**DELTA** fa ascoltare ciò che viene tolto; AUTO misura il segnale e regola alcuni parametri; APPLY RECOMMENDED applica
subito la raccomandazione.

**Meter** — IN, GR (riduzione totale), OUT con lettura del true peak, **LUFS** (barra short-term colorata rispetto
al target, segno del momentary, integrated, scarto dal target). Sotto: target −23 LUFS (EBU R128 broadcast), −16 LUFS
(podcast) o −14 LUFS (piattaforme di streaming), salvato con la sessione, e RESET dell'integrated.

**Vista centrale** a tre schede:
- **HISTORY**: livello d'ingresso (area) e d'uscita (linea), soglie del gate (aperta e chiusa), soglia
  dell'expander, ceiling, stima del noise floor (verde), fasi di hold e coda (ombreggiatura gialla) e riduzione
  applicata colorata per modulo. Durata visibile 2-40 s, FREEZE per fermare lo storico. Le linee della soglia del gate,
  della soglia dell'expander e del ceiling si possono **trascinare** in verticale (con soglia o carattere adattivo si
  sposta l'offset dal floor).
- **CURVES**: curve statiche ingresso → uscita del gate (percorso di apertura pieno, di chiusura tratteggiato, o
  ducker), dell'expander (downward o upward, con la soglia adattiva attuale) e del limiter (drive, knee morbido,
  ceiling), ciascuna con un punto al livello attuale.
- **ENGINEERING**: misure dal vivo (floor e confidenza, livello di programma, stato e soglia del gate, chattering,
  riduzioni, true peak, verifica del ceiling, loudness e match del bypass, latenza e modalità).

**Riga di stato** — stato del gate (o DUCK) con la barra dell'hold, EXPANDING, LIMITING, TAIL, **CHATTER** (il gate
sbatte vicino alla soglia: alzare l'isteresi o l'hold), floor con la sua confidenza ("learning…" mentre il floor viene
ancora appreso) e true peak. Un avviso rosso compare se il guadagno d'uscita sopra 0 dB può superare il ceiling (Safe
Output spento) o se l'expander upward lavora senza limiter.

**Accessibilità** — Tab / Maiusc+Tab per spostarsi tra i controlli (contorno di focus visibile), frecce per regolare,
Ctrl+Z / Ctrl+Y per annullare e ripetere; **COLOUR-BLIND** passa a una palette sicura per daltonici (Okabe & Ito),
preferenza condivisa da tutte le istanze. Finestra ridimensionabile da 1160×780 a 2560×1720 (verificata a densità
1× e 2×).

## GATE
- **Threshold**: livello di apertura (dBFS sul detector). **Hysteresis**: la chiusura avviene a threshold − hysteresis.
- **Range**: attenuazione a gate chiuso (massimo = muto). **Attack**: durata della curva di apertura.
  **Hold**: tempo minimo di apertura dopo che il livello scende sotto la soglia di chiusura.
  **Release**: tempo per chiudere su tutto il range.
- **Preserve** (Vocal Tail Preservation): segue i decadimenti coerenti fino al noise floor, colma i gap tipici tra
  le parole di chi parla e lascia riaprire il gate alle consonanti finali deboli (anche agli inizi di energia acuta,
  come le occlusive finali). 0 % = gate classico.
- **Breath**: mantiene a profondità ridotta i respiri (contenuto con spettro da rumore chiaramente sopra il floor);
  il rumore nelle pause e i suoni sonori deboli non ricevono sollievo.
- **Function**: Gate, oppure **Duck** (attenua di Range mentre la key è sopra soglia: per abbassare una musica sotto
  la voce, mandare la voce al sidechain e scegliere SC Source = External).
- **Threshold mode**: Absolute (il knob Threshold) o **Adaptive**: la soglia segue il noise floor misurato più
  **Offset** (utile quando il rumore di fondo cambia).
- **Voice** (Voice Focus, v0.3): il gate ascolta la sonorità (contenuto periodico nella banda della voce). Le sillabe
  sonore sotto soglia lo aprono comunque (soglia fino a 12 dB più bassa), i rumori lontani dalla voce (click della
  tastiera, colpi sul tavolo, fruscii dei vestiti) devono essere fino a 18 dB più forti per aprirlo, e non
  prolungano la coda dopo una frase. 0 % = solo livello (come la v0.2). Misurato al 100 % su parlato reale: quei
  rumori circa 4-5 dB più bassi e il rumore nelle pause circa 5 dB più basso, parlato sonoro invariato, consonanti a
  inizio frase entro 0.3 dB; al 50 % nessun costo misurabile sulle consonanti. Il parlato sussurrato non ha
  sonorità: con Voice alto viene trattato come rumore. In Duck non si applica.
- Avanzati: **Gate Floor** (livello di rumore residuo desiderato), **Gate Detector** (Peak, RMS, Hybrid = apre sul
  picco veloce, chiude su un picco lento senza chattering).

## GATE NEURALE (v0.4)

Uno stadio facoltativo **davanti** a tutti gli altri: una rete addestrata a riconoscere la voce regola le soglie di molti gate stretti, uno per banda. Spento non esegue nulla e il suono passa identico.
Tutto gira nel computer: nessun servizio esterno.

- **OFF / LIVE / STUDIO.** LIVE usa 32 gate con latenza da 0 a 10,7 ms, per registrare, ascoltarsi in cuffia e trasmettere. STUDIO usa un gate per ogni riga dello spettro, per il mixaggio e il restauro:
  43 o 85 ms, compensati dall'host.
- **Look-ahead** (LIVE). 0 ms non aggiunge latenza; già 1,3 ms tengono la voce molto più pulita; 5 e 11 ms permettono di scartare i click e di aprire prima della prima consonante.
- **Range.** Quanto attenua un gate chiuso. Un fondo basso e uniforme suona più naturale del silenzio: di solito bastano 8-18 dB (di serie 18); fino a 60 per materiale molto rumoroso.
- **Sensitivity.** Verso destra i gate si aprono più facilmente (parole deboli al sicuro), verso sinistra sono più severi.
- **Under voice.** A 100 % il rumore scende anche mentre qualcuno parla; a 0 % solo nelle pause, e la voce passa intatta.
- **Breaths.** A 100 % i respiri restano; a 0 % scendono di quanto dice Range.

**Quanto toglie**, misurato su 124 scene con persone e rumori mai sentiti dalla rete:

| | Rumore nelle pause | Rumore sotto la voce | Voce tagliata |
|---|---|---|---|
| LIVE 2,7 ms, Range 18 (di serie) / 60 dB | −14 / −28 dB | −8 / −10 dB | 2,3 / 2,8 % |
| STUDIO 43 ms, Range 18 / 60 dB | −16 / −32 dB | −10 / −13 dB | 1,5 / 1,8 % |
| STUDIO, Range 60, con il GATE dietro | −40 dB | −13 dB | 1,8 % |
| solo GATE ed EXPANDER (Background Noise Control) | −8 dB | −1 dB | 3,3 % |

Consigli:
- **Pause più pulite:** accendere il GATE dietro la rete. Vale 7 dB senza tagliare altra voce; spingere Sensitivity a −6 ne vale 5 e taglia di più.
- **Mancano parole deboli o finali:** Sensitivity a destra (+3 dB), poi Range più piccolo.
- **Clic e porte passano:** a 0-3 ms i primi istanti di un colpo passano, perché nessuno può ancora sapere che cos'è. Usare 10,7 ms o STUDIO.

**Limiti.** La rete conosce le voci, parlate e cantate. Strumenti e batteria per lei sono rumore: lì si usa il GATE qui sopra. Ogni voce è voluta, anche quella della stanza accanto. **Urli acutissimi, registro
di fischio e note quasi pure sopra 1 kHz circa** possono essere presi per un bip o una sirena e perdere livello: per queste voci c'è il preset *Neural Screams and High Notes*, che non toglie mai più di 9 dB,
oppure la rete spenta. Le sirene vere calano solo in parte. Cambiare modalità o latenza silenzia l'uscita per un istante.

## EXPANDER
- **Threshold**, **Ratio**, **Knee**, **Range**, **Attack** (recupero), **Release** (attenuazione).
- **Character**: Custom (ratio e knee impostati), Gentle, Moderate, Aggressive, Adaptive (downward: soglia e rapporto
  seguono il noise floor misurato, **Floor** = distanza della soglia dal floor; upward: soglia al livello di
  programma appreso).
- **Direction**: Downward (attenua sotto la soglia) o **Upward** (alza fino a Range, al massimo 12 dB, i momenti
  sopra la soglia: ridà contrasto a materiale troppo compresso).
- Avanzati: **Exp Detector**, **Adapt Rel** (release più lento sulle code).

## LIMITER
- **Ceiling**: picco massimo d'uscita (sample peak, o true peak con TRUE PEAK attivo). **Input**: drive.
- **Lookahead**: finestra d'attacco (aggiunge latenza; in modalità Compact è condivisa col gate). **Release**.
  **Link**: collegamento stereo (un link parziale non porta mai un canale sopra il proprio guadagno sicuro).
- **Threshold**: inizio del limiting morbido sotto il ceiling (uguale al ceiling = limiting duro).
- **Soft Clip**: clipper morbido sovracampionato e anti-aliasato prima del limiter. **Transient**:
  Transient-Aware Limiting.
- **TRUE PEAK** e **GUARD**: con la band guard il contenuto vicino a Nyquist (da 20.95 kHz a 44.1 kHz, da
  21.35 kHz a 48 kHz, da 39.2 kHz a 96 kHz) viene tolto davanti alla detection, così anche il rumore a banda larga
  resta entro pochi centesimi di dB dal ceiling; sotto 20.45 kHz la risposta è piatta. Con la guardia spenta la catena
  true peak copre tutta la banda come nella v0.2: sopra 44.1 kHz ha la latenza della v0.2 (48 kHz, Podcast: 255
  campioni invece di 216), quindi lì l'interruttore GUARD cambia la latenza (breve dissolvenza, come l'oversampling).
- **Oversampling**: fattore del soft clip e del rilevamento true peak (4× minimo). Cambia la latenza. Senza soft
  clip serve solo a passare al rilevamento 8×: per il true peak 1× è già sovracampionato 4×.
- **Release Style**: Mode (quello del modo), Clean (poca distorsione), Smooth (lento, senza pompaggio), Punchy
  (recupero rapido dopo i picchi), Dense (denso e forte, più distorsione sui bassi).

## Globali (striscia ADVANCED, due righe)
SC Source (interna o sidechain esterna) e **Stereo** (L/R, oppure **M/S**: mid e side rilevati e trattati
separatamente), Link (detector di gate ed expander tra i canali), SC HPF/LPF, **Key EQ** (filtro a campana sul solo
segnale di detection: frequenza, guadagno, Q; per esempio −12 dB a 100 Hz per non aprire sulle botte delle plosive),
SC LISTEN, detector di gate ed expander, Lookahead di gate/expander; Floor Mode (Auto, Hold, Manual) e Coordination
(Coordinated: vince l'attenuazione più profonda e le code proteggono anche dall'expander; Serial: le attenuazioni si
sommano), Manual Floor, Gate Floor, Adapt Rel, **Latency** (Standard, Compact, Compact TP, Zero; vedi Latenza) con **FIXED**,
**SAFE OUTPUT**, Auto Amount.

## Bypass a loudness allineata e delta
Con **MATCH** attivo, il BYPASS suona il segnale originale alla loudness di quello elaborato (loudness gated degli
ultimi 10 s), così il confronto non viene ingannato dal livello. **DELTA** fa ascoltare la differenza (allineata nel
tempo): Gate+Exp (ciò che tolgono gate ed expander), Limiter (ciò che tolgono limiter e soft clip), All. Entrambi sono
impostazioni di ascolto e non vengono salvati nei preset. Dalla v0.3, in true peak il delta del limiter non contiene
più la risposta di fase della band guard: senza riduzione è silenzioso.

## A/B e morph
A/B passa tra due impostazioni complete. Il cursore **A ↔ B** interpola le impostazioni continue tra i due slot
(scelte e interruttori seguono lo slot più vicino); entrambi gli slot restano intatti: le modifiche fatte a metà di un
morph sono temporanee, per modificare uno slot portare il cursore all'estremo. Premendo A/B durante un morph si salta
allo slot più lontano.

## Preset
164 preset di fabbrica in 12 categorie, con descrizione, sorgente prevista, comportamento atteso e limiti (menu `...`
→ "About this preset"). I preset utente vanno in `Documenti/ZYGOTE GATE/Presets/User`. **Export user presets / Export
all presets** scrive un unico file `.zgbundle`; **Import presets or bundle** accetta bundle o singoli preset (un nome
già presente viene importato come "... (imported)", le voci non valide vengono saltate e segnalate). I preset non
cambiano le impostazioni di ascolto né, con una sola eccezione, la latenza della sessione.

L'eccezione è la categoria **Neural** (v0.4): i suoi dodici preset accendono la rete e ne scelgono la latenza. Passando a un preset che non la prevede tutto torna com'era prima (rete spenta, se era
spenta), a meno che nel frattempo qualcuno non abbia mosso OFF / LIVE / STUDIO a mano: allora comanda lui. Un preset utente salvato con la rete accesa la riaccende.

| Preset | Rete | Range | Per |
|---|---|---|---|
| Neural Vocal Tracking | LIVE 2,7 ms (128 campioni in tutto a 48 kHz) | 18 dB | registrare ascoltandosi in cuffia |
| Neural Zero Latency | LIVE 0 ms (0 campioni in tutto) | 15 dB | monitoraggio senza alcun ritardo |
| Neural Stage Vocal | LIVE 1,3 ms (64 campioni in tutto) | 24 dB | palco e sala prove: la band scende fra una frase e l'altra |
| Neural Streaming Voice | LIVE 10,7 ms | 40 dB, con il GATE dietro | tastiera, mouse, ventole; picchi a −1 dBTP |
| Neural Studio Vocal | STUDIO 43 ms | 24 dB | voce cantata nel mix |
| Neural Podcast | STUDIO 43 ms | 30 dB, con il GATE dietro | parlato finito, picchi a −1 dBTP |
| Neural Audiobook | STUDIO 43 ms | 20 dB, respiri bassi | letture lunghe, picchi sotto −3 dBTP |
| Neural Noisy Location | STUDIO 85 ms | 60 dB, con il GATE dietro | registrazioni quasi perse |
| Neural Room Tone Dialogue | STUDIO 43 ms | 10 dB | dialoghi che devono legare con altre riprese |
| Neural Whisper and ASMR | STUDIO 43 ms | 20 dB, soglie morbide | sussurri e voce pianissimo |
| Neural Screams and High Notes | STUDIO 43 ms | 9 dB, soglie molto aperte | urli, fischio, soprani, bambini |
| Neural Pauses Only | STUDIO 43 ms | 30 dB, solo nelle pause | la voce passa com'è |

I tre preset per il monitoraggio (tracking, zero latency, stage) scelgono anche la modalità di latenza **Zero**, perché in Standard la latenza del limiter resta riservata anche quando è spento.

## AUTO
Misura noise floor e confidenza, livello di programma, picchi (95° percentile) e densità dei transienti, poi regola
soglia/range/isteresi del gate, offset/range dell'expander, drive e transient awareness del limiter. Agisce solo con
confidenza sufficiente, con isteresi; un controllo mosso a mano non viene più toccato finché non si usa APPLY
RECOMMENDED.

## Latenza
- **Standard**: lookahead del gate + latenza del limiter, costante quando si accendono o spengono i moduli, il true
  peak o il soft clip. Preset Podcast: 216 campioni a 48 kHz (4.5 ms; v0.2: 255), 243 a 44.1 kHz (5.5 ms), 335 a
  96 kHz (3.5 ms; v0.2: 399).
- **Compact**: il limiter (solo sample peak) condivide il lookahead del gate: la latenza è la maggiore delle due
  invece della somma (72 campioni a 48 kHz con 1.5 ms).
- **Compact TP** (v0.3): come Compact, con rilevamento true peak e verifica del segnale finale: 144 campioni a
  48 kHz (3.0 ms) con il preset Podcast, true peak garantito come in Standard. Per il monitoraggio a bassa latenza
  di un'uscita che deve rispettare il ceiling true peak.
- **Zero**: nessun lookahead, 0 campioni (per registrare o suonare dal vivo; il gate apre senza anticipo).
- **FIXED**: riporta sempre la latenza massima possibile, così cambiare lookahead, oversampling o modalità non
  costringe l'host a riallineare la sessione.
Un cambio di latenza silenzia l'uscita per pochi millisecondi (dissolvenze di 5 ms).

## Uscita sicura
Con **SAFE OUTPUT** (default) il guadagno d'uscita positivo viene applicato prima del limiter: il ceiling regge sempre.
Spento, il guadagno d'uscita è dopo il limiter come in v0.1 e un valore sopra 0 dB sposta il picco oltre il ceiling
(avviso nella riga di stato).

## Limiti noti
- A Voice 0 % il gate non separa voce e rumore oltre ciò che livello e statistiche consentono; Voice Focus separa
  per sonorità, quindi non distingue la voce da altre voci (brusio, dialoghi in sottofondo) né da strumenti intonati,
  e il parlato sussurrato è trattato come rumore.
- La band guard toglie il contenuto oltre la banda audio in modalità true peak e aggiunge un piccolo ritardo di
  gruppo alle basse frequenze (0.27 campioni a 44.1 kHz, 12.3 µs a 48 kHz: irrilevante per l'ascolto, visibile in un
  null test con il segnale originale).
- Senza pause il noise floor non è osservabile: in un programma continuo la stima resta bassa (sicura) finché non
  arriva una pausa.
- Le misure usano registrazioni reali (parlato PTDB-TUG, canto VocalSet) con rumore aggiunto; gli ascolti in cieco
  non sono ancora stati svolti. Il carico della rete sul processore non è ancora stato misurato.
