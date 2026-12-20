/*
 * ============================================================
 *  SARNANO COMIX QUEST — STAND (M5StickC Plus 2)
 *  Ruolo: trasmettitore fisso, come l'M5Atom nel GDD
 *
 *  Comportamento:
 *    - Si connette come Access Point nascosto per ESP-NOW
 *    - Invia beacon broadcast ogni 200ms con il suo ID stand
 *    - Il bracciale (M5StickC S3) usa l'RSSI per decriptare
 *    - Display mostra stato stand + quanti dispositivi vicini
 * ============================================================
 */


#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <M5StickCPlus2.h>

// ─── CONFIGURAZIONE STAND ───────────────────────────────────
#define STAND_ID        1           // Cambia per ogni stand (1-4)
#define BROADCAST_MS    200         // Intervallo beacon (ms)
#define ESP_NOW_CHANNEL 1

// Indirizzo broadcast ESP-NOW
static const uint8_t BROADCAST_ADDR[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};

// ─── STRUTTURA PACCHETTO BEACON ─────────────────────────────
typedef struct __attribute__((packed)) {
    uint8_t  stand_id;          // ID dello stand
    uint8_t  mission_type;      // 1=Messaggio, 2=Bomba, 3=Portale
    uint32_t timestamp;         // millis() per debug latenza
    char     pad[3];            // padding per allineamento
} BeaconPacket;

// ─── VARIABILI GLOBALI ──────────────────────────────────────
static uint32_t lastBroadcast = 0;
static uint32_t txCount       = 0;
static bool     espNowReady   = false;

// ─── CALLBACK TX (opzionale, solo per debug) ────────────────
void onDataSent(const uint8_t *mac, esp_now_send_status_t status) {
    // Non facciamo nulla: il beacon è fire-and-forget
    (void)mac; (void)status;
}

// ─── SETUP ESP-NOW ──────────────────────────────────────────
bool setupEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(100);

    // Forza canale fisso per stabilità RSSI
    esp_wifi_set_channel(ESP_NOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK) return false;

    esp_now_register_send_cb(onDataSent);

    // Registra peer broadcast
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BROADCAST_ADDR, 6);
    peer.channel  = ESP_NOW_CHANNEL;
    peer.encrypt  = false;

    if (esp_now_add_peer(&peer) != ESP_OK) return false;

    return true;
}

// ─── DISEGNA SCHERMATA STAND ────────────────────────────────
void drawStandScreen() {
    auto &d = M5.Lcd;
    d.fillScreen(TFT_BLACK);

    // Titolo
    d.setTextColor(TFT_CYAN, TFT_BLACK);
    d.setTextSize(2);
    d.setCursor(4, 4);
    d.printf("STAND #%d", STAND_ID);

    // Linea separatrice
    d.drawFastHLine(0, 26, d.width(), TFT_CYAN);

    // Status ESP-NOW
    d.setTextSize(1);
    d.setTextColor(espNowReady ? TFT_GREEN : TFT_RED, TFT_BLACK);
    d.setCursor(4, 32);
    d.print(espNowReady ? "ESP-NOW: OK" : "ESP-NOW: ERR");

    // Contatore TX
    d.setTextColor(TFT_WHITE, TFT_BLACK);
    d.setCursor(4, 46);
    d.printf("TX: %lu", txCount);

    // Icona trasmissione lampeggiante
    static bool blink = false;
    blink = !blink;
    d.fillCircle(d.width() - 10, 10, 6,
                 blink && espNowReady ? TFT_GREEN : TFT_DARKGREY);

    // Messaggio missione corrente
    d.setTextColor(TFT_YELLOW, TFT_BLACK);
    d.setCursor(4, 64);
    d.setTextSize(1);
    d.print("Missaggio I");
    d.setCursor(4, 76);
    d.print("messaggio dallo Spazio");
}

// ─── SETUP ──────────────────────────────────────────────────
void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);

    M5.Lcd.setRotation(3);          // landscape
    M5.Lcd.setBrightness(180);
    M5.Lcd.fillScreen(TFT_BLACK);

    M5.Lcd.setTextColor(TFT_WHITE);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(4, 20);
    M5.Lcd.print("INIZIALIZ...");

    espNowReady = setupEspNow();

    drawStandScreen();
}

// ─── LOOP ────────────────────────────────────────────────────
void loop() {
    M5.update();

    uint32_t now = millis();

    // Invia beacon ogni BROADCAST_MS
    if (now - lastBroadcast >= BROADCAST_MS) {
        lastBroadcast = now;

        BeaconPacket pkt;
        pkt.stand_id     = STAND_ID;
        pkt.mission_type = 1;       // Messaggio dallo Spazio
        pkt.timestamp    = now;
        memset(pkt.pad, 0, sizeof(pkt.pad));

        esp_now_send(BROADCAST_ADDR,
                     reinterpret_cast<uint8_t*>(&pkt),
                     sizeof(pkt));
        txCount++;

        // Aggiorna display ogni 10 beacon (~2 secondi)
        if (txCount % 10 == 0) {
            drawStandScreen();
        }
    }

    // Pulsante A: reset contatore (utile per debug)
    if (M5.BtnA.wasPressed()) {
        txCount = 0;
        drawStandScreen();
    }
}
