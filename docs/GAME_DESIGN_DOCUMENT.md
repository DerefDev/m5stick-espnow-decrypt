# 🎯 SARNANO COMIX QUEST
## Game Design Document v1.3

> Caccia al tesoro interattiva ibrida (elettronica + fisica) per il festival Sarnano Comix.
> Sistema basato su M5StickC Plus 2 (bracciali) + M5Atom (stand) via ESP-NOW.

---

## 📋 Panoramica

| Parametro | Valore |
|---|---|
| **Evento** | Sarnano Comix |
| **Prezzo biglietto** | €12 a persona |
| **Durata sessione** | 1 ora |
| **Missioni per sessione** | 9 |
| **Tempo medio per missione** | ~6.5 minuti |
| **Partecipanti contemporanei** | 1–10 |
| **Sessioni/giorno** | 4 mattina + 4 pomeriggio |
| **Staff necessario** | 1–2 persone minimo, 4-5 ideale |
| **Ordine missioni** | Randomizzato per bracciale (seed da MAC address) |
| **Classifica** | Nickname pubblico su schermo live + pagina social Compagnia di Sottomonte |

---

## 💰 Economia dell'evento

### Prezzo e iscrizione
- **Biglietto:** €12 a persona
- **Modalità di pagamento:** contanti o POS (SumUp o equivalente)
- **Scontistica consigliata:**
  - Gruppi 4+ persone: €10/persona
  - Famiglie (2 adulti + 2 minori): €40 totali

### Ricavi stimati
- **Per sessione (max):** 10 giocatori × €12 = €120
- **Per giornata (8 sessioni):** €960 max
- **Per weekend (2 giorni):** €1920 max
- **Break-even hardware:** già alla prima edizione

### Cauzione e dati
Al check-in il giocatore:
- **Mostra un documento d'identità** (lo staff registra gli estremi nel modulo, il documento viene RESTITUITO SUBITO)
- **Compila il modulo d'iscrizione** con: nome, cognome, nickname, contatti, firma liberatorie
- **Sceglie un nickname** che comparirà nella classifica pubblica

> ⚠️ **Nota legale:** in Italia non è possibile trattenere fisicamente il documento d'identità altrui al di fuori del caso alberghiero (TULPS art. 109). La registrazione degli estremi, con consenso esplicito nel modulo, è invece consentita come base per eventuale rivalsa in caso di danni/furto del kit.

### Deterrente furto/danno kit
- Registrazione estremi documento + firma di **dichiarazione di responsabilità** per €80 (valore del kit)
- Clausola esplicita nel modulo: "In caso di mancata restituzione del kit, mi impegno a risarcire €80"
- Lo staff è autorizzato a contattare il giocatore sulla base dei dati forniti

---

## 🏆 Classifica

### Meccanica
- Ogni giocatore sceglie un **nickname** al check-in (max 16 caratteri, libero ma non offensivo)
- Al check-out il punteggio viene inserito nel sistema di classifica
- La classifica è aggiornata **live** durante la giornata

### Visualizzazione
- **Schermo/monitor alla base** — TOP 20 giornaliero aggiornato in tempo reale
- **Pagina social della Compagnia di Sottomonte** — classifica finale pubblicata a fine giornata (post IG/FB)
- Opzionalmente: classifica generale del weekend (2 giorni)

### Implementazione tecnica classifica live
La classifica può essere gestita in 2 modi:

**Opzione A — Semplice (consigliata):**
- Foglio Google Sheet condiviso tra lo staff
- Schermo alla base con il foglio aperto in modalità presentazione, ordinato per punteggio
- Ogni staff membro aggiorna i punteggi al check-out
- **Zero sviluppo, massima flessibilità**

**Opzione B — Avanzata:**
- Piccola pagina web custom (anche hosted su GitHub Pages)
- Staff inserisce punteggi via form
- Schermo mostra la classifica con animazioni, ranking, podio
- Più bello ma richiede sviluppo

### Premi (da valutare)
- 🥇 Miglior punteggio giornaliero: gadget/voucher/buono libri-fumetti
- 🥇 Miglior punteggio weekend: premio più grande
- Eventuali premi minori per categorie speciali (es. "più veloce", "primo a disarmare la bomba")

---

## 🎽 Equipaggiamento giocatore

Ogni partecipante riceve al check-in un **kit giocatore cyberpunk**, che viene restituito al check-out per essere riutilizzato nella sessione successiva.

### Kit standard

| Elemento | Funzione | Restituzione | Valore |
|---|---|---|---|
| 🎮 **M5StickC Plus 2** | Bracciale / orologio / gameplay | Obbligatoria | ~€40 |
| 🎽 **Pettorina reversibile nera/fluo** con numero 1-10 | Identificazione giocatore | Obbligatoria | ~€3-4 |
| 🕶️ **Occhiali LED cyberpunk** | Estetica + foto social | Obbligatoria | ~€8-15 |

**Valore totale kit: ~€55-60** (base per la dichiarazione di responsabilità €80)

### Note sull'equipaggiamento

**Pettorine reversibili:**
- Colore base **nero** (si abbina all'estetica cyberpunk)
- Interno **fluo** (rosso o giallo), utilizzabile in caso di modalità speciali
- **Numero 1-10** scritto a pennarello indelebile bianco
- Lavabili in lavatrice tra un giorno e l'altro

**Occhiali LED:**
- Stile cyberpunk con LED programmabili (varie modalità di illuminazione)
- Da indossare soprattutto durante:
  - **Foto di gruppo al check-in** (primo contenuto social "wow")
  - Durante tutte le missioni che richiedono foto
- **Pulizia:** disinfezione con salviette alcoliche tra sessioni (orecchiette, naso)
- **Restituzione obbligatoria:** controllo da parte dello staff al check-out

---

## 🎮 Flusso di una sessione

### Fase 1 — Check-in (5 min)
1. Il partecipante paga il biglietto (€12)
2. Mostra il documento d'identità, lo staff ne registra gli estremi
3. **Compila e firma il modulo** di iscrizione + liberatorie
4. **Sceglie un nickname** per la classifica
5. Riceve il **kit giocatore**: bracciale + pettorina + occhiali LED
6. Spiegazione rapida delle regole
7. **Foto di gruppo** con occhiali LED accesi → pubblicata sui canali social
8. Il bracciale si avvia, genera l'ordine casuale delle 9 missioni dal MAC address
9. Timer di 60 minuti parte

### Fase 2 — Gioco (50 min)
- Il giocatore completa le missioni nell'ordine assegnato
- Ogni missione mostra: titolo + istruzioni brevi sul display
- Le missioni con componente fisica/digitale rimandano allo staff o al territorio
- Il completamento di ogni missione sblocca la successiva

### Fase 3 — Check-out (5 min)
1. Consegna del **kit giocatore** allo staff (bracciale + pettorina + occhiali)
2. Verifica missioni che richiedono validazione umana (storia IG, foto, codici)
3. Calcolo punteggio finale
4. **Inserimento nickname + punteggio** nella classifica live
5. **Pulizia occhiali** con salviette disinfettanti
6. **Ricarica StickC** se necessario (tra sessioni)

---

## 🗺️ Le 9 Missioni

### 🔵 Arco narrativo: "Contatto con l'altra dimensione"
Le missioni Atom sono collegate da una trama: messaggi intercettati, minaccia radioattiva, e un portale finale che si apre.

---

### 1. 📡 Messaggio dallo Spazio I

**Tipo:** Atom
**Obiettivo:** Intercettare una trasmissione aliena criptata

**Meccanica:**
- Il giocatore riceve sullo stick: `📡 Intercetta la trasmissione nel settore [X]`
- Si avvicina allo stand designato (con l'Atom)
- L'RSSI rivela progressivamente il messaggio:
  - Lontano → rumore/caratteri random
  - Medio → parole parziali
  - Vicino (RSSI > -55 dBm) → messaggio completo
- **Messaggio da memorizzare:** `X7K9-M2P5-Q3` (o simile, da finalizzare)
- Il giocatore preme A per confermare

**Hardware:** 1 M5Atom + powerbank

**Validazione:** Automatica (ESP-NOW)

---

### 2. ☢️ Bomba Radioattiva

**Tipo:** Atom (la più complessa)
**Obiettivo:** Disattivare la bomba senza morire

**Meccanica:**

**Fase A — Missione ricevuta (ovunque)**
- Display: `☢️ DISATTIVA LA BOMBA`
- `AREA: [nome area]` + `CODICE: [codice fisso 4 cifre]`
- `VITA: ████████ 100%`

**Fase B — Ingresso zona pericolo**
- RSSI > -75 dBm (~10-15m):
  - Vita scende (100% → 0% in 60 secondi)
  - Vibrator HAT pulsa come radar (più vicino = più frequente)
  - Display glitch + beep crescente

**Fase C — Trovata la valigia**
- Apertura valigia → reed switch → modalità disarmo
- Inserisce codice (tasto A scorri, B conferma)
- Preme bottone fisico sull'Atom → BOMBA DISARMATA

**Fase D — Richiusura**
- `🔒 RICHIUDI LA VALIGIA - 10s`
- Reed switch rileva chiusura → missione completata

**Game Over:** vita = 0 → `☠️ SEI ESPLOSO` → reset dopo 30s

**Anti-multigiocatore:** solo chi ha la missione attiva subisce danno; lock sul primo aggancio

**Hardware:** 1 M5Atom + powerbank + valigetta + reed switch + bottone fisico

**Codice di disattivazione:** **FISSO** (es. `7392`, da definire)

---

### 3. 📡 Messaggio dallo Spazio II

**Tipo:** Atom
**Meccanica:** Identica alla missione 1, su stand diverso.

**Messaggio da memorizzare:**
`"L, lo sai che gli Shinigami mangiano solo Mele?"`
(Citazione Death Note — easter egg per i fan)

**Effetto consigliato:** testo "typewriter" per drammaticità.

---

### 4. 🌀 Il Portale

**Tipo:** Postazione fisica (portatile/tablet)
**Prerequisito:** Aver completato missioni 1 e 3

**Meccanica:**
- Vai al portatile, inserisci i due messaggi
- Premi "APRI PORTALE"
- Animazione fullscreen del portale (15-20s)
- Al termine appare un **codice finale**
- Il giocatore lo inserisce nello stick → missione completata

**Validazione codici:** tollerante (ignora spazi, maiuscole, punteggiatura)

**Hardware:** 1 portatile/tablet in kiosk mode + pagina web locale

---

### 5. 📸 Trova lo Staff

**Tipo:** Social
**Meccanica:**
- Tutti gli staff indossano pettorina/cartellino identificativo
- Il giocatore riceve un **indizio** su uno staff specifico (es: "Trova lo staff con la bandana blu")
- Lo identifica, foto con occhiali LED indossati, pubblica storia IG con hashtag
- Lo staff dà un codice da inserire nello stick

---

### 6. 🔍 Caccia a Rin e Sgrunf

**Tipo:** Social
**Meccanica:**
- 4+ locandine storiche del Sarnano Comix appese nell'area
- Ogni locandina ha Rin e/o Sgrunf
- Foto + storia IG con hashtag
- Staff verifica al check-out

---

### 7. 🏴 Il Sigillo di Sottomonte

**Tipo:** Fisica
**Meccanica:**
- Vai allo stand Compagnia di Sottomonte
- Staff consegna oggetto timbrato (con interazione a tema)
- Porta l'oggetto alla base → codice di completamento

**Oggetto consigliato:** cartoncino/pergamena timbrato (10-20 cent/pezzo)

**Quantità:** 80+ pezzi per weekend

---

### 8. 🕹️ L'Arcade Segreto di Sgrunf

**Tipo:** Minigioco digitale
**Meccanica:**
- QR nascosto nell'area videogiochi
- Apri pagina web con endless runner (Sgrunf salta ostacoli)
- 500 punti → codice base | 1000 punti → codice bonus
- Inserisci codice nello stick

**Hosting:** GitHub Pages / Netlify (gratis)

---

### 9. 🪓 Lancio dell'Ascia

**Tipo:** Minigioco fisico
**Meccanica:**
- 3 tiri al bersaglio
- Lo staff valuta il punteggio
- Codice in base ai centri (0 → partecipazione, 1-2 → buono, 3 → bonus)

**Sicurezza:** area transennata + staff dedicato OBBLIGATORIO

**Hardware:** ✅ **PRONTO** (bersaglio + asce disponibili)

---

## 🏆 Sistema Punteggio

| Missione | Punti base | Bonus |
|---|---|---|
| 1. Messaggio I | 100 | +20 se primi 2 minuti |
| 2. Bomba | 200 | +50 se disarmo > 50% vita |
| 3. Messaggio II | 100 | +20 se primi 2 minuti |
| 4. Portale | 300 (finale) | +50 se primo tentativo giusto |
| 5. Trova lo Staff | 150 | +30 se storia IG con X like |
| 6. Rin e Sgrunf | 200 | +50 se trova 5ª locandina segreta |
| 7. Sottomonte | 100 | — |
| 8. Arcade | 150 | +50 se sopra 1000 punti |
| 9. Ascia | 150 | +50 per 3 centri |

**Bonus tempo finale:** +100 se completa tutte in < 55 min

**Punteggio massimo:** ~1700 punti

---

## 🛠️ Hardware Complessivo

### Kit giocatore (×10)
- 10 × M5StickC Plus 2
- 10 × Vibrator HAT
- 10 × cinturini
- 10 × Pettorine reversibili numerate 1-10
- 10 × Occhiali LED cyberpunk

### Stand Atom (4 unità)
- 4 × M5Atom
- 4 × Powerbank 5000mAh
- 1 × Valigetta + reed switch + calamita + bottone fisico

### Postazione Portale
- 1 × Portatile o tablet in kiosk mode

### Postazione Classifica
- 1 × Monitor/TV alla base
- 1 × Laptop che gestisce Google Sheet o pagina classifica
- Opzionale: cavo HDMI / dongle wireless

### Materiale fisico
- 4+ locandine stampate (Rin e Sgrunf)
- 80+ oggetti timbrati (Sottomonte)
- ✅ Bersaglio + asce (GIÀ PRONTI)
- QR code stampato (Arcade)
- Salviette disinfettanti
- **Moduli iscrizione/liberatoria stampati**

### Stima costi aggiornata

| Voce | Costo |
|---|---|
| 10 × StickC Plus 2 | ~€400 |
| 10 × Vibrator HAT | ~€80 |
| 4 × M5Atom | ~€40 |
| 4 × Powerbank | ~€60 |
| Valigetta + reed + bottone | ~€25 |
| Stampe locandine | ~€20 |
| Oggetti Sottomonte | ~€20-40 |
| 10 × Pettorine reversibili | ~€30-40 |
| 10 × Occhiali LED | ~€80-150 |
| Salviette disinfettanti | ~€10 |
| Stampa moduli iscrizione (200+) | ~€15 |
| Cavi HDMI / setup monitor | ~€20 |
| Bersaglio + asce | ✅ |
| **TOTALE stimato** | **~€800-900** |

**ROI:** recuperato dopo circa **75 giocatori paganti** (meno di 1 giornata piena)

---

## 📡 Specifiche tecniche

### Comunicazione
- **Protocollo:** ESP-NOW peer-to-peer
- **Frequenza:** 2.4 GHz
- **Portata:** ~100-200m in campo aperto
- **Latenza:** ~1ms

### RSSI e proximity
| Distanza | RSSI | Comportamento |
|---|---|---|
| > 15m | < -80 dBm | Ignora |
| 10-15m | -75 a -80 | Inizia rilevamento (bomba: danno) |
| 5-10m | -65 a -75 | Messaggio parziale |
| 2-5m | -55 a -65 | Messaggio quasi completo |
| < 2m | > -55 | Messaggio completo / interazione piena |

### Alimentazione
- **Atom:** Powerbank 5000mAh → ~20h autonomia
- **StickC Plus 2:** Batteria 200mAh → ricarica tra sessioni

### Generazione ordine missioni
- Seed derivato dal MAC address dello StickC
- Shuffle deterministico delle 9 missioni
- Ogni bracciale ha ordine stabile ma diverso

---

## 👥 Ruoli Staff

| Ruolo | Posizione | Mansione |
|---|---|---|
| **Base Check-in/out** | Base centrale | Incasso, moduli, consegna kit, foto gruppo, verifica missioni social, aggiorna classifica live, ritira kit, pulizia occhiali |
| **Staff itineranti** | Nell'area | Pettorine visibili, target missione 5 |
| **Compagnia Sottomonte** | Stand Sottomonte | Consegna oggetti missione 7 |
| **Stand Ascia** | Area tiro | Gestisce missione 9 (sicurezza!) |

**Minimo staff operativo:** 2 persone
**Ideale:** 4-5 persone

---

## 📋 Modulo di iscrizione (da preparare)

Il modulo deve contenere:

### Sezione 1 — Dati identificativi
- Nome, cognome, data di nascita
- Documento: tipo, numero, rilasciato da, data
- Telefono, email
- Nickname scelto (max 16 caratteri)

### Sezione 2 — Consensi GDPR (obbligatori)
- ☐ Consenso al trattamento dei dati personali per l'iscrizione all'evento
- ☐ Consenso alla pubblicazione del **nickname e punteggio** nella classifica pubblica (schermo + social della Compagnia di Sottomonte)

### Sezione 3 — Consensi facoltativi
- ☐ Consenso all'utilizzo delle foto di gruppo sui canali social del festival
- ☐ Consenso alla pubblicazione delle storie IG tagged con l'hashtag dell'evento sui canali ufficiali (repost)

### Sezione 4 — Dichiarazione di responsabilità
- "Dichiaro di aver ricevuto in prestito il kit del valore di €80, e mi impegno a restituirlo integro al termine della sessione. In caso di mancata restituzione o danneggiamento, mi impegno a risarcire €80."

### Sezione 5 — Minori
- Se il partecipante ha meno di 18 anni: firma del genitore/tutore obbligatoria

### Sezione 6 — Firma
- Data, luogo, firma leggibile

**N.B.:** il modulo va preparato in conformità con il GDPR (finalità, base giuridica, tempo conservazione dati, diritti dell'interessato). Consigliato farlo validare da un consulente privacy o un avvocato.

---

## 📁 Struttura cartella progetto

```
sarnano-comix-quest/
├── atom/
│   ├── messaggio_spazio_1/
│   ├── bomba/
│   ├── messaggio_spazio_2/
│   └── portale_trigger/
├── stickc/
│   └── main/
├── portale/
│   └── index.html
├── arcade/
│   └── sgrunf-runner/
├── classifica/
│   └── (Google Sheet o pagina web)
├── missioni/
│   ├── testi-display.md
│   └── punteggi.md
├── moduli/
│   ├── iscrizione-liberatoria.docx
│   └── informativa-privacy.pdf
└── docs/
    ├── GAME_DESIGN_DOCUMENT.md  ← questo
    ├── schema-bomba.md
    ├── manuale-staff.md
    └── checklist-evento.md
```

---

## 🚦 Roadmap di sviluppo

1. ✅ **Game Design Document** (questo file)
2. ⬜ **Modulo iscrizione/liberatoria** — bozza + validazione privacy
3. ⬜ **Codice StickC base** — menu, timer, ESP-NOW, randomizzazione
4. ⬜ **Codice Atom generico** — broadcast con ID stand
5. ⬜ **Missioni 1 + 3** (Messaggi) — primo test RSSI
6. ⬜ **Missione 2** (Bomba) — più complessa, Vibrator HAT + reed
7. ⬜ **Missione 4** (Portale) — pagina web portatile
8. ⬜ **Missione 8** (Arcade) — endless runner
9. ⬜ **Classifica live** — Google Sheet + monitor
10. ⬜ **Test sul campo** — sessione di prova
11. ⬜ **Manuale staff + checklist evento**

---

## 📝 Note finali e punti aperti

- [ ] Definire il **codice bomba** esatto (4 cifre)
- [ ] Finalizzare il **messaggio criptato** della missione 1
- [ ] Preparare **lista indizi** per la missione 5 (uno per staff)
- [ ] Accordarsi con la **Compagnia di Sottomonte** (stand + pagina social per classifica)
- [ ] Definire **layout fisico** area festival
- [ ] **Test batteria** Atom con powerbank
- [ ] Decidere **hashtag ufficiale**
- [ ] Progettare **mini-animazione portale**
- [ ] Definire **set di asce e regole punteggio** missione 9
- [ ] **Acquisto occhiali LED** (10 paia)
- [ ] **Acquisto pettorine reversibili** + pennarello indelebile
- [ ] Definire **procedura pulizia occhiali**
- [ ] Preparare **sacca/contenitore** per kit giocatore
- [ ] **Validare modulo iscrizione/liberatoria** con consulente privacy
- [ ] **Attivare POS** (SumUp o simile) per pagamenti con carta
- [ ] Preparare **setup monitor classifica** (TV + cavo + laptop)
- [ ] Definire **premi** per vincitori giornalieri e di weekend
- [ ] Preparare **procedura gestione minori** (firma genitori)

---

## 🔄 Changelog

**v1.3** — Aggiunta sezione **Economia dell'evento** (prezzo €12, ricavi stimati, cauzione). Aggiunta sezione **Classifica** (nickname pubblico, schermo live alla base + post social Sottomonte). Aggiunta sezione **Modulo iscrizione/liberatoria**. Aggiornato flusso check-in/out con modulo e nickname. Aggiornati costi (~€800-900, ROI < 1 giornata).

**v1.2** — Aggiunto equipaggiamento giocatore: occhiali LED cyberpunk + pettorine reversibili numerate. Foto di gruppo al check-in.

**v1.1** — Rimossa missione "Grido del Samurai", totale 9 missioni. Missione 5 trasformata in "Trova lo Staff". Bersaglio ascia pronto.

**v1.0** — Prima versione completa con 10 missioni.

---

*Documento vivente — aggiornare man mano che il progetto evolve.*
