# ZYGOTE GATE — La rete neurale: formulazione, architettura, addestramento

Documento di progetto della parte neurale (dalla v0.4). Codice: `ML/zgml/` (addestramento, Python + CUDA) e
`Source/DSP/Neural/` (plug-in, C++). Dati e licenze: [NEURAL_DATA.md](NEURAL_DATA.md). La rete è **facoltativa**: spenta,
ogni campione è identico alla v0.3.0 e la CPU spesa è zero.

Legenda: **[letteratura]** risultato pubblicato, con fonte in fondo; **[originale]** formulazione nostra, che non abbiamo
trovato altrove nella ricerca di dicembre 2026 (non è una prova che non esista); **[misurato]** numero verificato qui.

## 1. L'idea: la rete non fa suono, regola le soglie

Un gate a ginocchio morbido è una funzione logistica del livello in decibel:

$$G=\sigma\big(s\,(L-\theta)\big),\qquad \sigma(x)=\frac{1}{1+e^{-x}}$$

con soglia $\theta$ e pendenza $s$ (il *ratio*). Il miglior guadagno per una voce di potenza $S$ dentro un rumore di potenza $N$ è
il filtro di Wiener:

$$G^\star=\frac{S}{S+N}=\sigma\!\left(\ln\frac{S}{N}\right)$$

È **la stessa curva**: il suo argomento è il logaritmo del rapporto segnale/rumore. Quindi una rete non deve inventare un segnale, le basta
rispondere nei termini di un gate, banda per banda: dove sta la soglia, quanto è ripida la curva, quanto in fretta chiude.
**[originale]**

Che cosa ne segue:

- **Reattività.** La rete ragiona ogni 5,3 ms; i 32 gate sono DSP e seguono il suono ogni 2,7 ms. L'attacco di una parola supera la soglia
  e apre il gate senza aspettare la rete.
- **Manopole vere.** *Range* è il guadagno a gate chiuso; *Sensitivity* somma una costante all'argomento della logistica, cioè sposta
  tutte le soglie di altrettanti decibel. Con una perdita logistica l'uscita è una stima di probabilità, e cambiare il costo relativo di
  "voce persa" e "rumore rimasto" equivale proprio a sommare una costante: una sola rete copre tutti i compromessi.
- **Nessuna invenzione.** Il suono in uscita è sempre quello in ingresso moltiplicato per un guadagno (in STUDIO anche filtrato su 3 × 3 punti
  vicini). La rete non può aggiungere parole.

## 2. Le memorie sono rivelatori di inviluppo

Tutta la memoria della rete è fatta di una sola cella, la **cella balistica** **[originale]**:

$$e_t=v_t-h_{t-1},\qquad z_t=\sigma(g_t+\kappa\,e_t),\qquad h_t=h_{t-1}+z_t\,e_t$$

L'innovazione $e_t$ decide quanto viene accolta. Con un solo parametro $\kappa$ la stessa formula contiene i rivelatori del DSP dinamico:

| $\kappa$ | $g_t$ | Che cos'è |
|---|---|---|
| 0 | costante | media esponenziale (rivelatore RMS) |
| 0 | comandato dalla rete | media ricorsiva pesata dalla presenza di voce (stima del rumore di Gerkmann e Hendriks) |
| > 0 | costante | rivelatore di picco: attacco rapido, rilascio lento |
| < 0 | costante | pavimento di rumore: scende subito, sale piano (come le *minimum statistics* di Martin) |
| qualsiasi | $\to-\infty$ | hold |

Proprietà, dimostrabili in una riga ciascuna:

1. **Stabilità.** $h_t$ sta sempre fra $h_{t-1}$ e $v_t$, quindi $|h_t|\le\max(|h_0|,\max|v|)$ per qualunque peso.
2. **Equivarianza al livello.** Se $v$ e $h_0$ crescono di $c$, anche $h$ cresce di $c$. I livelli entrano nella rete soltanto come
   differenze $L-h$: **il volume della registrazione non può influenzarla**, per costruzione e non per addestramento. [misurato: +30 dB, errore
   massimo 5·10⁻⁶ con pesi casuali]
3. **Gradiente esatto e locale.** $\partial h_t/\partial v_t=z_t+\kappa\,e_t z_t(1-z_t)$ e $\partial h_t/\partial h_{t-1}=1-\partial h_t/\partial v_t$.
4. **Nessun legame fra celle.** Ogni cella dipende solo da sé stessa nel tempo: è ciò che rende veloce l'addestramento (sezione 8).

Per i livelli in decibel l'innovazione dentro la sigmoide è limitata a ±12 dB, altrimenti un pavimento non seguirebbe mai un rumore salito
di 20 dB.

La famiglia dei ricorrenti "diagonali" è nota **[letteratura]** (SRU, minGRU, RG-LRU); il termine $\kappa e_t$, che la fa coincidere con
attacco e rilascio, è nostro.

## 3. Che cosa sente (`front.py`, `NeuralNet::hop`)

48 kHz, un hop ogni 128 campioni. Due trasformate dei campioni più nuovi:

| | Finestra | Serve a |
|---|---|---|
| lunga | 1024 campioni (47 Hz per riga) | bande basse, armoniche, altezza |
| corta | 256 campioni | bande alte: consonanti e attacchi |

Le finestre salgono piano e scendono in 64 campioni, così il suono appena arrivato conta subito. (Accorciare la discesa costa perdita spettrale:
con 64 campioni un tono a 200 Hz arriva a −73 dB a 3 kHz e a −106 dB a 20 kHz [misurato].)

32 bande distanti 1,35 ERB. Ingressi, tutti differenze: livello contro 8 tracciatori per banda (3 medie, 2 picchi, 3 pavimenti); livello
degli ultimi due hop contro la finestra lunga; banda contro totale; 128 righe sotto i 6 kHz contro la media delle vicine (le armoniche); correlazione ai
periodi di 75-800 Hz (l'altezza).

Frequenze diverse: a 88,2-192 kHz le lunghezze si moltiplicano per 2 o 4, le bande restano in hertz. Dopo un silenzio digitale il livello delle
finestre non ancora piene viene corretto per la parte mancante, e durante il silenzio la rete dorme e conserva ciò che sa.

## 4. Il tronco (`blocks.py`, `NeuralNet::block`)

32 gettoni di banda e 4 per l'intero spettro, 64 canali, 3 blocchi. Ogni blocco aggiunge al flusso residuo tre termini:

1. **tempo**: $x \mathrel{+}= \mathrm{celle}(\bar x W_i)\,W_o$, con $\bar x$ il gettone a potenza unitaria;
2. **bande**: $x \mathrel{+}= \big(\mathrm{relu}(\bar x^\top A_1+a)\,A_2\big)^\top$, le stesse matrici per tutti i canali;
3. **gettoni**: $x \mathrel{+}= \mathrm{relu}(\bar x M_1+m)\,M_2$, le stesse matrici per tutte le bande.

Condividere i pesi fra le bande è ciò che rende bastante una rete piccola: ogni istante fornisce 32 esempi invece di uno **[letteratura]**
(FastEnhancer, TF-Refiner, GTCRN usano lo stesso principio). In tutto **145 133 pesi**, circa 0,77 G moltiplicazioni al secondo nel tronco.

Fra un blocco e l'altro 4 tracciatori per banda **comandati dalla rete**: il loro $g_t$ dipende da ciò che i blocchi precedenti hanno capito.
È l'algoritmo EM ricorsivo della riduzione del rumore, srotolato: stima di chi parla (E), aggiornamento dei livelli di voce e rumore (M), di nuovo.
**[originale nella forma]**

## 5. Le uscite

**LIVE** — 32 gate. Per ogni banda la rete dà un livello di riferimento $r$ (media pesata dei livelli tenuti dai 16 tracciatori), uno scostamento $q$,
una pendenza $s$ e una velocità di rilascio; il gate calcola a ogni hop $\ell=q+s\,(L-r)$ e lo leviga con una cella balistica
che apre più in fretta di quanto chiuda. La stessa passata del tronco alimenta **quattro anticipi insieme** (0 / 2,7 / 5,3 / 10,7 ms):
un addestramento, quattro latenze, e chi vede più futuro fa da guida al tronco di chi ne vede meno.

**STUDIO** — un gate per ogni riga (23 Hz) fino a 8 kHz e per banda sopra. Una piccola rete, uguale per tutte le righe, confronta la riga con
4 pavimenti propri, con i vicini in tempo e frequenza e con il contesto del tronco. Dove il gate è mezzo aperto si aggiunge un filtro complesso
su 3 frame × 3 righe:

$$Y=G\,X+4G(1-G)\sum_{i,j}c_{ij}\,X_{t+i,k+j}$$

Il fattore $4G(1-G)$ vale zero a gate aperto e a gate chiuso: **una voce pulita passa intatta** **[originale]**. Il filtro profondo è di Mack e Habets
e di Schröter et al.; TF-Refiner misura 0,24 PESQ di vantaggio rispetto alla mappatura diretta **[letteratura]**.

**Presenza** — probabilità di voce e di respiro. Alimentano *Under Voice* (ridurre il rumore anche sotto la voce, o solo nelle pause), *Breaths*
e la Voice Focus del gate DSP.

| Modalità | Latenza a 48 kHz | Come |
|---|---|---|
| LIVE | **0** / 128 / 256 / 512 campioni | filtro a fase minima; l'anticipo è un ritardo dell'audio |
| STUDIO | 2048 / 4096 campioni (42,7 / 85,3 ms) | finestra di 32 ms + 10,7 / 53 ms di futuro |

## 6. Da guadagni a suono senza ritardo (`shape.py`, `ShapeFilter`)

A ogni hop i 32 guadagni diventano un filtro FIR **a fase minima** di 512 prese: logaritmo del modulo, cepstrum, ripiegamento sul lato causale,
esponenziale. Fra tutti i filtri causali con quel modulo è quello che rilascia prima l'energia; [misurato: 96 % entro 1 ms].
Con tutti i guadagni a uno il logaritmo è zero, il cepstrum è zero e il filtro è **esattamente** un impulso: a gate aperti i campioni passano
identici bit per bit. Il metodo della rete più fase minima è pubblicato (2409.18239) **[letteratura]**.

L'addestramento passa **attraverso questo stesso filtro**, dissolvenze comprese: accorciare il filtro dopo l'addestramento costa 0,27-0,30 PESQ
(Zheng et al.) **[letteratura]**.

## 7. Che cosa impara (`judge.py`)

| Termine | Forma | Perché |
|---|---|---|
| gate | perdita logistica sulla quota di voce, pesata con la loudness (potenza 0,3) | punteggio *proprio*: è minima alla quota vera |
| suono | spettro compresso, esponente 0,3; voce mancante contata doppia | la migliore delle perdite semplici in due studi |
| presenza | logistica | |

Il danno alla voce conta 1,42 volte il rumore residuo: è il rapporto dei pesi nei voti ITU-T P.835 (0,644 / 0,452). **Mai il PESQ**, né come perdita né per scegliere i
pesi: una rete addestrata su di esso arriva a 3,82 e gli esperti la votano la peggiore.

**Scene** (`scenes.py`): voce o canto (28 %), con respiri, pause, stanze, sussurri, robot, due persone, microfono sovraccarico; rumori registrati e
generati (ronzii, fischi, clic, colpi, musica dalle cuffie, brusio), rapporto fra −3 e 45 dB, una scena su dodici quasi pulita, una su venticinque senza
nessuno. Le registrazioni "pulite" hanno anch'esse un fondo (rimbombo, ronzio, fruscio): lasciato nel bersaglio insegnerebbe al
gate a restare aperto nelle pause. Viene tolto prima dell'addestramento, registrazione per registrazione (`prepare.py`): nelle pause di VCTK il fondo passa da −51
a −103 dBFS, le frasi cambiano di 0,02 dB. Provenienza e quote dei dati: [NEURAL_DATA.md](NEURAL_DATA.md).

**Partenza da un gate che funziona.** Le matrici d'uscita valgono zero e i tracciatori hanno le costanti di tempo del DSP: prima dell'addestramento la rete è già
un gate spettrale con pavimento lento. L'addestramento lo migliora, non lo riscopre. **[originale nella forma]**

## 8. Perché l'addestramento è veloce

Su una scheda grafica le moltiplicazioni di una rete piccola costano poco; costano il ciclo nel tempo e ogni passata separata sulla memoria.

| Scelta | Effetto misurato sulla RTX 2060 |
|---|---|
| Ciclo temporale in un solo kernel CUDA (compilato a runtime), un thread per cella | 51 M aggiornamenti: 2,4 ms avanti + 4,4 ms indietro in 16 bit; una GRU cuDNN della stessa forma, moltiplicazioni comprese, 75 + 460 ms |
| Blocco con gradiente scritto a mano, sul posto, corsie da 16 byte | da 1,3 a 4,4 TFLOP/s effettivi |
| Generatori di scene in kernel singoli | da 258 a 46 ms per 64 s di audio |
| Muon a blocchi in 32 bit (quello di PyTorch usa bf16, emulato su questa scheda) | nessuna sincronizzazione con il processore |
| Una passata del tronco per sei uscite (4 anticipi, STUDIO, presenza) | sei compiti al costo di uno |

Il tempo complessivo di un passo e la durata proposta sono nella sezione 10.

Regole di convivenza, dentro il programma: non parte se un altro programma sta calcolando sulla scheda; non usa più di tre quarti della
memoria; si ferma con il file `ML/runs/stop` e riprende da dov'era; si interrompe da solo se a un quinto del tempo non ha imparato nulla.

## 9. Verifiche

| Che cosa | Risultato |
|---|---|
| Ogni kernel contro la versione di riferimento a 64 bit | errore ≤ 3·10⁻⁶ in 32 bit |
| Blocco fuso, tutti i gradienti | ≤ 6·10⁻⁷ in 32 bit |
| Rete intera, scheda contro processore | uscite e gradienti ≤ 2·10⁻⁶ in 32 bit, ≤ 6·10⁻³ in 16 bit |
| Causalità | cambiare il futuro non cambia nulla di già risposto (differenza 0) |
| Motore C++ contro Python a 64 bit | LIVE e STUDIO: suono ≤ 2·10⁻⁷, soglie ≤ 2·10⁻⁵ |
| Latenza | esatta in ogni modalità; bypass allineato al campione |
| Rete spenta | processore identico bit per bit alla v0.3.0: 504 render su 504 (tutti i preset e tutte le modalità di latenza a 44,1, 48 e 96 kHz) |
| La macchina impara | perdita −63 % in 15 passi su una scena sintetica minuscola, sul processore |
| Prova generale | avvio, passi, controlli, salvataggio e ripresa in un processo nuovo, con tasso di apprendimento zero |

Test: `ML/tests/*.py`, `Tests/Unit/NeuralTests.cpp` (vettori in `Tests/Data`, da `python -m zgml.export --test`).

## 10. Piano di addestramento

L'addestramento parte **solo** dopo il consenso del proprietario, ogni volta. I dati sono pronti dal 23 dicembre 2026 ([NEURAL_DATA.md](NEURAL_DATA.md)); si attende il suo ordine.

| Fase | Minuti | Che cosa |
|---|---|---|
| Controllo | 1 | `python -m zgml.speed`: tempo vero di un passo e memoria, con lotti normali e scene lunghe, senza imparare nulla |
| Confronti | 12 | 5 corse da 2,4 minuti: Muon o solo AdamW, due tassi, 3 o 4 blocchi; vince chi ha la perdita di controllo più bassa a parità di tempo |
| Addestramento | 60 | una rete, tutte le latenze; ultimi 10 minuti su scene da 32 s |
| Verifica | – | motore C++ con i pesi veri, su voci, rumori e stanze mai sentiti; confronto con il gate DSP e con i prodotti installati |

Comando: `python -m zgml.train --minutes 60 --name gate --wait 240`.

**Il tempo è fissato dall'orologio**, quindi 60 minuti restano 60 minuti: ciò che dipende dalla scheda è quante scene si vedono. Il tronco, misurato a scheda libera, elabora
64 s di audio in 67 ms (965 volte il tempo reale, avanti e indietro). Il passo intero, con scene, uscite e perdita, è **stimato** fra 150 e 220 ms: da 290 a 430 ore di
scene nuove in un'ora. Va misurato a scheda libera (il 23 dicembre la usavano altri addestramenti). Per confronto, TF-Refiner dichiara 400 000 passi da 2 × 2 s, circa 440 ore di audio.

Che cosa farebbe fallire il piano, e come ce ne accorgiamo:

- la rete non supera il gate DSP di partenza: il programma si ferma da solo a un quinto del tempo;
- buona sulle scene di addestramento e non sul resto: i controlli usano solo voci, cantanti, rumori e stanze mai presenti;
- rovina le voci pulite, il canto, i sussurri: scene apposite nella verifica;
- peggiore di un concorrente in qualche misura: si riporta, non si nasconde. La rete entra come consigliata solo dove è migliore del DSP.

## 11. Limiti dichiarati

- **Latenza.** Zero campioni è il minimo possibile, ma non è un primato: un prodotto in commercio dichiara già latenza aggiunta zero. Gli isolatori vocali con una latenza
  pubblicata stanno fra meno di 10 e 85 ms; i gate neurali trovati nella ricerca fra 80 e 750 ms.
- A latenza zero i primi 2-5 ms di un suono nuovo non si possono giudicare: un clic isolato può passare in parte.
- La rete conosce voci, parlate e cantate. Strumenti e batteria per lei sono rumore: lì si usa il gate DSP.
- Nessuna misura contro i concorrenti finché la rete non è addestrata. Nessuna affermazione di superiorità senza misure e ascolti.

## Fonti principali

| Tema | Fonte |
|---|---|
| Latenza contro qualità | Wu, Braun 2024, https://arxiv.org/html/2409.10358 |
| Fase minima dalla rete | https://arxiv.org/html/2409.18239v2 |
| Addestrare attraverso il filtro corto | Zheng et al., https://ar5iv.labs.arxiv.org/html/2202.06764 |
| Perdita compressa | Braun, Tashev, https://ar5iv.labs.arxiv.org/html/2009.12286 ; Loud-loss, https://arxiv.org/html/2511.05945v1 |
| Voce tolta contata di più | Eskimez et al., https://ar5iv.labs.arxiv.org/html/2110.09625 |
| Pesi voce / rumore | https://ar5iv.labs.arxiv.org/html/2010.13200 |
| Perché non il PESQ | https://ar5iv.labs.arxiv.org/html/2406.03460 |
| Attenuazione preferita (mediana 8 dB, un terzo o più vuole il massimo) | Houben 2023, https://pmc.ncbi.nlm.nih.gov/articles/PMC10666719/ |
| Scene lunghe: +0,12 PESQ, +2 dB | https://arxiv.org/html/2512.16420v2 |
| Canto: le reti addestrate sul parlato peggiorano | https://arxiv.org/html/2509.20969v1 |
| Ricorrenti diagonali | SRU https://ar5iv.labs.arxiv.org/html/1709.02755 ; minGRU https://arxiv.org/html/2410.01201v3 ; Griffin https://arxiv.org/html/2402.19427 |
| Reti efficienti recenti | FastEnhancer https://arxiv.org/html/2509.21867 ; TF-Refiner https://arxiv.org/html/2609.29463 |
| Muon | https://kellerjordan.github.io/posts/muon/ |

I numeri della letteratura vengono da una lettura assistita delle pagine: prima di citarli altrove vanno ricontrollati sull'originale.
