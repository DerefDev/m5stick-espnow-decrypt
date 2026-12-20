/*
 * ============================================================
 *  SARNANO COMIX QUEST — STAND BOMBA (M5StickC Plus 2)
 *  Ruolo: trasmettitore fisso nella valigetta — Missione 2
 *
 *  Fasi gestite:
 *    IDLE       → valigia chiusa, beacon standard
 *    OPEN       → reed switch apre la valigia (atom_event=1)
 *    CONFIRMED  → BtnA premuto (atom_event=3)
 *    CLOSED     → reed switch chiude la valigia (atom_event=2)
 *    DISARMED   → missione completata, display verde
 *
 *  Beacon inviato ogni 200ms — il bracciale legge l'RSSI
 *  e lo atom_event per pilotare la state-machine lato giocatore.
 *
 *  Hardware:
 *    - M5StickC Plus 2 (display, BtnA)
 *    - Reed switch su G36 (LOW = calamita vicina = valigia CHIUSA)
 *    - BtnA (pulsante frontale M5StickC Plus 2)
 *
 *  BeaconPacket.atom_event:
 *    0 = idle (nessun evento)
 *    1 = valigia aperta
 *    2 = valigia chiusa / richiusa
 *    3 = BtnA premuto (conferma disarmo)
 * ============================================================
 */

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <M5StickCPlus2.h>

// ─── CONFIGURAZIONE STAND ───────────────────────────────────
#define STAND_ID          2           // Missione 2 — Bomba
#define BROADCAST_MS      200         // Intervallo beacon (ms)
#define ESP_NOW_CHANNEL   1

// Pin hardware
#define PIN_REED          36          // Reed switch (INPUT, pulled-up esternamente o pullup interno)
// PIN_BTN_PHYS rimosso: usa M5.BtnA (pulsante frontale integrato)

// Durata minima per cui atom_event rimane != 0 nel beacon
// L'Atom ripete l'evento per ~1 s così il bracciale non perde una singola miss
#define EVENT_HOLD_MS     1200UL

// Indirizzo broadcast ESP-NOW
static const uint8_t BROADCAST_ADDR[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};

// ─── STRUTTURA PACCHETTO BEACON ─────────────────────────────
// DEVE essere identica a quella nel codice bracciale (main_bracciale.cpp)
typedef struct __attribute__((packed)) {
    uint8_t  stand_id;       // ID stand (2)
    uint8_t  mission_type;   // 2 = Bomba
    uint32_t timestamp;      // millis() per debug latenza
    uint8_t  atom_event;     // 0=idle | 1=aperta | 2=chiusa | 3=btn_fisico
    char     pad[2];         // allineamento (era pad[3] nella v1)
} BeaconPacket;

// ─── STATI DELLA VALIGIA ────────────────────────────────────
enum SuitcaseState : uint8_t {
    STATE_IDLE      = 0,   // Valigia chiusa, in attesa
    STATE_OPEN      = 1,   // Valigia aperta, giocatore deve inserire codice
    STATE_CONFIRMED = 2,   // Pulsante fisico premuto, codice inviato
    STATE_CLOSED    = 3,   // Richiusa dopo disarmo → missione completata
    STATE_DISARMED  = 4,   // Display finale, rimane fino a reset manuale
};

// ─── VARIABILI GLOBALI ──────────────────────────────────────
static uint32_t      lastBroadcast   = 0;
static uint32_t      txCount         = 0;
static bool          espNowReady     = false;

static SuitcaseState g_state         = STATE_IDLE;
static uint8_t       g_atomEvent     = 0;       // evento corrente nel beacon
static uint32_t      g_eventStartMs  = 0;       // quando è iniziato l'evento corrente
static bool          g_reedClosed    = true;    // stato attuale del reed
static bool          g_reedPrev      = true;    // stato precedente (edge detection)
// g_btnPrev rimosso: BtnA gestito da M5.update() / wasPressed()

static uint32_t      g_lastDisplayMs = 0;
static uint32_t      g_stateEntryMs  = 0;       // timestamp entrata nello stato attuale

// ─── COLORI ─────────────────────────────────────────────────
static const uint32_t COL_BG       = TFT_BLACK;
static const uint32_t COL_CYAN     = 0x07FF;
static const uint32_t COL_GREEN    = TFT_GREEN;
static const uint32_t COL_RED      = TFT_RED;
static const uint32_t COL_YELLOW   = TFT_YELLOW;
static const uint32_t COL_ORANGE   = 0xFD20;
static const uint32_t COL_GREY     = 0x7BEF;
static const uint32_t COL_DARKGREY = TFT_DARKGREY;

// ─── CALLBACK TX ────────────────────────────────────────────
void onDataSent(const uint8_t *mac, esp_now_send_status_t status) {
    (void)mac; (void)status;   // fire-and-forget
}

// ─── SETUP ESP-NOW ──────────────────────────────────────────
bool setupEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(100);

    esp_wifi_set_channel(ESP_NOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK) return false;

    esp_now_register_send_cb(onDataSent);

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BROADCAST_ADDR, 6);
    peer.channel = ESP_NOW_CHANNEL;
    peer.encrypt = false;

    if (esp_now_add_peer(&peer) != ESP_OK) return false;

    return true;
}

// ─── DISEGNA SCHERMATA ──────────────────────────────────────
void drawScreen() {
    auto &d = M5.Lcd;
    d.fillScreen(COL_BG);

    // ── Riga 0: titolo stand ────────────────────────────────
    d.setTextColor(COL_CYAN, COL_BG);
    d.setTextSize(2);
    d.setCursor(4, 4);
    d.print("STAND #2  BOMBA");

    d.drawFastHLine(0, 24, d.width(), COL_CYAN);

    // ── Riga 1: status ESP-NOW + TX ─────────────────────────
    d.setTextSize(1);
    d.setTextColor(espNowReady ? COL_GREEN : COL_RED, COL_BG);
    d.setCursor(4, 29);
    d.printf("ESP-NOW: %s   TX:%lu",
             espNowReady ? "OK " : "ERR", txCount);

    // ── Riga 2: stato reed switch ────────────────────────────
    d.setTextColor(COL_GREY, COL_BG);
    d.setCursor(4, 42);
    d.printf("Reed: %s   Btn: %s",
             g_reedClosed ? "CHIUSO" : "APERTO",
             M5.BtnA.isPressed() ? "PRESS " : "-----");

    d.drawFastHLine(0, 55, d.width(), 0x2945);

    // ── Riga 3-5: stato principale (grande) ─────────────────
    uint32_t colState;
    const char* line1 = "";
    const char* line2 = "";
    const char* line3 = "";

    switch (g_state) {
        case STATE_IDLE:
            colState = COL_GREY;
            line1 = "IN ATTESA";
            line2 = "Valigia chiusa";
            line3 = "beacon: idle";
            break;
        case STATE_OPEN:
            colState = COL_ORANGE;
            line1 = "VALIGIA APERTA";
            line2 = "Giocatore attivo";
            line3 = "ev: OPEN (1)";
            break;
        case STATE_CONFIRMED:
            colState = COL_YELLOW;
            line1 = "CODICE INVIATO";
            line2 = "Attendi chiusura";
            line3 = "ev: BTN (3)";
            break;
        case STATE_CLOSED:
            colState = COL_GREEN;
            line1 = "RICHIUSA!";
            line2 = "Missione OK";
            line3 = "ev: CLOSED (2)";
            break;
        case STATE_DISARMED:
            colState = COL_GREEN;
            line1 = "** DISARMATA **";
            line2 = "Reset: BtnA";
            line3 = "";
            break;
    }

    d.setTextColor(colState, COL_BG);
    d.setTextSize(2);
    d.setCursor(4, 62);
    d.print(line1);
    d.setTextSize(1);
    d.setTextColor(COL_GREY, COL_BG);
    d.setCursor(4, 82);
    d.print(line2);
    d.setCursor(4, 94);
    d.print(line3);

    // ── Riga 6: atom_event corrente ─────────────────────────
    d.setTextColor(g_atomEvent ? COL_YELLOW : COL_DARKGREY, COL_BG);
    d.setCursor(4, 108);
    d.printf("atom_event: %d", g_atomEvent);

    // ── Tempo nello stato ───────────────────────────────────
    uint32_t inState = (millis() - g_stateEntryMs) / 1000;
    d.setTextColor(0x3186, COL_BG);
    d.setCursor(4, d.height() - 10);
    d.printf("stato da: %lus", inState);

    // ── Pallino TX lampeggiante ─────────────────────────────
    static bool blink = false;
    blink = !blink;
    d.fillCircle(d.width() - 10, 10, 6,
                 blink && espNowReady ? COL_GREEN : COL_DARKGREY);
}

// ─── INVIA BEACON ───────────────────────────────────────────
void sendBeacon() {
    BeaconPacket pkt;
    pkt.stand_id     = STAND_ID;
    pkt.mission_type = 2;
    pkt.timestamp    = millis();
    pkt.atom_event   = g_atomEvent;
    memset(pkt.pad, 0, sizeof(pkt.pad));

    esp_now_send(BROADCAST_ADDR,
                 reinterpret_cast<uint8_t*>(&pkt),
                 sizeof(pkt));
    txCount++;
}

// ─── IMPOSTA EVENTO (con hold timer) ────────────────────────
// L'evento rimane nel beacon per EVENT_HOLD_MS anche se lo stato
// cambia, così il bracciale non perde mai un singolo invio.
void setAtomEvent(uint8_t ev) {
    g_atomEvent    = ev;
    g_eventStartMs = millis();
    Serial.printf("[Stand] atom_event = %d\n", ev);
}

// ─── CAMBIA STATO ───────────────────────────────────────────
void enterState(SuitcaseState s) {
    g_state        = s;
    g_stateEntryMs = millis();
    g_lastDisplayMs = 0;   // forza ridisegno immediato
    Serial.printf("[Stand] -> stato %d\n", (int)s);
}

// ─── SETUP ──────────────────────────────────────────────────
void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);

    Serial.begin(115200);
    {
        uint32_t t0 = millis();
        while (!Serial && millis() - t0 < 1500) delay(10);
    }

    // Configurazione pin hardware
    pinMode(PIN_REED,      INPUT_PULLUP);  // LOW = valigia chiusa

    M5.Lcd.setRotation(3);
    M5.Lcd.setBrightness(180);
    M5.Lcd.fillScreen(COL_BG);
    M5.Lcd.setTextColor(COL_CYAN, COL_BG);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(4, 20);
    M5.Lcd.print("BOOT STAND 2...");

    espNowReady = setupEspNow();
    Serial.printf("[Stand] ESP-NOW: %s\n", espNowReady ? "OK" : "FAIL");

    // Leggi stato iniziale del reed
    g_reedClosed = (digitalRead(PIN_REED) == LOW);
    g_reedPrev   = g_reedClosed;

    enterState(STATE_IDLE);
    drawScreen();
}

// ─── LOOP ────────────────────────────────────────────────────
void loop() {
    M5.update();
    uint32_t now = millis();

    // ── Leggi sensori ────────────────────────────────────────
    bool reedNow = (digitalRead(PIN_REED) == LOW);   // LOW = chiusa

    // ── Rilevamento edge reed switch ────────────────────────
    bool reedOpened = (!reedNow &&  g_reedPrev);   // chiusa→aperta
    bool reedClosed = ( reedNow && !g_reedPrev);   // aperta→chiusa
    g_reedClosed = reedNow;
    g_reedPrev   = reedNow;

    // ── BtnA integrato (M5.update() gestisce il debounce) ────
    bool btnPressed = M5.BtnA.wasPressed();

    // ── State machine ────────────────────────────────────────
    switch (g_state) {

        // ────────────────────────────────────────────────────
        case STATE_IDLE:
        // ────────────────────────────────────────────────────
            // Reed aperto = valigia aperta dal giocatore
            if (reedOpened) {
                setAtomEvent(1);       // event: valigia aperta
                enterState(STATE_OPEN);
            }
            break;

        // ────────────────────────────────────────────────────
        case STATE_OPEN:
        // ────────────────────────────────────────────────────
            // Pulsante fisico premuto = codice OK, conferma disarmo
            if (btnPressed) {
                setAtomEvent(3);       // event: BtnA premuto
                enterState(STATE_CONFIRMED);
            }
            // Se la valigia viene richiusa prima del pulsante
            // → torna in IDLE (il giocatore ha abbandonato)
            if (reedClosed) {
                setAtomEvent(0);
                enterState(STATE_IDLE);
                Serial.println("[Stand] Valigia richiusa senza conferma -> IDLE");
            }
            break;

        // ────────────────────────────────────────────────────
        case STATE_CONFIRMED:
        // ────────────────────────────────────────────────────
            // Reed chiude = valigia richiusa dopo il disarmo
            if (reedClosed) {
                setAtomEvent(2);       // event: valigia chiusa
                enterState(STATE_CLOSED);
            }
            break;

        // ────────────────────────────────────────────────────
        case STATE_CLOSED:
        // ────────────────────────────────────────────────────
            // Dopo un breve delay vai in DISARMED (display finale)
            if (now - g_stateEntryMs > 2000) {
                enterState(STATE_DISARMED);
            }
            break;

        // ────────────────────────────────────────────────────
        case STATE_DISARMED:
        // ────────────────────────────────────────────────────
            // BtnA → reset manuale per la sessione successiva
            if (M5.BtnA.wasPressed()) {
                g_atomEvent = 0;
                txCount     = 0;
                enterState(STATE_IDLE);
                Serial.println("[Stand] Reset manuale -> IDLE");
            }
            break;
    }

    // ── Scadenza hold evento ─────────────────────────────────
    // Dopo EVENT_HOLD_MS azzera l'evento (se non ne è arrivato uno nuovo)
    if (g_atomEvent != 0 && (now - g_eventStartMs) >= EVENT_HOLD_MS) {
        // Non azzeriamo se siamo in CLOSED o DISARMED
        // (il bracciale deve ricevere almeno il close-event una volta)
        if (g_state != STATE_CLOSED && g_state != STATE_DISARMED) {
            g_atomEvent = 0;
        }
    }

    // ── Trasmissione beacon ──────────────────────────────────
    if (now - lastBroadcast >= BROADCAST_MS) {
        lastBroadcast = now;
        sendBeacon();
    }

    // ── Aggiornamento display ────────────────────────────────
    // DISARMED: aggiorna ogni secondo (per "stato da: Xs")
    // Altri stati: ogni 500ms
    uint32_t refreshMs = (g_state == STATE_DISARMED) ? 1000 : 500;
    if (now - g_lastDisplayMs >= refreshMs) {
        g_lastDisplayMs = now;
        drawScreen();
    }

    // ── BtnA (frontale) su M5StickC ─────────────────────────
    // Utile per debug: forza manualmente atom_event=1 (simula apertura reed)
    // BtnA in STATE_IDLE: simula apertura reed (debug senza hardware)
    if (M5.BtnA.wasPressed() && g_state == STATE_IDLE) {
        Serial.println("[Stand] DEBUG BtnA: simula apertura reed");
        reedOpened = true;   // verrà processato al prossimo ciclo
        g_reedPrev = true;
        g_reedClosed = false;
        // Aggiorna subito
        setAtomEvent(1);
        enterState(STATE_OPEN);
    }
}
