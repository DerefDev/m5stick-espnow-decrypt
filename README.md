# Sarnano Comix Quest — Bracciali interattivi ESP-NOW

Caccia al tesoro interattiva **ibrida (elettronica + fisica)** progettata per il festival
**Sarnano Comix**. Ogni giocatore indossa un bracciale M5Stack che riceve i segnali radio
degli stand disseminati nell'area: avvicinandosi a uno stand il bracciale misura la potenza
del segnale (**RSSI**) e la trasforma in meccaniche di gioco — messaggi alieni che si
decriptano progressivamente, una bomba radioattiva che drena la vita, una valigetta da
disinnescare con codice e pulsante fisico.

Stack: **ESP32 / ESP32-S3 · Arduino framework · PlatformIO · ESP-NOW (2.4 GHz) ·
M5Unified / M5GFX · M5StickCPlus2**.

> 📄 È disponibile anche un **[manuale tecnico PDF](docs/Manuale_Tecnico_SarnanoComixQuest.pdf)**
> (17 pagine) con la descrizione dettagliata del codice, e il
> **[Game Design Document](docs/GAME_DESIGN_DOCUMENT.md)** completo dell'evento.

### Schermate del bracciale

| Messaggio in decrittazione | Bomba: zona di pericolo | Bomba: inserimento codice |
|---|---|---|
| ![Segnale medio](docs/screenshot/m1_3_segnale_medio.png) | ![Vita critica](docs/screenshot/m2_4_vita_critica.png) | ![Inserimento codice](docs/screenshot/m2_5_inserimento_codice.png) |

<details>
<summary>Tutte le schermate (missione 1 e missione 2)</summary>

![Panoramica schermate](docs/screenshot/panoramica.png)

Da sinistra a destra, dall'alto in basso: missione 1 da *nessun segnale* a *missione
completata*; missione 2 da *briefing* a *bomba disinnescata* e *game over*.
I singoli file sono in [`docs/screenshot/`](docs/screenshot/).
</details>

> Le schermate sono generate eseguendo il firmware reale del bracciale su PC, con un
> display (240×135, font GLCD di M5GFX) e beacon ESP-NOW simulati.

---

## Indice

1. [Architettura del sistema](#1-architettura-del-sistema)
2. [Protocollo ESP-NOW](#2-protocollo-esp-now)
3. [Le missioni implementate](#3-le-missioni-implementate)
4. [Struttura del repository](#4-struttura-del-repository)
5. [Compilazione e flash](#5-compilazione-e-flash)
6. [Parametri da configurare](#6-parametri-da-configurare)
7. [Stato del progetto e roadmap](#7-stato-del-progetto-e-roadmap)

---

## 1. Architettura del sistema

### 1.1 Panoramica

```
┌────────────────────────────┐                     ┌────────────────────────────────┐
│  STAND (×4)                │                     │  BRACCIALE GIOCATORE (×10)     │
│  M5StickC Plus 2           │   ESP-NOW beacon    │  M5StickC Plus 2 / S3          │
│  + powerbank               │   broadcast 200 ms  │  + Vibrator HAT                │
│                            │ ──────────────────► │                                │
│  • stand_id, mission_type  │   canale fisso 1    │  • RSSI in modalità promiscua  │
│  • atom_event (valigetta)  │   unidirezionale    │  • filtro IIR + zone RSSI      │
│  • reed switch + BtnA (M2) │                     │  • state machine di missione   │
└────────────────────────────┘                     │  • timer 60 min + punteggio    │
                                                   └────────────────────────────────┘
```

Il sistema non usa access point, server o connessione Internet: gli **stand** trasmettono
continuamente un piccolo pacchetto broadcast, i **bracciali** si limitano ad ascoltare.
Tutta la logica di gioco vive sul bracciale.

### 1.2 Dispositivi

| Dispositivo | Hardware | Ruolo |
|---|---|---|
| **Bracciale** | M5StickC S3 (ESP32-S3) / Plus 2 + Vibrator HAT | Riceve i beacon, calcola l'RSSI, gestisce missione, vita, timer e punteggio |
| **Stand Messaggio** | M5StickC Plus 2 + powerbank | Trasmettitore passivo per le missioni 1 e 3 |
| **Stand Bomba** | M5StickC Plus 2 + valigetta + reed switch | Trasmettitore con state machine della valigia (missione 2) |

### 1.3 Prossimità via RSSI

L'RSSI grezzo è molto rumoroso, quindi il bracciale applica un filtro **IIR passa-basso**
(α = 0.2) e, se non riceve pacchetti per 1,5 s, fa decadere lentamente il valore verso
"nessun segnale".
Il valore filtrato viene mappato in 5 zone:

| Zona | RSSI (dBm) | Distanza indicativa | Missione 1 (Messaggio) | Missione 2 (Bomba) |
|---|---|---|---|---|
| 0 | < −80 | > 15 m | `NO SIGNAL` | Nessun effetto |
| 1 | −80 → −75 | 10–15 m | Testo 100% disturbato | La vita inizia a scendere |
| 2 | −75 → −65 | 5–10 m | ~25% caratteri reali | Vibrazione ogni 2 s |
| 3 | −65 → −55 | 2–5 m | ~60% caratteri reali | Vibrazione ogni 0,8 s |
| 4 | > −55 | < 2 m | Messaggio completo, **[A]** per confermare | Vibrazione quasi continua |

> Le soglie dipendono dall'ambiente fisico: vanno **calibrate sul campo** prima dell'evento.

---

## 2. Protocollo ESP-NOW

ESP-NOW è il protocollo peer-to-peer di Espressif che bypassa lo stack TCP/IP: pacchetti
fino a 250 byte, latenza ~1 ms, nessun access point necessario.

### 2.1 Struttura del pacchetto

Stand e bracciali condividono la stessa struttura `packed`. **Deve restare identica** in
tutti i firmware:

```cpp
typedef struct __attribute__((packed)) {
    uint8_t  stand_id;      // ID dello stand (1, 2, 3...)
    uint8_t  mission_type;  // 1 = Messaggio, 2 = Bomba
    uint32_t timestamp;     // millis() — debug latenza
    uint8_t  atom_event;    // 0 = idle | 1 = valigia aperta | 2 = valigia chiusa | 3 = pulsante
    char     pad[2];        // allineamento
} BeaconPacket;
```

Il campo `atom_event` occupa il primo byte di quello che nella prima versione era
`pad[3]`: il formato è **retrocompatibile**, gli stand con il layout originale inviano
`atom_event = 0`.

### 2.2 Lettura dell'RSSI

La callback ESP-NOW standard non espone l'RSSI. Il bracciale attiva quindi la
**modalità promiscua Wi-Fi**: una callback in IRAM legge `rx_ctrl.rssi` di ogni frame,
e la callback ESP-NOW associa quel valore al pacchetto solo se `stand_id` corrisponde
allo stand della missione attiva.

---

## 3. Le missioni implementate

### 3.1 📡 Missione 1 / 3 — Messaggio dallo Spazio

Il bracciale mostra una trasmissione aliena criptata. Ad ogni frame
`buildDisplayBuffer()` decide carattere per carattere se mostrare il carattere reale o
rumore casuale, con una probabilità interpolata tra le zone RSSI: più ci si avvicina, più
il messaggio diventa leggibile. In zona 4 il giocatore preme **[A]** e ottiene **+100
punti**. Il testo viene impaginato con word-wrap automatico e ridimensionamento del font
per il display piccolo.

La missione 3 riusa lo stesso firmware cambiando `STAND_ID` / `TARGET_STAND_ID` a `3`.

### 3.2 ☢️ Missione 2 — Bomba Radioattiva

La missione più articolata: coordina la state machine della valigetta (stand) con quella
del bracciale tramite il campo `atom_event`.

| Fase | Display | Azione del giocatore | Transizione |
|---|---|---|---|
| `BOMB_BRIEFING` | Area e codice da memorizzare | **[A]** per iniziare | → `SEARCHING` |
| `BOMB_SEARCHING` | Vita, zona, messaggi di pericolo | Trovare la valigetta | valigia aperta → `DISARMING` |
| `BOMB_DISARMING` | 4 cifre | **[A]** scorre 0–9, **[B]** conferma | codice corretto → `WAIT_BTN` |
| `BOMB_WAIT_BTN` | "Premi il pulsante" | Pulsante sullo stand | pulsante → `CLOSING` |
| `BOMB_CLOSING` | Countdown 10 s | Richiudere la valigetta | valigia chiusa → `COMPLETE` |
| `BOMB_COMPLETE` | Bomba disarmata + punti | — | fino allo scadere del timer |
| `BOMB_GAMEOVER` | `SEI ESPLOSO` | Attendere | dopo 30 s → `BRIEFING` |

- **Drain vita:** entrati in zona pericolo la vita scende da 100% a 0% in 60 s. Il lock
  è permanente per la run: allontanarsi non ferma il conto alla rovescia.
- **Effetti:** vibrazione "radar" sempre più frequente, overlay glitch sotto il 50% di
  vita (doppio sotto il 25%).
- **Punteggio:** +200 punti, +50 bonus se si disinnesca con vita > 50%.

Lo stand bomba legge un **reed switch su G36** (valigetta aperta/chiusa) e il pulsante
frontale **BtnA**, e mantiene ogni evento nel beacon per `EVENT_HOLD_MS` (1,2 s) così che
il bracciale non perda un singolo pacchetto.

### 3.3 Funzioni comuni del bracciale

- **Timer di sessione 60 min** sempre visibile: ciano → giallo (< 5 min) → rosso
  lampeggiante (< 1 min), poi schermata **STOP** con riepilogo punti.
- **Vibrazione non bloccante** (basata su `millis()`) con pattern diversi per missione.
- **Fix ESP32-S3:** `Serial.begin()` dopo `M5.begin()` (evita bootloop), timeout di
  1,5 s sull'USB CDC per funzionare senza PC collegato.

---

## 4. Struttura del repository

```
m5stick-espnow-decrypt/
├── bracciale/                  Firmware bracciale giocatore (ESP32-S3)
│   ├── platformio.ini
│   └── src/main.cpp            Missioni 1 e 2, timer, punteggio, vibrazione
├── stand_missione1/            Firmware stand Messaggio dallo Spazio (M1 / M3)
│   ├── platformio.ini
│   └── src/main.cpp
├── stand_missione2/            Firmware stand Bomba Radioattiva (M2)
│   ├── platformio.ini
│   └── src/main.cpp
└── docs/
    ├── screenshot/             Schermate del bracciale (missioni 1 e 2)
    ├── GAME_DESIGN_DOCUMENT.md Game design completo dell'evento (v1.3)
    ├── Manuale_Tecnico_SarnanoComixQuest.pdf
    └── Manuale_Tecnico_SarnanoComixQuest.docx
```

Ogni cartella firmware è un progetto PlatformIO indipendente.

---

## 5. Compilazione e flash

### 5.1 Requisiti

- [VS Code](https://code.visualstudio.com/) con estensione **PlatformIO IDE**, oppure
  PlatformIO Core da riga di comando (`pip install platformio`)
- Cavo USB-C dati
- Su Linux: permessi sulla porta seriale (gruppo `dialout` o regole udev PlatformIO)

Le librerie (`M5Unified`, `M5GFX`, `M5StickCPlus2`) vengono scaricate automaticamente
da PlatformIO alla prima compilazione.

### 5.2 Flash degli stand

```bash
# Stand Missione 1 (STAND_ID = 1)
cd stand_missione1
pio run -t upload

# Stand Missione 3: stesso firmware, impostare STAND_ID = 3 in src/main.cpp
pio run -t upload

# Stand Missione 2 — Bomba (STAND_ID = 2 già impostato)
cd ../stand_missione2
pio run -t upload
```

### 5.3 Flash dei bracciali

In `bracciale/src/main.cpp` impostare la missione desiderata:

```cpp
#define MISSION_ID  2   // 1 = Messaggio Spazio | 2 = Bomba
```

Per la missione 3 usare `MISSION_ID 1` con `TARGET_STAND_ID 3`. Poi:

```bash
cd bracciale
pio run -t upload
```

Solo il codice della missione selezionata viene compilato (blocchi `#if MISSION_ID == N`).

### 5.4 Verifica

- **Monitor seriale** a 115200 baud (`pio device monitor`): log con prefissi `[Stand]`,
  `[M1]`, `[M2]`.
- **Display stand:** pallino verde lampeggiante = ESP-NOW attivo, rosso = errore.
- **Display bracciale:** il valore RSSI in basso deve salire avvicinandosi allo stand.

---

## 6. Parametri da configurare

| Costante | File | Valore attuale | Note |
|---|---|---|---|
| `MISSION_ID` | `bracciale` | `2` | Missione del bracciale |
| `TARGET_STAND_ID` | `bracciale` | `1` / `2` | `3` per la missione 3 |
| `STAND_ID` | `stand_missione1` | `1` | `3` per la missione 3 |
| `SECRET_MSG` | `bracciale` | `"messaggio dallo Spazio"` | **Da finalizzare** |
| `BOMB_CODE[4]` | `bracciale` | `{7, 3, 9, 2}` | **Da finalizzare** |
| `BOMB_AREA` | `bracciale` | `"SETTORE ALFA"` | Nome dell'area fisica |
| `VITA_DRAIN_MS` | `bracciale` | `60000` | Vita 100% → 0% |
| `GAMEOVER_RESET_MS` | `bracciale` | `30000` | Reset dopo game over |
| `TIMER_DURATION_MS` | `bracciale` | 60 min | Durata sessione |
| `RSSI_ZONE0..3` | `bracciale` | `-80 / -75 / -65 / -55` | Calibrare in loco |
| `RSSI_SMOOTH` | `bracciale` | `0.2` | Fattore filtro IIR |
| `BROADCAST_MS` | stand | `200` | Intervallo beacon |
| `EVENT_HOLD_MS` | `stand_missione2` | `1200` | Persistenza evento valigetta |
| `ESP_NOW_CHANNEL` | tutti | `1` | Deve coincidere su tutti i dispositivi |

---

## 7. Stato del progetto e roadmap

| Componente | Stato |
|---|---|
| Game Design Document v1.3 | ✅ Completo |
| Stand Missione 1 / 3 — Messaggio dallo Spazio | ✅ Funzionante |
| Stand Missione 2 — Bomba Radioattiva | ✅ Funzionante |
| Bracciale — Missioni 1 e 2 | ✅ Funzionante |
| Timer di sessione, punteggio, vibrazione | ✅ Implementato |
| Missione 4 — Portale (pagina web in kiosk mode) | ⬜ Da sviluppare |
| Missione 8 — Arcade di Sgrunf ([SgrunfRunner](https://github.com/DerefDev/SgrunfRunner)) | ✅ Repository separato |
| Missioni 5, 6, 7, 9 (social e fisiche) | ⬜ Gestite dallo staff |
| Ordine missioni randomizzato da MAC address | ⬜ Da sviluppare |
| Classifica live | ⬜ Da sviluppare |
| Test sul campo e calibrazione RSSI | ⬜ Da fare |

**Note tecniche aperte**

- Codice bomba e messaggio della missione 1 sono ancora segnaposto.
- Autonomia del bracciale (batteria 200 mAh) stimata in 1–2 ore: ricarica tra le sessioni.
- La configurazione degli stand usa `board = m5stick-c` con la libreria `M5StickCPlus2`:
  verificare la compatibilità con la versione della libreria al momento del build.
