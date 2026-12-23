# ZYGOTE GATE — Dati per la rete neurale

I pesi vengono distribuiti dentro un plug-in AGPL. Perciò si addestra solo su dati la cui licenza permette addestramento, uso commerciale e
distribuzione dei pesi (CC0, CC BY, licenze tipo BSD). Nessun dato è nel repository. Verifica documentale delle licenze: dicembre 2026; non è un
parere legale. La maggior parte del lavoro è di ZYGOTE REPAIR (stesso proprietario), il cui registro resta il riferimento.

## 1. In uso, già sul disco

| Raccolta | Uso | Ore usate | Licenza | Attribuzione |
|---|---|---|---|---|
| VCTK 0.92 (sottoinsieme) e TSP | voci | 6,8 | CC BY 4.0; tipo BSD | Yamagishi, Veaux, MacDonald (Edimburgo); P. Kabal (McGill) |
| VocalSet 1.1 | canto | 5,7 | CC BY 4.0 | Wilkins, Seetharaman, Wahl, Pardo |
| DNS Challenge 5, parte Freesound | rumori | 9,2 | CC0 1.0 | contributori di Freesound, Microsoft |
| la stessa, file che REPAIR non usa (tasti, porte, sedie, ventole, masticazione) | rumori | 5,6 | CC0 1.0 | come sopra |
| MOTUS | stanze misurate | – | CC BY 4.0 | Götz, Schlecht, Pulkki |
| Respiri isolati | respiri | – | CC0 1.0 | contributori di Freesound |

Le raccolte di ZYGOTE REPAIR vengono lette dalla sua cartella, senza copiarle né modificarle.

**Limite noto.** I rumori registrati coprono otto classi: porte, ventole, tasti, sedie, masticazione, fotocopiatrici, trascinamenti, sputi. Mancano traffico, folla, musica,
elettrodomestici, animali. Li sostituiscono generatori sintetici: rumori colorati, ronzii e fischi, clic, colpi, fruscii, musica dalle cuffie, brusio di sette voci.
Registrazioni vere di altre classi sono l'aggiunta che promette di più.

## 2. Tenuti da parte per le misure finali, mai usati per addestrare o scegliere

- un decimo dei rumori (per hash del nome del file), PTDB-TUG (voci), vocadito (canto), le stanze della ACE Challenge;
- per i controlli durante l'addestramento: altre voci, altri cantanti, altri rumori e altre stanze (insiemi `valid`), mai presenti nelle scene.

## 3. Aggiunte possibili (da scaricare solo dopo approvazione)

| Priorità | Raccolta | File | GB | Che cosa porta | Licenza | Fonte |
|---|---|---|---|---|---|---|
| 1 | ARCA23K | `ARCA23K.audio.z01`-`.z04`, `ARCA23K.audio.zip`, `ARCA23K.metadata.zip` | 8,86 | 23 727 clip, 51,9 h, molte classi di suoni veri; si tengono solo le clip CC0 e CC BY senza voci | CC BY 4.0 la raccolta, per clip nei metadati | https://zenodo.org/records/5117901 |
| 2 | AVID | `Repositoty 2,full band.zip` (sic) | 2,41 | 50 parlanti nuovi, ciascuno piano, normale, forte, fortissimo; microfono a 5 cm | CC BY 4.0 | https://zenodo.org/records/10524873 |
| 3 | Thorsten emotional | `train-00000-of-00002.parquet`, `train-00001-of-00002.parquet` | 0,75 | sussurro, rabbia e altri sei stili veri (un parlante) | CC0 1.0 | https://huggingface.co/datasets/Thorsten-Voice/TV-44kHz-Full |

Esclusi dopo verifica: SingStyle111 (vieta l'uso commerciale), TAU Urban 2022 Mobile (non commerciale), DEMAND (licenza contraddittoria), le voci non inglesi di DNS5 (nessuna licenza
indicata), GLOBE_V2 (76 GB, banda alta sintetica). Non trovato: parlato italiano a 48 kHz con licenza confermata; voce urlata con licenza permissiva.
