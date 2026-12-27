# ZYGOTE GATE — La rete neurale: formulazione, architettura, addestramento

Documento di progetto della parte neurale (dalla v0.4). Codice: `ML/zgml/` (addestramento, Python + CUDA) e
`Source/DSP/Neural/` (plug-in, C++). Dati e licenze: [NEURAL_DATA.md](NEURAL_DATA.md). La rete è **facoltativa**: spenta,
ogni campione è identico alla v0.3.0 e la CPU spesa è zero.

Versione 2 (23 dicembre 2026): corretta prima di qualunque addestramento, dopo una revisione indipendente, un esame su materiale mai sentito e la misura di ciò che
la struttura potrebbe fare al massimo (sezione 9). Il motore C++ della versione 2 esegue ogni combinazione di parti che le prove pilota possono scegliere, e dà lo stesso suono del codice di
addestramento entro 2·10⁻⁷.

Legenda: **[letteratura]** risultato pubblicato, con fonte in fondo; **[originale]** formulazione nostra, che non abbiamo
trovato altrove nella ricerca di dicembre 2026 (non è una prova che non esista); **[misurato]** numero verificato qui.

## 1. L'idea: la rete non fa suono, regola le soglie

Un gate a ginocchio morbido è una funzione logistica del livello in decibel:

$$q=\sigma\big(s\,(L-\theta)\big),\qquad \sigma(x)=\frac{1}{1+e^{-x}}$$

con soglia $\theta$ e pendenza $s$ (il *ratio*). La quota di voce in una banda, con voce di potenza $S$ e rumore di potenza $N$, è

$$q^\star=\frac{S}{S+N}=\sigma\!\left(\ln\frac{S}{N}\right)$$

È **la stessa curva**: il suo argomento è il logaritmo del rapporto segnale/rumore. Quindi una rete non deve inventare un segnale, le basta
rispondere nei termini di un gate, banda per banda: dove sta la soglia, quanto è ripida la curva, quanto in fretta chiude.

**Dalla quota al guadagno.** Il guadagno è una potenza della quota, $G=q^{\eta}$, con $\eta$ imparato per ogni banda. $\eta=1$ è il filtro di Wiener: minimo errore della forma
d'onda. $\eta=\tfrac12$ ridà alla voce il suo livello. La versione 1 usava $\eta=1$ e due perdite che si contraddicevano: a −10 dB una voleva −18 dB di guadagno, l'altra −9,5. Con
$\eta$ libero la quota resta una probabilità e il suono è libero di essere ciò che l'orecchio preferisce.

**Precedente.** Una rete che comanda 27 espansori per banda è stata pubblicata nel 2023 (Steinmetz et al., 2310.11364) **[letteratura]**; nell'ascolto pareggia con una rete da 83 milioni di pesi.
L'idea di far regolare a una rete le soglie non è quindi nuova; di nostro restano la cella balistica, il filtro della sezione 6 e l'uso della quota come unica risposta per tutte le latenze.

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

**Inizio.** Un rilevatore che nasce da un solo istante di suono sbaglia di 5-10 dB, e un fondo lento se ne ricorda per dieci secondi: due esportazioni partite a 5 ms di distanza differivano di −10 dB
nel primo secondo. Per i primi 24 passi (128 ms) ogni rilevatore prende almeno $1/(t+1)$ dell'innovazione, cioè la media di ciò che ha sentito: ora −42 dB nel primo secondo, −90 dopo cinque.

**Montaggi.** Un fondo cade in un istante e risale in dieci secondi: una clip che sfuma lo porta con sé, e il rumore della clip seguente passerebbe per voce. Nel silenzio digitale la rete dorme; quando il
suono torna, ogni fondo ($\kappa<0$) riceve indietro il valore più alto dei 2 s precedenti, mai sopra il livello del momento, e lo tiene per 2 s (`FloorMemory`).

**Limiti.** Dentro la sigmoide l'innovazione è limitata: ±4 dB per i livelli; da −1 a +4 per i gate, che lavorano sul logaritmo delle probabilità. Nella versione 1 il limite era ±12 per
tutti, e i gate LIVE restavano aperti dopo la voce: più dovevano scendere, più lentamente scendevano. Trovato dalla revisione: a 30 dB sul rumore, aperti ancora un secondo dopo l'ultima
parola. Per lo stesso motivo un rivelatore di picco da 0,15 s impiegava 12 s per scendere di 20 dB.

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

**Tempi.** Il filtro di un hop è raggiunto alla fine dell'hop: il fotogramma che ne dice il guadagno deve avere lì il centro della finestra, cioè finire 2 hop dopo per le bande basse (finestra
lunga) e 1 hop dopo per le alte. La versione 1 metteva 0 per le alte: ogni gate sopra i 2 kHz avrebbe imparato ad aprirsi 2,7 ms in ritardo, proprio sulle consonanti.

32 bande distanti 1,35 ERB. Ingressi, tutti differenze: livello contro 8 tracciatori per banda (3 medie, 2 picchi, 3 pavimenti); livello
degli ultimi due hop contro la finestra lunga; banda contro totale; 128 righe sotto i 6 kHz contro la media delle vicine (le armoniche); correlazione ai
periodi di 75-800 Hz (l'altezza), calcolata su 2048 punti: su 1024 si ripiegava e le voci sotto i 94 Hz apparivano a 97.

Frequenze diverse: a 88,2-192 kHz le lunghezze si moltiplicano per 2 o 4. **44,1 kHz (e 88,2, 176,4) è sentito come un 48 kHz che corre l'8,8 % più in fretta**: stessi campioni, stessi gate, bit per bit.
In addestramento sei brani di voce su dieci corrono fra 0,83 e 1,2 volte la velocità vera, quindi la rete conosce già quel suono. Bande in hertz veri contraddirebbero le righe, che si contano: alla sesta
armonica di una voce lo scarto è mezza armonica, un caso mai visto in addestramento. Dopo un silenzio digitale il livello delle
finestre non ancora piene viene corretto per la parte mancante, e durante il silenzio la rete dorme e conserva ciò che sa.

## 4. Il tronco (`blocks.py`, `NeuralNet::part`)

32 gettoni di banda e 4 per l'intero spettro, 64 canali (128 costano 3,5 volte il calcolo e nelle prove, a pari tempo, non erano migliori), 3 blocchi. Ogni gettone di banda vede anche le 8 righe dello spettro intorno al proprio centro. Ogni blocco aggiunge al flusso residuo tre termini:

1. **tempo**: $x \mathrel{+}= \mathrm{celle}(\bar x W_i)\,W_o$, con $\bar x$ il gettone a potenza unitaria;
2. **bande**: $x \mathrel{+}= \big(\mathrm{relu}(\bar x^\top A_1+a)\,A_2\big)^\top$, le stesse matrici per tutti i canali;
3. **gettoni**: $x \mathrel{+}= \mathrm{relu}(\bar x M_1+m)\,M_2$, le stesse matrici per tutte le bande.

Condividere i pesi fra le bande è ciò che rende bastante una rete piccola: ogni istante fornisce 32 esempi invece di uno **[letteratura]**
(FastEnhancer, TF-Refiner, GTCRN usano lo stesso principio). Con 64 canali circa 0,77 G moltiplicazioni al secondo nel tronco.

**Memoria.** Un lotto da 8 scene di 8 s non stava nella scheda: di ciò che serve al gradiente, sei parti su dieci sono prodotti delle altre quattro e ora si ricalcolano (`LEAN`). Misurato: da 5,3 a
3,7 GB con 64 canali.

**Volume dei canali.** Fra un blocco e l'altro i 4 gettoni dello spettro intero alzano e abbassano ogni canale di tutte le bande, e ogni banda ha un guadagno e uno scostamento propri. In reti simili vale
da +0,04 a +0,10 PESQ per l'1,5 % di calcolo **[letteratura]** (GTCRN, UL-UNAS). **Le prove l'hanno tolto**: qui peggiora il voto di 0,010, due volte e mezzo il caso. Il motore lo sa ancora eseguire.

Fra un blocco e l'altro 4 tracciatori per banda **comandati dalla rete**: il loro $g_t$ dipende da ciò che i blocchi precedenti hanno capito.
È l'algoritmo EM ricorsivo della riduzione del rumore, srotolato: stima di chi parla (E), aggiornamento dei livelli di voce e rumore (M), di nuovo.
**[originale nella forma]**

## 5. Le uscite

**LIVE** — 32 gate. Per ogni banda la rete dà un livello di riferimento $r$ (media pesata dei livelli tenuti dai 16 tracciatori), uno scostamento $q$,
una pendenza $s$ e una velocità di rilascio; il gate calcola a ogni hop $\ell=q+s\,(L-r)$ e lo leviga con una cella balistica
che apre più in fretta di quanto chiuda. La stessa passata del tronco alimenta **quattro anticipi insieme** (0 / 2,7 / 5,3 / 10,7 ms):
un addestramento, quattro latenze, e chi vede più futuro fa da guida al tronco di chi ne vede meno.

**STUDIO** — prima altri 2 blocchi, uno ogni 10,7 ms (LIVE non li paga), poi un gate per ogni riga (23 Hz) fino a 8 kHz e per banda sopra. Una piccola rete, uguale per tutte le righe, confronta la riga con
4 pavimenti propri, con i vicini in tempo e frequenza e con il contesto del tronco. Dove il gate è mezzo aperto si aggiunge un filtro complesso
su 3 frame × 3 righe:

$$Y=q^{\eta}\,X+4q(1-q)\sum_{i,j}c_{ij}\,X_{t+i,k+j}$$

Il fattore $4q(1-q)$ vale zero a gate aperto e a gate chiuso: **una voce pulita passa intatta** **[originale]**. Il filtro profondo è di Mack e Habets
e di Schröter et al.; TF-Refiner misura 0,24 PESQ di vantaggio rispetto alla mappatura diretta **[letteratura]**.

**Presenza** — probabilità di voce e di respiro. Alimentano *Under Voice* (ridurre il rumore anche sotto la voce, o solo nelle pause), *Breaths*
e la Voice Focus del gate DSP.

| Modalità | Latenza a 48 kHz | Come |
|---|---|---|
| LIVE | **0** / 64 / 128 / 256 / 512 campioni | un filtro per hop; la latenza compra futuro **e** fase (sezione 6). Per 64 campioni non serve una testa propria: si usa la media fra quelle di 0 e 128 |
| STUDIO | 2048 / 4096 campioni (42,7 / 85,3 ms) | finestra di 32 ms + 10,7 / 53 ms di futuro |

## 6. Da guadagni a suono: la fase si compra con la latenza (`shape.py`)

A ogni hop i guadagni diventano un filtro FIR. A latenza zero un filtro con quel modulo deve essere **a fase minima**, e la sua fase segue il logaritmo dei guadagni: quando i gate fra le armoniche di
un cantante si aprono e si chiudono, le armoniche che passano vengono scosse. Misurato con guadagni **perfetti**: l'errore sta solo 8-10 dB sotto la voce, peggio del rumore tolto. Nessun
addestramento può rimediare.

Pochi campioni di ritardo bastano. Con $c_n$ il cepstrum di $\ln G$ e un ritardo di $d$ campioni **[originale nella forma, per gate neurali]**:

$$\ln H=c_0+\sum_{n\ge1}c_n\big[(1+\beta_n)z^{-n}+(1-\beta_n)z^{n}\big],\qquad \beta_n=\min\!\big(1,(n/d)^2\big)$$

Il modulo è **esattamente** $G$ per ogni $\beta$: le ondulazioni che richiedono meno di $d$ campioni hanno fase zero, le altre fase minima. Con $d=0$ è il filtro a fase minima; con tutti i guadagni a uno
è esattamente un impulso, e i campioni passano identici bit per bit.

| Ritardo | Voce sopra l'errore, con guadagni perfetti | |
|---|---|---|
| 0 | 10,0 dB | fase minima |
| **1,3 ms** | **20,1 dB** | mezzo hop basta quasi: la modalità con più qualità per millisecondo |
| 2,7 ms | 22,5 dB | da qui in poi si guadagna poco |
| 10,7 ms | circa 1 dB in più | |

(11 scene dell'esame.) Il filtro di Wiener causale, ottimo per l'errore quadratico, a latenza zero lascia passare metà del rumore; da 2,7 ms equivale a questo.

L'addestramento passa **attraverso questo stesso filtro**, dissolvenze comprese: accorciare il filtro dopo l'addestramento costa 0,27-0,30 PESQ
(Zheng et al.) **[letteratura]**.

## 7. Che cosa impara (`judge.py`)

| Termine | Forma | Perché |
|---|---|---|
| gate | perdita logistica sulla quota di voce, pesata con la loudness (potenza 0,3) | punteggio *proprio*; con la voce che pesa 1,42 il minimo sta 1,5 dB dalla parte della voce |
| suono | spettro compresso, esponente 0,3; voce mancante contata doppia; da 2,7 ms in su conta anche la fase | la migliore delle perdite semplici in due studi |
| primi blocchi | gate leggibili dopo ogni blocco, solo in addestramento | +0,04-0,11 PESQ a costo zero nel plug-in **[letteratura]**; nelle nostre prove nessun guadagno, quindi fuori dalla ricetta |
| presenza | logistica | |

Il danno alla voce conta 1,42 volte il rumore residuo: è il rapporto dei pesi nei voti ITU-T P.835 (0,644 / 0,452). **Mai il PESQ**, né come perdita né per scegliere i
pesi: una rete addestrata su di esso arriva a 3,82 e gli esperti la votano la peggiore.

**Scene** (`scenes.py`): voce o canto (28 %), con respiri, pause, stanze, sussurri e voci soffiate (14 %), bocca chiusa (6 %), robot, due persone, microfono sovraccarico; rumori registrati e
generati (ronzii, fischi, clic, colpi, bip e sirene, musica dalle cuffie, brusio), rapporto fra −3 e 45 dB, una scena su dodici quasi pulita, una su venticinque senza
nessuno. Le registrazioni "pulite" hanno anch'esse un fondo (rimbombo, ronzio, fruscio): lasciato nel bersaglio insegnerebbe al
gate a restare aperto nelle pause. Viene tolto prima dell'addestramento, registrazione per registrazione (`prepare.py`): nelle pause di VCTK il fondo passa da −51
a −103 dBFS, le frasi cambiano di 0,02 dB. Provenienza e quote dei dati: [NEURAL_DATA.md](NEURAL_DATA.md).

Il bersaglio del suono non è il silenzio: ciò che un gate chiuso lascia passare varia da scena a scena (da −40 a −10 dB) e sta anche nel bersaglio, come fa la manopola *Range*.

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

**Ciò che poteva sprecare un'ora** ora viene fermato sulla scheda, passo per passo (`optim.py`): gradienti o matrici non finiti, gradienti molto più grandi dei precedenti. La media dei pesi si sceglie
**dopo** la corsa, ricombinando le istantanee (Karras et al.): con una lunghezza fissata prima si può perdere fino al 72 %, scegliendola dopo si resta entro il 10 % del meglio **[letteratura]**.

Il tempo complessivo di un passo e la durata proposta sono nella sezione 10.

**Nel plug-in** conta anche *quando* si calcola: un passo del tronco vale 5,3 ms di audio, ma con un buffer da 64 campioni (1,3 ms) cadrebbe tutto in un solo buffer. Se le soglie sono quelle del passo
precedente (`late = 1`), il motore spezza ogni blocco in 12 fette e le distribuisce sui campioni fino al passo dopo: il picco scende a circa un quarto. Le prove: voto peggiore di 0,005 e inizi di frase
rovinati di 0,4 dB in più. Con 64 canali le soglie si calcolano quindi subito.

Regole di convivenza, dentro il programma: l'addestramento vero non parte se un altro programma sta calcolando sulla scheda; non usa più di quattro quinti della
memoria; si ferma con il file `ML/runs/stop` e riprende da dov'era; si interrompe da solo se a un quarto del tempo non ha imparato abbastanza (sezione 10).

## 9. Verifiche

| Che cosa | Risultato |
|---|---|
| Ogni kernel contro la versione di riferimento a 64 bit | errore ≤ 3·10⁻⁶ in 32 bit |
| Blocco fuso, tutti i gradienti | ≤ 6·10⁻⁷ in 32 bit |
| Rete intera, scheda contro processore | uscite e gradienti ≤ 2·10⁻⁶ in 32 bit, ≤ 6·10⁻³ in 16 bit |
| Causalità | cambiare il futuro non cambia nulla di già risposto (differenza 0) |
| Motore C++ contro Python a 64 bit | LIVE e STUDIO: suono ≤ 2·10⁻⁷, soglie ≤ 2·10⁻⁵; con i pesi addestrati e una scena vera, suono ≤ 1,5·10⁻⁵ (sotto −96 dBFS) |
| Latenza | esatta in ogni modalità; bypass allineato al campione |
| Avvio, silenzio digitale, 44,1 kHz | dopo un avvio in mezzo a un rumore le soglie sono quelle di una finestra piena; dopo un vuoto, con o senza dissolvenze fino a 1 s, il fondo è quello di prima entro 3 dB; l'altezza cade nello stesso gruppo a 48, 96 e 192 kHz; a 44,1, 88,2 e 176,4 kHz gli stessi campioni danno lo stesso suono di 48, 96 e 192, bit per bit |
| Sessioni vere | cambi di modalità senza click, nulla di una posizione vecchia dopo uno stop, un campione assurdo non lascia tracce, file di modello rovinati rifiutati |
| Lavoro distribuito | stesse soglie, bit per bit, che calcolando tutto in un istante |
| Rete spenta | processore identico bit per bit alla v0.3.0: 504 render su 504 (tutti i preset e tutte le modalità di latenza a 44,1, 48 e 96 kHz) |
| La macchina impara | quattro scene brevi imparate a memoria, sul processore: 99 % della strada verso le migliori probabilità possibili per i gate e per STUDIO, 96 % per le righe, in 200 passi; soglia e pendenza costanti per banda, senza rete, arrivano al 54-57 % |
| Prova generale | avvio, passi, scene lunghe, controlli, scelta della media, salvataggio e ripresa in un processo nuovo, con tasso di apprendimento zero |
| Giudice | una rete finta che conosce la verità: il minimo di ogni perdita sta sul momento giusto, un hop prima o dopo costa di più |
| Filtro | impulso esatto a gate aperti, modulo entro 0,006 dB, errore di un cantante −5,7 dB con 2,7 ms rispetto a latenza zero |

(I 504 render valgono per la versione 1; con la 0.4.0 definitiva, rete caricata e spenta, sono stati rifatti i 168 a 48 kHz, tutti identici: `run_regression_vs_v030.py`. Il confronto con il motore C++ è stato rifatto per la versione 2 con due reti: una con tutte le parti,
una senza le facoltative e con le soglie in ritardo di un passo.)

### L'esame (`exam.py`, `measures.py`, `ideal.py`)

124 scene di 17 s, fisse, con persone, rumori e stanze che nessun addestramento sente: parlato, voce piano e fortissima, frasi piano dopo frasi forti (fino a 18 dB di distanza, come nella
registrazione), sussurri veri, canto, grida, scene senza nessuno e senza rumore. Un terzo delle voci sta in una stanza vera. Ogni sistema passa le stesse scene; contano misure dirette (rumore rimasto,
voce tagliata, frasi perse, inizi e fini di frase, ritardo d'apertura), non i voti previsti da altre reti, che sbagliano una coppia su quattro. Per le prove rapide bastano 44 scene (`QUICK`) scelte con le
stesse proporzioni; se una differenza fra due sistemi è vera lo dice `sure`, che ricampiona le persone e non le scene.

**Anche il metro va provato** (`test_measures.py`). La prima versione scalava ogni scena con il suo guadagno mediano: un gate chiuso su quasi tutta la voce tornava su e prendeva voti perfetti. Ora ogni
sistema ha un guadagno solo, e una scena se ne può scostare di 6 dB. Ciò che sta sotto i 100 Hz o 60 dB sotto il rumore iniziale non conta: un taglio delle basse non è riduzione del rumore, e fra −60 e
−80 dB nessuno sente differenza.

Che cosa può fare la struttura con guadagni perfetti, e da dove si parte (44 scene, 40 con rumore):

| | Rumore nelle pause | Rumore sotto la voce | Voce tagliata | Inizi di frase | Voce sopra l'errore | ESTOI |
|---|---|---|---|---|---|---|
| ingresso | 0 dB | 0 dB | 0 % | 0,0 dB | 16,0 dB | 83,8 |
| gate attuale, preset per rumore di fondo | −8,0 | −0,7 | 2,6 | −2,7 | 17,1 | 82,8 |
| rete prima dell'addestramento, LIVE 2,7 ms | −4,2 | −3,4 | 1,4 | −0,9 | 17,9 | 84,2 |
| rete prima dell'addestramento, STUDIO | −4,2 | −4,0 | 1,3 | −0,4 | 18,0 | 85,0 |
| **rete addestrata**, LIVE 2,7 ms | −28,3 | −9,7 | 3,3 | −4,1 | 21,1 | 85,2 |
| **rete addestrata**, STUDIO | −32,0 | −12,6 | 2,0 | −3,8 | 23,8 | 87,1 |
| **rete addestrata**, STUDIO, e dietro il gate | −39,3 | −12,6 | 2,0 | −4,6 | 23,8 | 87,1 |
| **tetto LIVE, 0 ms** | −55,8 | −19,5 | 0,5 | −0,5 | 10,6 | 90,1 |
| **tetto LIVE, 1,3 ms** | −55,8 | −20,4 | 0,3 | −0,5 | 23,5 | 91,4 |
| **tetto LIVE, 2,7 ms** | −55,8 | −20,6 | 0,2 | −0,4 | 25,6 | 92,0 |
| **tetto STUDIO** | −55,7 | −20,5 | 0,0 | −0,3 | 29,1 | 95,1 |

Un gate per ogni riga anche in LIVE alzerebbe il tetto di poco (provato con guadagni perfetti): non vale il costo.

Test: `ML/tests/*.py`, `Tests/Unit/NeuralTests.cpp` (vettori in `Tests/Data`, da `python -m zgml.export --test`).

## 10. Piano di addestramento

L'addestramento parte **solo** dopo il consenso del proprietario, ogni volta. Dati pronti dal 23 dicembre 2026 ([NEURAL_DATA.md](NEURAL_DATA.md)), prove fatte e ricetta scelta il 24, addestramento ufficiale il 27, per suo ordine ([DEVELOPMENT_LOG.md](DEVELOPMENT_LOG.md)).

| Fase | Tempo | Che cosa |
|---|---|---|
| Controllo | 2 min | `python -m zgml.speed`: tempo vero di un passo e memoria, per due larghezze |
| A memoria | 5 min, senza scheda | `test_learning.py`: quattro scene fisse; se non le impara c'è un errore, e nessun addestramento lo rimedia |
| Prove (`pilot.py parts`) | 8 corse brevi | un solo piano per sei domande: cinque parti nuove e tasso alto o basso; ogni risposta è quattro corse contro quattro, una colonna libera mostra quanto pesa il caso |
| Larghezza (`pilot.py size`) | 2 corse | 64 e 128 canali a parità di tempo |
| Esame della rete di prova | 2 min | le due reti nel motore del plug-in contro il nostro DSP: quanto aiuta davvero una rete |
| Prova generale | 3 min | `python ML/tests/test_trainer.py`: partenza, ripresa, scheda piena, scene lunghe, scelta finale, e una corsa da un minuto che deve durare un minuto |
| Addestramento | 90 minuti (fatto) | una rete, tutte le latenze; comando con `python -m zgml.pilot --long 90`. L'ultimo sesto su scene da 32 s non ha migliorato il voto: la rete scelta è quella del minuto 74 |
| Sonde (`probe.py`) | 1 min | suoni che una media nasconde: bip, sirene, note tenute, bocca chiusa, sussurri veri contro calcolati; cantanti veri, anche a bocca chiusa e molto più acuti: solo loro dicono se una voce soffre |
| Verifica | – | l'esame, con il motore C++ e i pesi veri |

Le prove seguono i passi e non l'orologio, così ogni corsa finisce la sua discesa anche se la scheda è lenta. La scheda è di tutti i progetti di questo computer: una prova parte solo se nessun altro vi
addestra, e se qualcuno arriva gli lascia il posto entro pochi secondi e riprende più tardi dallo stesso passo. Un programma altrui che occupa meno di 1 GB può restare: rallenta la prova, non ne cambia
il risultato.

Un tasso che vince una corsa breve è troppo alto per una lunga: va diviso per la radice del rapporto delle lunghezze **[letteratura]**. I controlli durante la corsa sono un esame di
prova: 76 scene di persone, rumori e stanze che non stanno né nell'addestramento né nell'esame, con il risultato per tipo di voce e la strada percorsa fra il gate di partenza e le migliori probabilità
possibili.

**Quanto dura.** `--minutes N` è il tempo intero, dall'avvio del programma alla rete finita: caricamento, controlli ogni 4 minuti e scelta finale ne fanno parte (`test_trainer.py` lo verifica con una corsa
di un minuto). Prima contavano solo i passi, e un'ora ne sarebbe durata di più. Fuori dal conto resta solo l'attesa che la scheda sia libera, almeno 40 secondi. Se un altro programma usa la scheda
durante la corsa, il tempo non cambia ma i passi diminuiscono, e con loro il risultato.

Che cosa farebbe fallire il piano, e come ce ne accorgiamo:

- la rete non supera il gate DSP di partenza: il programma si ferma da solo a un quarto del tempo se i gate non hanno fatto almeno il 42 % della strada;
- buona sulle scene di addestramento e non sul resto: i controlli usano solo voci, cantanti, rumori e stanze mai presenti;
- rovina le voci pulite, il canto, i sussurri: scene apposite nella verifica;
- peggiore di un concorrente in qualche misura: si riporta, non si nasconde. La rete entra come consigliata solo dove è migliore del DSP.

## 11. Limiti dichiarati

- **Latenza.** Zero campioni è il minimo possibile, ma non è un primato: un prodotto in commercio dichiara già latenza aggiunta zero. Gli isolatori vocali con una latenza
  pubblicata stanno fra meno di 10 e 85 ms; i gate neurali trovati nella ricerca fra 80 e 750 ms.
- A latenza zero i primi 2-5 ms di un suono nuovo non si possono giudicare: un clic isolato può passare in parte.
- La rete conosce voci, parlate e cantate. Strumenti e batteria per lei sono rumore: lì si usa il gate DSP.
- **Voci altissime e quasi pure** (urli, registro di fischio, circa sopra 1 kHz) somigliano ai toni che la rete ha imparato a togliere: in una scena su 124 un urlo sparisce per un secondo e mezzo.
- Le misure contro altri prodotti restano private; in pubblico solo le nostre, con i difetti. L'esame è nostro: rumori, stanze e modo di mescolare li abbiamo scelti noi.
- Il carico sul processore non è ancora stato misurato.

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
| Una rete che comanda gli espansori di 27 bande | Steinmetz et al. 2023, https://ar5iv.labs.arxiv.org/html/2310.11364 |
| Lunghezza della media scelta dopo la corsa | Karras et al. 2024, https://ar5iv.labs.arxiv.org/html/2312.02696 |
| Gradienti limitati al decimo percentile | Seetharaman et al. 2020, https://ar5iv.labs.arxiv.org/html/2007.14469 |
| Guadagni dei canali dallo spettro intero | UL-UNAS https://arxiv.org/html/2503.00340v2 |

Appunti completi della seconda ricerca: `docs/research/neural2_*.md` (in inglese).

I numeri della letteratura vengono da una lettura assistita delle pagine: prima di citarli altrove vanno ricontrollati sull'originale.
