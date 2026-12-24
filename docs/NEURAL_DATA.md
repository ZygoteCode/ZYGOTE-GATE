# ZYGOTE GATE — Dati per la rete neurale

I pesi vengono distribuiti dentro un plug-in AGPL. Perciò si addestra solo su dati la cui licenza permette addestramento, uso commerciale e
distribuzione dei pesi (CC0, CC BY, pubblico dominio, licenze tipo BSD). Nessun dato è nel repository. Verifica documentale delle licenze: dicembre 2026;
non è un parere legale. Una parte del lavoro è di ZYGOTE REPAIR (stesso proprietario), il cui registro resta il riferimento per le sue raccolte.

## 1. Che cosa si usa

| Insieme | Che cosa contiene | Ore (addestramento) | File | Quota delle scene | Origine | Licenza |
|---|---|---|---|---|---|---|
| `speech` | frasi da studio, molti parlanti | 6,8 | 7 684 | 29 % delle voci | VCTK 0.92 (sottoinsieme), TSP | CC BY 4.0; tipo BSD |
| `avid` | 42 parlanti, ognuno piano, normale, forte, fortissimo | 9,1 | 9 035 | 26 % delle voci | AVID | CC BY 4.0 |
| `books` | 510 lettori in 17 lingue, italiano compreso | 33,6 | 653 | 33 % delle voci | LibriVox | pubblico dominio |
| `felt` | sussurri, grida, urla, risate, pianti | 0,5 | 272 | 12 % delle voci | ARCA23K, FSD50K | CC0 1.0, CC BY 3.0 |
| `singing` | canto: per nove decimi scale, arpeggi e note tenute | 5,7 | 2 520 | 65 % del canto | VocalSet 1.1 | CC BY 4.0 |
| `songs` | gli stessi cantanti, solo brani con le parole | 0,6 | 84 | 35 % del canto | VocalSet 1.1 | CC BY 4.0 |
| `dns` | porte, tasti, ventole, sedie, masticazione, fotocopiatrici | 14,1 | 5 111 | 32 % dei rumori | DNS Challenge 5, parte Freesound | CC0 1.0 |
| `sounds` | 133 classi di suoni veri: passi, stoviglie, traffico, acqua, vento, animali, attrezzi, colpi di tosse | 22,2 | 8 322 | 48 % dei rumori | ARCA23K, FSD50K | CC0 1.0, CC BY 3.0 |
| `notes` | strumenti: ciò che il microfono di un cantante sente della band | 5,0 | 2 448 | 15 % dei rumori | ARCA23K, FSD50K | CC0 1.0, CC BY 3.0 |
| `crowds` | folle, brusio, applausi | 0,8 | 236 | 5 % dei rumori | FSD50K | CC0 1.0 |
| stanze | 370 risposte misurate in otto raccolte, 2 273 calcolate | – | 2 643 | 70 % delle stanze (metà di queste misurate), il resto è generato | elenco in fondo alla sezione 2 | CC BY 4.0; AIR: MIT |
| respiri | respiri isolati | – | 665 | | contributori di Freesound | CC0 1.0 |

In tutto 55,7 ore di voci e 42,1 ore di rumori registrati, prima delle varianti (velocità, stanze, equalizzazioni, livelli) e dei generatori sintetici. Prima di questo riordino erano
12,5 e 14,7. `speech`, `books`, `singing`, stanze e respiri li ha raccolti ZYGOTE REPAIR; di FSD50K e DNS si leggono i suoi file originali. Nella sua cartella si legge soltanto.

I libri sono la raccolta più grande, ma sono MP3 registrati in casa: banda tagliata a 20 kHz (uno su venti a 15) e meno energia in alto. La loro quota è fissata a mano perché le voci da
studio restino in maggioranza: altrimenti la rete imparerebbe che lassù c'è quasi solo rumore.

**I sussurri veri sono pochissimi**: 26 registrazioni di 5 persone, 182 secondi. Il resto è calcolato dal parlato (`Scenes.whispered`), e il calcolo va misurato su quelli veri: la prima versione era 16 dB troppo
cupa, e la rete che ne aveva imparato tagliava il 22 % di un sussurro vero e il 6 % di uno calcolato. Mediane su 26 sussurri veri dell'addestramento e 24 calcolati (dB dell'ottava rispetto al totale):

| Ottava da (Hz) | 200 | 400 | 800 | 1600 | 3200 | 6400 | Brillantezza (3,2-12,8 contro 0,4-1,6 kHz) | Salita in 10 ms, 99° percentile |
|---|---|---|---|---|---|---|---|---|
| veri | −20 | −14 | −7 | −3 | −9 | −21 | −0,3 | 22 |
| calcolati, prima versione | −14 | −5 | −6 | −8 | −17 | −21 | −16,6 | 13 |
| calcolati, ora | −23 | −12 | −7 | −5 | −8 | −13 | −0,6 | 20 |

(Sopra i 6,4 kHz i veri sono più deboli perché quasi tutti sono file compressi a banda stretta.) Lo stesso vale per il canto a bocca chiusa, che nessuna raccolta contiene: si ottiene filtrando le voci.

## 2. Attribuzioni

| Raccolta | Autori | Fonte |
|---|---|---|
| ARCA23K | T. Iqbal, Y. Cao, A. Bailey, M. D. Plumbley, W. Wang (Università del Surrey); 3 041 autori di Freesound, uno per uno in [data/sounds_used.csv](data/sounds_used.csv) | https://zenodo.org/records/5117901 |
| AVID, Aalto Vocal Intensity Database | M. Kodali, P. Alku, S. R. Kadiri (Università Aalto) | https://zenodo.org/records/10524873 |
| FSD50K (solo clip CC0) | E. Fonseca, X. Favory, J. Pons, F. Font, X. Serra (Universitat Pompeu Fabra); autori delle clip in [data/sounds_used.csv](data/sounds_used.csv) | https://zenodo.org/records/4060432 |
| DNS Challenge 5 | Microsoft; contributori di Freesound | https://github.com/microsoft/DNS-Challenge |
| VCTK; TSP | J. Yamagishi, C. Veaux, K. MacDonald (Edimburgo); P. Kabal (McGill) | registro di ZYGOTE REPAIR |
| VocalSet | J. Wilkins, P. Seetharaman, A. Wahl, B. Pardo (Northwestern) | registro di ZYGOTE REPAIR |
| LibriVox | lettori volontari | https://librivox.org |
| Stanze: MOTUS (Aalto), Arni (Aalto), TH Köln, HOMULA-RIR (Politecnico di Milano), Multi Room Transition Dataset, sala conferenze, AIR 1.4 (RWTH Aachen) | autori e numeri Zenodo nel registro di ZYGOTE REPAIR | Zenodo 4923187, 6985104, 5031335, 10479726, 13341566, 2593714 |

Le clip di ARCA23K vengono da Freesound: il numero nella tabella porta alla pagina `https://freesound.org/s/<numero>/`. Quelle CC BY 3.0 sono state convertite a 48 kHz, regolate
di livello e mescolate ad altri suoni; la rete ne conserva solo pesi, non registrazioni.

## 3. Scaricati il 23 dicembre 2026, con l'approvazione del proprietario

| File | GB | MD5 pubblicato = scaricato |
|---|---|---|
| ARCA23K: `ARCA23K.audio.zip`, `.z01`-`.z04`, `ARCA23K.metadata.zip`, `ARCA23K.ground_truth.zip`, `LICENSE`, `ATTRIBUTION` | 8,86 | sì, tutti |
| AVID: `Repositoty 2,full band.zip` (sic), `Readme.docx` | 2,41 | sì, tutti |

Stanno in `ML/data/downloads/` e restano compressi: `ML/zgml/archives.py` legge gli archivi, anche divisi in più parti, e controlla il CRC di ogni file. Così l'unica copia è quella
con i checksum pubblicati e si risparmiano 15 GB. Gli insiemi pronti in `ML/cache/` occupano 39 GB. Entrambe le cartelle sono fuori dal repository.

## 4. Come si sceglie (`ML/zgml/collect.py`)

Un gate per voci impara "voce" e "non voce". ARCA23K è nato per studiare le etichette sbagliate, quindi le etichette da sole non bastano: una registrazione di un treno con gente che
parla insegnerebbe al gate a chiudersi sul parlato. Le 17 979 clip di ARCA23K passano quattro filtri:

| ARCA23K, 15 761 clip con licenza utilizzabile e non già in FSD50K | Clip | Ore |
|---|---|---|
| **suoni** | 5 511 | 12,1 |
| **strumenti** | 2 016 | 4,2 |
| **voci: urla, risate, sussurri** | 95 | 0,2 |
| oltre il tetto della classe | 4 528 | 8,9 |
| i testi parlano di voci | 1 070 | 2,6 |
| suona come una voce | 992 | 3,2 |
| tosse, rutti, applausi con una voce accanto | 320 | 0,7 |
| parlato, canto, giradischi | 901 | 1,4 |
| voce, ma registrazione non abbastanza pulita | 189 | 0,3 |
| già nei rumori DNS | 130 | 0,3 |
| mute o troppo corte | 9 | 0,0 |

| FSD50K, 7 314 clip CC0 sul disco | Clip | Ore |
|---|---|---|
| **suoni** | 4 616 | 14,3 |
| **strumenti** | 973 | 1,7 |
| **folle** | 274 | 0,9 |
| **voci: urla, risate, sussurri** | 222 | 0,3 |
| oltre il tetto della classe | 513 | 0,8 |
| già nei rumori DNS | 392 | 1,0 |
| voce, ma registrazione non abbastanza pulita | 49 | 0,1 |
| respiri e sospiri | 78 | 0,1 |
| i testi parlano di voci | 62 | 0,2 |
| suona come una voce | 47 | 0,1 |
| tosse, rutti, applausi con una voce accanto | 39 | 0,1 |
| voce insieme ad altro | 42 | 0,2 |
| mute o troppo corte | 6 | 0,0 |
| parlato, canto, giradischi | 1 | 0,0 |

- **Licenza.** Solo CC0 e CC BY. Le 2 072 clip CC BY-NC e Sampling+ restano fuori.
- **Doppioni.** Ciò che è già nei rumori DNS o in FSD50K (stesso numero di Freesound) non conta due volte.
- **Parole.** Fuori i suoni il cui titolo, descrizione o etichette parlano di voci. Per tosse, rutti, applausi e simili parole come "male" o "mouth" descrivono il suono stesso: lì vale un elenco
  più stretto (parlare, cantare, annunciare, ridere, gridare…), e basta un secondo che suoni come una voce per scartare la clip. Erano entrati un canto di gola, un annuncio e qualche risata.
- **Orecchio.** Un piccolo classificatore statistico cerca voci in ogni secondo del resto (39 misure per finestra di un secondo e il loro contesto, 600 combinazioni casuali, pesi in forma
  chiusa: nessun addestramento sulla scheda). La soglia è tarata su voci vere con 3-40 dB di rumore sotto: ne trova il 92 %. Fra i suoni di autori che non ha mai sentito ne scarta uno su
  dieci, quasi tutti innocenti: materiale ce n'è. Limite: del parlato di ARCA23K stesso, spesso una parola sola o una voce elaborata, trova solo il 55 %; perciò servono anche i testi.
  Dove le etichette sono state controllate da persone (FSD50K), e nelle classi che assomigliano a voci per natura (armonica, arpa, campanelli, cani, galline, gatti, liquidi, motori, sirene, telefoni, tosse, uccelli), si scarta solo il sospetto forte: proprio quei suoni servono,
  perché il gate deve imparare a distinguerli.
- **Un tetto per classe**, perché 2 252 legni non pesino più di tutto il resto.

Controprova con un giudice indipendente, la rete vocale di ZYGOTE REPAIR, su clip a caso: sente una voce nel 20 % dei suoni di ARCA23K tenuti e nel 29 % di quelli di FSD50K, le cui
etichette sono state controllate da persone (240 clip per gruppo, ± 3 punti). Sono i suoi falsi allarmi: ARCA23K filtrato non è peggio di una raccolta controllata a mano. Nei suoni scartati
per i testi o per l'orecchio la quota sale al 46-48 %, nel parlato vero al 90 % (48 clip, ± 6 punti). Qualche voce nascosta può restare: nessuno ha ascoltato le clip una per una.

Urla, risate, pianti, grida e sussurri sono **voci**: entrano fra le voci se la registrazione è pulita (gli utenti si lamentano che i pulitori le ammutoliscono). Per controlli ed esame servono 30 dB fra
suono e fondo; per l'addestramento ne bastano 20, perché questi suoni sono rari e il loro fondo viene tolto: 66 registrazioni in più, metà del materiale di prima. Tosse, starnuti, rutti e
masticazione sono rumori. Respiri e sospiri restano fuori: la rete li tratta a parte.

**AVID.** La parte a banda piena contiene solo il microfono, non il sensore alla gola: il livello registrato segue la pressione sonora scritta nelle etichette con uno scarto di 0,55 dB. Fra
piano e fortissimo ci sono 18 dB (mediane −6,9, 0, +7,1, +11,5 dB rispetto alla voce normale), che **restano**: un solo guadagno per parlante. Un gate che ha sentito solo frasi
livellate si chiude su quelle piano. Il fondo sta circa 45-50 dB sotto anche le frasi piano (7 parlanti a campione). Fuori 36 file tagliati al fondo scala, 3 a 16 kHz e uno senza etichetta.

**Livelli.** Ogni suono porta le parti forti a −26 dBFS ma non supera mai il fondo scala. Negli insiemi precedenti, regolati sul valore efficace, un quinto dei pezzi aveva picchi
tagliati (colpi, tasti); ora nessuno.

**Voce pulita, davvero** (`purified` in `prepare.py`). Anche le registrazioni da studio hanno un fondo, e lasciarlo nel bersaglio insegna al gate a restare aperto. Misurato: nelle pause di VCTK
il fondo era a −51 dBFS con la voce a −26, quasi tutto rimbombo sotto i 45 Hz, e la regola di prima lo portava solo a −52. Ora ogni registrazione viene pulita da sola, prima
dell'addestramento, con il fondo stimato nelle sue stesse pause: le pause scendono a −103 dBFS e le frasi cambiano di 0,02 dB. Le consonanti deboli restano
(`ML/tests/test_purified.py`). In più la scheda non deve rifare questo lavoro a ogni passo.

**Fruscio di AVID.** Le frasi durano due secondi e quasi non hanno pause: da sole non bastano a stimare il fondo, e il fruscio restava. Ora il fondo si stima una volta per parlante, dalle sue letture
lunghe, e vale per tutte le sue frasi: sopra i 7 kHz le pause scendono a −50…−61 dB sotto la voce. Insiemi rifatti il 23 dicembre 2026.

## 5. Tenuti da parte per le misure finali, mai usati per addestrare o scegliere

- Un decimo degli **autori** di ARCA23K e FSD50K e delle registrazioni DNS: 1 725 file, 4,7 ore. Prima la divisione era per nome di file, e 544 registrazioni DNS avevano pezzi da entrambe
  le parti: corretto.
- **Vicini fra le registrazioni DNS.** I file dicono solo il numero di Freesound, ma chi carica una serie riceve numeri vicini: dove gli autori sono noti, il 96 % dei vicini diretti è della stessa
  persona. Le 604 registrazioni di addestramento a meno di quattro numeri da una tenuta da parte sono escluse.
- 4 parlanti di AVID (2 donne, 2 uomini), 25 brani di lettori di LibriVox mai usati, PTDB-TUG (voci), vocadito (canto), due persone che sussurrano, le stanze della ACE Challenge.
- Per i controlli durante l'addestramento: altri autori, altri 4 parlanti di AVID, altri lettori, altri cantanti, altre due persone che sussurrano e altre stanze (insiemi `valid`), mai presenti
  nelle scene. Con questi `exam.py rehearse` scrive un esame di prova di 76 scene, divise per tipo di voce; l'esame vero (124 scene) usa solo ciò che è elencato sopra.

Nei 4 parlanti di AVID dell'esame il fruscio del microfono contava come voce, e toglierlo costava punti: i riferimenti sono stati ripuliti riproducendo la costruzione dell'esame con gli stessi numeri
casuali (le miscele non cambiano). In due scene dell'esame (60 e 85) nel rumore parla qualcuno: non contano per le misure sul rumore.

## 6. Come si ricostruisce

```
cd ML
python -m zgml.collect look        misura ogni clip (una volta sola)
python -m zgml.collect sounds      licenze, doppioni, voci nascoste, ruoli, divisione
python -m zgml.collect avid        parlanti e livelli
python -m zgml.prepare             scrive gli insiemi in ML/cache
python -m zgml.collect report      che cosa è rimasto e perché; elenco degli autori
python -m zgml.collect check       ore, livelli, banda, picchi tagliati, silenzi di ogni insieme
```

Prove: `ML/tests/test_archives.py`, `test_collect.py`, `test_purified.py` (senza scheda grafica).

## 7. Aggiunte possibili (solo dopo approvazione)

| Raccolta | File | GB | Che cosa porta | Licenza | Fonte |
|---|---|---|---|---|---|
| Thorsten emotional | `train-00000-of-00002.parquet`, `train-00001-of-00002.parquet` | 0,75 | sussurro, rabbia e altri sei stili veri (un parlante) | CC0 1.0 | https://huggingface.co/datasets/Thorsten-Voice/TV-44kHz-Full |

Esclusi dopo verifica: SingStyle111 (vieta l'uso commerciale), TAU Urban 2022 Mobile (non commerciale), DEMAND (licenza contraddittoria), le voci non inglesi di DNS5 (nessuna licenza
indicata), GLOBE_V2 (76 GB, banda alta sintetica). Non trovato: parlato italiano **da studio** a 48 kHz con licenza confermata (i lettori italiani di LibriVox sono MP3).
