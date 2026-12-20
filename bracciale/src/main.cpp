/*
 * ============================================================
 *  SARNANO COMIX QUEST — BRACCIALE (M5StickC Plus 2 / S3)
 * ============================================================
 *
 *  ★ COME USARE: imposta MISSION_ID = 1 o 2, poi flasha.
 *      1 = Messaggio dallo Spazio  (stand 1 o 3)
 *      2 = Bomba Radioattiva       (stand 2)
 *
 *  FIX v3 mantenuti:
 *   - Serial.begin() DOPO M5.begin()  (evita bootloop su S3)
 *   - Timeout 1.5s CDC per funzionare senza PC collegato
 *   - esp_wifi_set_channel() senza check return
 *
 *  MODIFICHE rispetto all'originale:
 *   - BeaconPacket: pad[3] → atom_event + pad[2]
 *     (retrocompatibile: l'Atom con pad[3] invia atom_event=0 di default)
 *   - VIB[] rinominato VIB_MSG[]; aggiunto VIB_BOMB[]
 *   - vibUpdate() ora riceve const VibPattern* come primo argomento
 *   - Tutto il codice Missione 2 è dentro #if MISSION_ID == 2
 * ============================================================
 */

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <cstring>
#include <cstdlib>

// ═══════════════════════════════════════════════════════════
//  ★  SELEZIONA MISSIONE  (unico valore da cambiare)
// ═══════════════════════════════════════════════════════════
#define MISSION_ID  2   // 1 = Messaggio Spazio | 2 = Bomba

// ───────────────────────────────────────────────────────────
//  Configurazione Missione 1 — Messaggio dallo Spazio
// ───────────────────────────────────────────────────────────
#if MISSION_ID == 1
  #define TARGET_STAND_ID   1               // cambia a 3 per la terza missione
  static const char SECRET_MSG[] = "messaggio dallo Spazio";
#endif

// ───────────────────────────────────────────────────────────
//  Configurazione Missione 2 — Bomba Radioattiva
// ───────────────────────────────────────────────────────────
#if MISSION_ID == 2
  #define TARGET_STAND_ID   2
  static const char SECRET_MSG[] = "";      // non usato in M2
  static const uint8_t  BOMB_CODE[4]      = {7, 3, 9, 2};  // ← FINALIZZA
  static const char*    BOMB_AREA         = "SETTORE ALFA";
  static const uint32_t VITA_DRAIN_MS     = 60000UL;   // 100 → 0 in 60 s
  static const uint32_t GAMEOVER_RESET_MS = 30000UL;   // auto-reset dopo KO
#endif

static const int MSG_LEN = (int)(sizeof(SECRET_MSG) - 1);

// ═══════════════════════════════════════════════════════════
//  HARDWARE E PROTOCOLLO COMUNE
// ═══════════════════════════════════════════════════════════
static const bool VIBRATION_ENABLED = true;
#define VIBRATOR_PIN  0   // Hat2-Bus, fila interna G0

#define ESP_NOW_CHANNEL  1
#define RSSI_TIMEOUT_MS  1500
#define RSSI_SMOOTH      0.2f
#define RSSI_ZONE0      -80
#define RSSI_ZONE1      -75   // soglia "zona pericolo" per la bomba
#define RSSI_ZONE2      -65
#define RSSI_ZONE3      -55

// NB: colori RGB565 come uint16_t. Con M5GFX un uint32_t viene interpretato come RGB888.
static const uint16_t COL_BG   = 0x0000;
static const uint16_t COL_CYAN = 0x07FF;

// ═══════════════════════════════════════════════════════════
//  PARAMETRI ZONA (usati da Missione 1)
// ═══════════════════════════════════════════════════════════
struct ZoneParams {
    float    decryptProb;
    uint32_t glitchMs;
    const char* label;
    uint16_t colNoise;
    uint16_t colReal;
};
static const ZoneParams ZONES[5] = {
    { 0.00f, 500, "NO SIGNAL",      0xF800, 0xF800 },
    { 0.00f, 500, "SEGNALE DEBOLE", 0xF800, 0xF800 },
    { 0.25f, 250, "SEGNALE MEDIO",  0xFD20, 0xFD20 },
    { 0.60f, 120, "SEGNALE FORTE",  0xFFE0, TFT_WHITE },
    { 1.00f,  60, "SEGNALE PIENO",  0x07FF, 0x07FF },
};

// ═══════════════════════════════════════════════════════════
//  PATTERN VIBRAZIONE
// ═══════════════════════════════════════════════════════════
struct VibPattern { uint32_t onMs; uint32_t offMs; };

// Missione 1: radar di avvicinamento (silenzio nelle zone 0-1)
static const VibPattern VIB_MSG[5] = {
    {   0,     0 },   // zona 0 — silenzio
    {   0,     0 },   // zona 1 — silenzio
    {  60,  6000 },   // zona 2 — impulso breve ogni 6 s
    { 120,  3000 },   // zona 3 — ogni 3 s
    { 200,  1200 },   // zona 4 — ogni 1.2 s
};

// Missione 2: radar bomba (parte già dalla zona 1, cresce rapidamente)
static const VibPattern VIB_BOMB[5] = {
    {   0,     0 },   // zona 0 — fuori portata
    {  80,  4000 },   // zona 1 — zona pericolo, ogni 4 s
    { 100,  2000 },   // zona 2 — ogni 2 s
    { 150,   800 },   // zona 3 — ogni 0.8 s
    { 200,   250 },   // zona 4 — quasi continuo
};

// ═══════════════════════════════════════════════════════════
//  BEACON PACKET  (prodotto dall'M5Atom)
// ═══════════════════════════════════════════════════════════
//  atom_event: 0=idle | 1=valigia_aperta | 2=valigia_chiusa | 3=btn_fisico
//  NB: il campo atom_event occupa pad[0] del vecchio struct → retrocompatibile
typedef struct __attribute__((packed)) {
    uint8_t  stand_id;
    uint8_t  mission_type;   // 1=messaggio, 2=bomba
    uint32_t timestamp;
    uint8_t  atom_event;     // evento speciale dall'Atom
    char     pad[2];
} BeaconPacket;

// ═══════════════════════════════════════════════════════════
//  STATO GLOBALE COMUNE
// ═══════════════════════════════════════════════════════════
static volatile int      g_rawRssi     = RSSI_ZONE0 - 10;
static volatile bool     g_pktReceived = false;
static volatile uint32_t g_lastPktMs   = 0;
static volatile int      g_promiscRssi = RSSI_ZONE0 - 10;
static volatile uint8_t  g_atomEvent   = 0;   // consumato nel loop principale

static float    g_smoothRssi   = (float)(RSSI_ZONE0 - 10);
static uint32_t g_timerStartMs = 0;
static const uint32_t TIMER_DURATION_MS = 60UL * 60UL * 1000UL;  // 60 min
static uint32_t g_lastDisplay  = 0;

static bool     g_vibOn      = false;
static uint32_t g_vibLastMs  = 0;
static bool     g_vibStopped = false;

// ═══════════════════════════════════════════════════════════
//  STATO MISSIONE 1
// ═══════════════════════════════════════════════════════════
#if MISSION_ID == 1
static bool g_missionDone = false;
static char g_displayBuf[MSG_LEN > 0 ? MSG_LEN + 1 : 2];
static const char NOISE_CHARS[] = "@#$%&*!?><~^+=[]{}|\\/:;.,`'\"-_01";
static const int  NOISE_LEN     = (int)(sizeof(NOISE_CHARS) - 1);
#endif

// ═══════════════════════════════════════════════════════════
//  STATO MISSIONE 2
// ═══════════════════════════════════════════════════════════
#if MISSION_ID == 2
enum BombPhase : uint8_t {
    BOMB_BRIEFING  = 0,   // Fase A — mostra codice da memorizzare
    BOMB_SEARCHING = 1,   // Fase B — cerca la valigia, vita drena
    BOMB_DISARMING = 2,   // Fase C — valigia aperta, inserisci codice
    BOMB_WAIT_BTN  = 3,   // Codice ok, attendi pulsante fisico sull'Atom
    BOMB_CLOSING   = 4,   // Fase D — richiudi la valigia
    BOMB_COMPLETE  = 5,   // Missione completata
    BOMB_GAMEOVER  = 6    // Vita = 0
};

static BombPhase g_bombPhase      = BOMB_BRIEFING;
static float     g_vita           = 100.0f;
static uint32_t  g_vitaLastMs     = 0;
static bool      g_inDangerZone   = false;   // lock anti-multigiocatore

static uint8_t   g_codeEntry[4]   = {0, 0, 0, 0};
static int       g_codePos        = 0;       // cifra corrente (0-3)

static uint32_t  g_phaseChangedMs = 0;
#endif

// ═══════════════════════════════════════════════════════════
//  VIBRAZIONE
// ═══════════════════════════════════════════════════════════
void vibSetup() {
    digitalWrite(VIBRATOR_PIN, LOW);
    pinMode(VIBRATOR_PIN, OUTPUT);
    digitalWrite(VIBRATOR_PIN, LOW);
}

void vibStop() {
    g_vibOn      = false;
    g_vibStopped = true;
    digitalWrite(VIBRATOR_PIN, LOW);
}

// patterns: puntatore ad array di 5 VibPattern (una entry per zona 0..4)
void vibUpdate(const VibPattern* patterns, int zone, uint32_t now) {
    if (!VIBRATION_ENABLED || g_vibStopped || !M5.Display.getBrightness()) {
        if (g_vibOn) { g_vibOn = false; digitalWrite(VIBRATOR_PIN, LOW); }
        return;
    }
    const VibPattern& p = patterns[zone];
    if (p.onMs == 0) {
        if (g_vibOn) { g_vibOn = false; digitalWrite(VIBRATOR_PIN, LOW); }
        return;
    }
    uint32_t elapsed = now - g_vibLastMs;
    if (g_vibOn) {
        if (elapsed >= p.onMs) {
            g_vibOn = false; g_vibLastMs = now;
            digitalWrite(VIBRATOR_PIN, LOW);
        }
    } else {
        if (elapsed >= p.offMs) {
            g_vibOn = true; g_vibLastMs = now;
            digitalWrite(VIBRATOR_PIN, HIGH);
        }
    }
}

// ═══════════════════════════════════════════════════════════
//  ESP-NOW
// ═══════════════════════════════════════════════════════════
void IRAM_ATTR promiscuousCallback(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA) return;
    const wifi_promiscuous_pkt_t* p =
        reinterpret_cast<const wifi_promiscuous_pkt_t*>(buf);
    g_promiscRssi = p->rx_ctrl.rssi;
}

void IRAM_ATTR onDataRecv(const uint8_t* mac, const uint8_t* data, int len) {
    if (len < (int)sizeof(BeaconPacket)) return;
    const BeaconPacket* pkt = reinterpret_cast<const BeaconPacket*>(data);
    if (pkt->stand_id != TARGET_STAND_ID) return;
    g_rawRssi     = g_promiscRssi;
    g_pktReceived = true;
    g_lastPktMs   = millis();
    if (pkt->atom_event != 0)
        g_atomEvent = pkt->atom_event;   // l'ultimo evento ricevuto vince
}

bool setupEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(100);
    esp_wifi_set_channel(ESP_NOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (esp_now_init() != ESP_OK) return false;
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_promiscuous_rx_cb(promiscuousCallback);
    esp_now_register_recv_cb(
        reinterpret_cast<esp_now_recv_cb_t>(onDataRecv));
    return true;
}

// ═══════════════════════════════════════════════════════════
//  RSSI → ZONA
// ═══════════════════════════════════════════════════════════
int rssiToZone(float rssi) {
    if (rssi < RSSI_ZONE0) return 0;
    if (rssi < RSSI_ZONE1) return 1;
    if (rssi < RSSI_ZONE2) return 2;
    if (rssi < RSSI_ZONE3) return 3;
    return 4;
}

float rssiToProgress(float rssi) {
    if (rssi <= RSSI_ZONE0) return 0.0f;
    if (rssi >= RSSI_ZONE3) return 1.0f;
    return (rssi - (float)RSSI_ZONE0) / (float)(RSSI_ZONE3 - RSSI_ZONE0);
}

// ═══════════════════════════════════════════════════════════
//  SCHERMATE COMUNI
// ═══════════════════════════════════════════════════════════

// Timer MM:SS centrato (y 0..17) + batteria a destra
void drawTimer() {
    auto& d = M5.Display;
    uint32_t elapsed   = millis() - g_timerStartMs;
    uint32_t remaining = (elapsed >= TIMER_DURATION_MS)
                         ? 0 : (TIMER_DURATION_MS - elapsed);
    uint32_t secs = remaining / 1000;
    uint32_t mins = secs / 60;
    secs %= 60;

    uint16_t colTimer = COL_CYAN;
    if (remaining == 0 || mins < 1)
        colTimer = (millis() / 500) % 2 == 0 ? 0xF800 : 0x3000;
    else if (mins < 5)
        colTimer = 0xFFE0;

    d.fillRect(0, 0, d.width(), 18, COL_BG);
    char tbuf[8];
    snprintf(tbuf, sizeof(tbuf), "%02u:%02u", mins, secs);
    d.setTextSize(2);
    d.setTextColor(colTimer, COL_BG);
    d.setCursor((d.width() - 5 * 12) / 2, 1);
    d.print(tbuf);

    int      bat    = M5.Power.getBatteryLevel();
    uint16_t colBat = (bat > 20) ? 0x07E0 : (bat > 10) ? 0xFFE0 : 0xF800;
    char bbuf[6];
    snprintf(bbuf, sizeof(bbuf), "%d%%", bat);
    d.setTextSize(1);
    d.setTextColor(colBat, COL_BG);
    d.setCursor(d.width() - (int)strlen(bbuf) * 6 - 2, 6);
    d.print(bbuf);
}

// Barra segnale 4-segmenti (y 21..29), usata solo dalla Missione 1
void drawSignalBar(int zone) {
    auto& d = M5.Display;
    const int barX = 36, barY = 21, barH = 9;
    const int totalW = d.width() - barX - 2;
    const int innerW = totalW - 2;
    const int innerX = barX + 1;
    const int innerY = barY + 1;
    const int innerH = barH - 2;
    static const uint16_t segColors[4] = { 0xF800, 0xFD20, 0xFFE0, 0x07FF };
    d.fillRect(innerX, innerY, innerW, innerH, 0x2104);
    for (int i = 0; i < 4; i++) {
        if (zone <= i) break;
        int x0 = innerX + (innerW * i)       / 4;
        int x1 = innerX + (innerW * (i + 1)) / 4;
        d.fillRect(x0, innerY, x1 - x0, innerH, segColors[i]);
    }
    d.drawRect(barX, barY, totalW, barH, 0x7BEF);
}

// ═══════════════════════════════════════════════════════════
//  SCHERMATE MISSIONE 1
// ═══════════════════════════════════════════════════════════
#if MISSION_ID == 1

static int nextWordLen(const char* src, int start, int total) {
    if (start >= total) return 0;
    if (src[start] == ' ') return 1;
    int len = 0;
    for (int i = start; i < total && src[i] != ' '; i++) len++;
    return len;
}

void buildDisplayBuffer(float decryptProb, uint32_t frame) {
    srand((unsigned)frame * 1337u);
    for (int i = 0; i < MSG_LEN; i++) {
        float roll = (float)(rand() % 1000) / 1000.0f;
        g_displayBuf[i] = (roll < decryptProb)
            ? SECRET_MSG[i]
            : NOISE_CHARS[rand() % NOISE_LEN];
    }
    g_displayBuf[MSG_LEN] = '\0';
}

void drawMessageArea(int areaX, int areaY, int areaW, int areaH, int zone) {
    auto& d = M5.Display;
    const ZoneParams& zp = ZONES[zone];

    for (int sz = 2; sz >= 1; sz--) {
        int charW = 6 * sz, charH = 8 * sz;
        int cols  = areaW / charW;
        if (cols < 1) cols = 1;

        int simX = 0, simRows = 1, i = 0;
        while (i < MSG_LEN) {
            int wlen = nextWordLen(g_displayBuf, i, MSG_LEN);
            if (simX > 0 && simX + wlen > cols) { simX = 0; simRows++; }
            for (int j = 0; j < wlen && i < MSG_LEN; j++, i++) {
                if (g_displayBuf[i] == ' ' && simX == 0) continue;
                simX++;
                if (simX >= cols && i + 1 < MSG_LEN) {
                    simX = 0;
                    if (j + 1 < wlen) simRows++;
                }
            }
        }

        if (simRows * charH <= areaH || sz == 1) {
            d.fillRect(areaX, areaY, areaW, areaH, COL_BG);
            d.setTextSize(sz);
            int x = areaX, y = areaY, col = 0;
            i = 0;
            while (i < MSG_LEN) {
                int wlen = nextWordLen(g_displayBuf, i, MSG_LEN);
                if (col > 0 && g_displayBuf[i] != ' ' && col + wlen > cols) {
                    x = areaX; y += charH + 2; col = 0;
                }
                if (col == 0 && g_displayBuf[i] == ' ') { i++; continue; }
                if (y + charH > areaY + areaH) break;
                bool isReal = (g_displayBuf[i] == SECRET_MSG[i]);
                d.setTextColor(isReal ? zp.colReal : zp.colNoise, COL_BG);
                d.drawChar(g_displayBuf[i], x, y);
                x += charW; col++; i++;
                if (col >= cols && i < MSG_LEN) { x = areaX; y += charH + 2; col = 0; }
            }
            return;
        }
    }
}

void drawMainScreen(int zone, float progress) {
    auto& d = M5.Display;
    const ZoneParams& zp = ZONES[zone];

    drawTimer();

    d.fillRect(0, 18, d.width(), 14, COL_BG);
    d.setTextSize(1);
    d.setTextColor(0x7BEF, COL_BG);
    d.setCursor(2, 20);
    d.print("SIG:");
    drawSignalBar(zone);

    d.fillRect(0, 32, d.width(), 11, COL_BG);
    d.setTextSize(1);
    d.setTextColor(zp.colNoise, COL_BG);
    d.setCursor(2, 33);
    d.print(zp.label);
    d.drawFastHLine(0, 43, d.width(), 0x2945);

    int msgAreaY = 45;
    int msgAreaH = d.height() - msgAreaY - 26;
    if (msgAreaH < 18) msgAreaH = 18;
    drawMessageArea(2, msgAreaY, d.width() - 4, msgAreaH, zone);

    int hintY = d.height() - 25;
    d.fillRect(0, hintY, d.width(), 12, COL_BG);
    if (zone == 4) {
        d.setTextSize(1);
        d.setTextColor(COL_CYAN, COL_BG);
        d.setCursor(2, hintY + 1);
        d.print("[ A ] MEMORIZZA");
    }

    d.setTextSize(1);
    d.setTextColor(0x3186, COL_BG);
    d.fillRect(0, d.height() - 12, d.width(), 12, COL_BG);
    d.setCursor(2, d.height() - 10);
    d.printf("RSSI:%d Z:%d P:%.0f%%", (int)g_smoothRssi, zone, progress * 100.0f);
}

void drawNoSignalScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();
    // Barra segnale in alto (stesso layout di drawMainScreen), testo sotto
    d.setTextSize(1);
    d.setTextColor(0x7BEF, COL_BG);
    d.setCursor(2, 20);
    d.print("SIG:");
    drawSignalBar(0);
    d.drawFastHLine(0, 43, d.width(), 0x2945);

    d.setTextColor(0xF800, COL_BG);
    d.setTextSize(2);
    d.setCursor(4, 50);
    d.print("NO SIGNAL");
    d.setTextSize(1);
    d.setTextColor(0x7BEF, COL_BG);
    d.setCursor(4, 74);
    d.print("Cerca la trasmissione");
    d.setCursor(4, 86);
    d.print("nel settore indicato");
    static uint8_t dots = 0;
    dots = (dots + 1) % 4;
    d.setCursor(4, 102);
    d.setTextColor(0xF800, COL_BG);
    for (uint8_t i = 0; i < dots; i++) d.print(".");
}

void drawCompletedScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);

    d.setTextColor(COL_CYAN, COL_BG);
    d.setTextSize(2);
    d.setCursor(2, 4);
    d.print("MISSIONE");
    d.setCursor(2, 22);
    d.print("COMPLETATA");
    d.drawFastHLine(0, 42, d.width(), COL_CYAN);

    d.setTextSize(1);
    d.setTextColor(TFT_WHITE, COL_BG);
    d.setCursor(2, 46);
    d.print("Codice intercettato:");

    const int areaX = 2, areaY = 56;
    const int areaW = d.width() - 4;
    const int areaH = d.height() - areaY - 16;

    for (int sz = 2; sz >= 1; sz--) {
        int charW = 6 * sz, charH = 8 * sz;
        int cols  = areaW / charW;
        if (cols < 1) cols = 1;

        int simX = 0, simRows = 1, i = 0;
        while (i < MSG_LEN) {
            int wlen = 0;
            if (SECRET_MSG[i] == ' ') { wlen = 1; }
            else { for (int j = i; j < MSG_LEN && SECRET_MSG[j] != ' '; j++) wlen++; }
            if (simX > 0 && simX + wlen > cols) { simX = 0; simRows++; }
            for (int j = 0; j < wlen && i < MSG_LEN; j++, i++) {
                if (SECRET_MSG[i] == ' ' && simX == 0) continue;
                simX++;
                if (simX >= cols && i + 1 < MSG_LEN) { simX = 0; simRows++; }
            }
        }

        if (simRows * charH <= areaH || sz == 1) {
            d.setTextSize(sz);
            d.setTextColor(COL_CYAN, COL_BG);
            int x = areaX, y = areaY, col = 0;
            i = 0;
            while (i < MSG_LEN) {
                int wlen = 0;
                if (SECRET_MSG[i] == ' ') { wlen = 1; }
                else { for (int j = i; j < MSG_LEN && SECRET_MSG[j] != ' '; j++) wlen++; }
                if (col > 0 && SECRET_MSG[i] != ' ' && col + wlen > cols) {
                    x = areaX; y += charH + 2; col = 0;
                }
                if (col == 0 && SECRET_MSG[i] == ' ') { i++; continue; }
                if (y + charH > areaY + areaH) break;
                d.drawChar(SECRET_MSG[i], x, y);
                x += charW; col++; i++;
                if (col >= cols && i < MSG_LEN) { x = areaX; y += charH + 2; col = 0; }
            }
            break;
        }
    }

    d.setTextSize(1);
    d.setTextColor(0x07E0, COL_BG);
    d.setCursor(2, d.height() - 12);
    d.print("+100 PUNTI");
}

#endif  // MISSION_ID == 1

// ═══════════════════════════════════════════════════════════
//  SCHERMATE MISSIONE 2
// ═══════════════════════════════════════════════════════════
#if MISSION_ID == 2

// Glitch visivo quando la vita è bassa (< 50%)
void drawGlitchOverlay(float vita) {
    if (vita > 50.0f) return;
    auto& d = M5.Display;
    int n = (vita < 25.0f) ? 8 : 4;
    srand((unsigned)(millis() / 80));
    for (int i = 0; i < n; i++) {
        int gx = rand() % d.width();
        int gy = 20 + rand() % (d.height() - 20);
        int gw = 2 + rand() % 20;
        int gh = 1 + rand() % 3;
        uint16_t gc = (rand() % 3 == 0) ? 0xF800
                    : (rand() % 2 == 0) ? 0xFD20
                    : 0x0000;
        d.fillRect(gx, gy, gw, gh, gc);
    }
}

// ── Fase A: Briefing ───────────────────────────────────────
// Mostra area e codice da memorizzare. [A] = avvia missione.
void drawBombBriefingScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();

    bool blink = (millis() / 400) % 2 == 0;
    d.setTextColor(blink ? 0xF800 : 0xFD20, COL_BG);
    d.setTextSize(2);
    d.setCursor(2, 20);
    d.print("** DISATTIVA **");
    d.setCursor(2, 38);
    d.print("  LA BOMBA!");

    d.drawFastHLine(0, 57, d.width(), 0x3000);

    d.setTextSize(1);
    d.setTextColor(0xFD20, COL_BG);
    d.setCursor(2, 61);
    d.printf("AREA: %s", BOMB_AREA);

    d.setTextColor(TFT_WHITE, COL_BG);
    d.setCursor(2, 73);
    d.print("CODICE DA MEMORIZZARE:");

    // Cifre grandi centrate (size 3 = 18×24 px per char)
    const int cw = 18, gap = 6;
    const int totalW = 4 * cw + 3 * gap;
    int cx = (d.width() - totalW) / 2;
    d.setTextSize(3);
    d.setTextColor(0xFFE0, COL_BG);
    for (int i = 0; i < 4; i++) {
        d.setCursor(cx + i * (cw + gap), 84);
        d.printf("%d", BOMB_CODE[i]);
    }

    d.setTextSize(1);
    d.setTextColor(0x4A49, COL_BG);
    d.setCursor(2, 112);
    d.print("Ricorda il codice!");

    d.setTextColor(0x07E0, COL_BG);
    d.setCursor(2, d.height() - 12);
    d.print("[A] AVVIA MISSIONE");
}

// ── Fase B: Zona pericolo, vita drena ─────────────────────
void drawBombSearchingScreen(int zone, float vita) {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();

    // Vita bar compatta: "VITA: [══════   ] XX%"  (y 19..28)
    uint16_t colV = (vita > 50) ? 0x07E0 : (vita > 25) ? 0xFFE0 : 0xF800;
    d.setTextSize(1);
    d.setTextColor(colV, COL_BG);
    d.setCursor(2, 21);
    d.print("VITA:");

    {
        const int bx = 34, by = 19;
        const int bw = d.width() - 34 - 34, bh = 10;   // bw=172 su 240px
        int fill = (int)(vita / 100.0f * (bw - 2));
        if (fill < 0) fill = 0;
        d.drawRect(bx, by, bw, bh, 0x7BEF);
        d.fillRect(bx + 1, by + 1, fill,          bh - 2, colV);
        d.fillRect(bx + 1 + fill, by + 1, bw - 2 - fill, bh - 2, 0x1082);
        char pct[6]; snprintf(pct, sizeof(pct), "%3.0f%%", vita);
        d.setTextColor(colV, COL_BG);
        d.setCursor(bx + bw + 2, 21);
        d.print(pct);
    }

    // Indicatore zona / distanza (y 31)
    static const char*    zoneLabels[5] = {
        "FUORI PORTATA", "ZONA PERICOLO!", "SEGNALE MEDIO",
        "SEGNALE FORTE",  "VICINISSIMO!"
    };
    static const uint16_t zoneCols[5] = {
        0x7BEF, 0xF800, 0xFD20, 0xFFE0, 0x07FF
    };
    d.setTextSize(1);
    d.setTextColor(zoneCols[zone], COL_BG);
    d.setCursor(2, 31);
    d.print(zoneLabels[zone]);

    d.drawFastHLine(0, 41, d.width(), 0x2945);

    // Messaggio principale (y 44..100)
    if (zone >= 1) {
        bool blink = (millis() / 300) % 2 == 0;
        d.setTextColor(blink ? 0xF800 : 0xFD20, COL_BG);
        d.setTextSize(2);
        d.setCursor(2, 44);
        d.print("PERICOLO!");
        d.setTextSize(1);
        d.setTextColor(0xFD20, COL_BG);
        d.setCursor(2, 66);
        d.print("Trova la valigia e");
        d.setCursor(2, 78);
        d.print("apri il coperchio!");
    } else {
        d.setTextColor(0x7BEF, COL_BG);
        d.setTextSize(2);
        d.setCursor(2, 44);
        d.print("CERCA LA");
        d.setCursor(2, 62);
        d.print("BOMBA...");
        d.setTextSize(1);
        d.setTextColor(0x4A49, COL_BG);
        d.setCursor(2, 84);
        d.printf("Vai in: %s", BOMB_AREA);
    }

    d.setTextSize(1);
    d.setTextColor(0x3186, COL_BG);
    d.setCursor(2, d.height() - 10);
    d.printf("RSSI:%d  Z:%d", (int)g_smoothRssi, zone);

    drawGlitchOverlay(vita);
}

// ── Fase C: Inserimento codice ─────────────────────────────
// [A] = scorri cifra 0-9  |  [B] = conferma e avanza
void drawBombDisarmScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();

    d.setTextColor(0xFD20, COL_BG);
    d.setTextSize(1);
    d.setCursor(2, 21);
    d.print("INSERISCI IL CODICE:");
    d.drawFastHLine(0, 31, d.width(), 0x3000);

    // 4 cifre grandi centrate (y 35..58, size 3 = 18×24 px)
    const int cw = 18, gap = 6;
    const int totalW = 4 * cw + 3 * gap;
    int sx = (d.width() - totalW) / 2;
    const int sy = 35;

    for (int i = 0; i < 4; i++) {
        bool active = (g_codePos < 4 && i == g_codePos);
        int  x      = sx + i * (cw + gap);

        if (active) {
            bool blink = (millis() / 250) % 2 == 0;
            d.fillRect(x - 2, sy - 2, cw + 4, 28, blink ? 0x2945 : COL_BG);
        }
        d.setTextSize(3);
        d.setTextColor(active ? COL_CYAN : 0x5AEB, COL_BG);
        d.setCursor(x, sy);
        d.printf("%d", g_codeEntry[i]);
        d.drawFastHLine(x, sy + 27, cw - 2, active ? COL_CYAN : 0x2945);
    }

    d.setTextSize(1);
    d.setTextColor(0x7BEF, COL_BG);
    d.setCursor(2, 70);
    d.print("[A] cambia cifra");
    d.setCursor(2, 82);
    d.print("[B] conferma e avanza");

    if (g_codePos < 4) {
        d.setTextColor(0x4A49, COL_BG);
        d.setCursor(2, 96);
        d.printf("Posizione: %d / 4", g_codePos + 1);
    }

    d.setTextSize(1);
    d.setTextColor(0x3186, COL_BG);
    d.setCursor(2, d.height() - 10);
    d.printf("RSSI:%d", (int)g_smoothRssi);
}

// ── Fase C.5: Codice ok, attendi pulsante fisico sull'Atom ─
void drawBombWaitBtnScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();

    d.setTextColor(0x07E0, COL_BG);
    d.setTextSize(2);
    d.setCursor(2, 22);
    d.print("CODICE OK!");
    d.drawFastHLine(0, 42, d.width(), 0x07E0);

    bool blink = (millis() / 400) % 2 == 0;
    d.setTextColor(blink ? COL_CYAN : 0x2945, COL_BG);
    d.setTextSize(1);
    d.setCursor(2, 52);
    d.print("PREMI il pulsante");
    d.setCursor(2, 64);
    d.print("rosso sulla valigia!");

    d.setTextColor(0x4A49, COL_BG);
    d.setCursor(2, 82);
    d.print("In attesa...");
}

// ── Fase D: Richiudi la valigia ────────────────────────────
void drawBombClosingScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();

    uint32_t elapsed   = millis() - g_phaseChangedMs;
    int      remaining = 10 - (int)(elapsed / 1000);
    if (remaining < 0) remaining = 0;

    bool urgent = (remaining <= 3);
    d.setTextColor(urgent ? 0xF800 : 0xFFE0, COL_BG);
    d.setTextSize(2);
    d.setCursor(2, 20);
    d.print("RICHIUDI LA");
    d.setCursor(2, 38);
    d.print("VALIGIA!");

    // Conto alla rovescia grande centrato (y 62..85)
    d.setTextSize(3);
    uint16_t colS = (remaining > 5) ? 0x07E0
                  : (remaining > 2) ? 0xFFE0
                  :                   0xF800;
    d.setTextColor(colS, COL_BG);
    char cbuf[3]; snprintf(cbuf, sizeof(cbuf), "%d", remaining);
    int tw = (int)strlen(cbuf) * 18;
    d.setCursor((d.width() - tw) / 2, 62);
    d.print(cbuf);

    if (urgent && (millis() / 150) % 2 == 0)
        d.drawRect(0, 18, d.width(), d.height() - 18, 0xF800);
}

// ── Missione completata ────────────────────────────────────
void drawBombCompleteScreen() {
    auto& d = M5.Display;
    d.fillScreen(COL_BG);
    drawTimer();

    d.setTextColor(0x07E0, COL_BG);
    d.setTextSize(2);
    d.setCursor(2, 20);
    d.print("BOMBA");
    d.setCursor(2, 38);
    d.print("DISARMATA!");
    d.drawFastHLine(0, 58, d.width(), 0x07E0);

    d.setTextSize(1);
    d.setTextColor(TFT_WHITE, COL_BG);
    d.setCursor(2, 65);
    d.print("Ottimo lavoro, agente.");

    d.setTextColor(0x07E0, COL_BG);
    d.setCursor(2, 79);
    d.print("+200 PUNTI");
    if (g_vita > 50.0f) {
        d.setTextColor(COL_CYAN, COL_BG);
        d.setCursor(2, 91);
        d.print("+50 BONUS (vita > 50%)");
    }

    d.setTextColor(0x4A49, COL_BG);
    d.setCursor(2, d.height() - 12);
    d.print("Torna alla base.");
}

// ── Game Over ──────────────────────────────────────────────
void drawBombGameOverScreen() {
    auto& d = M5.Display;
    bool blink = (millis() / 200) % 2 == 0;
    d.fillScreen(blink ? 0x2000 : COL_BG);
    drawTimer();

    d.setTextColor(0xF800, COL_BG);
    d.setTextSize(2);
    d.setCursor(2, 22);
    d.print("SEI");
    d.setCursor(2, 40);
    d.print("ESPLOSO!");
    d.drawFastHLine(0, 60, d.width(), 0xF800);

    uint32_t elapsed = millis() - g_phaseChangedMs;
    int resetIn = (int)(GAMEOVER_RESET_MS / 1000) - (int)(elapsed / 1000);
    if (resetIn < 0) resetIn = 0;

    d.setTextSize(1);
    d.setTextColor(0x7BEF, COL_BG);
    d.setCursor(2, 68);
    d.print("La missione e' fallita.");
    d.setCursor(2, d.height() - 12);
    d.printf("Riprova tra %ds...", resetIn);
}

#endif  // MISSION_ID == 2

// ═══════════════════════════════════════════════════════════
//  SETUP
// ═══════════════════════════════════════════════════════════
void setup() {
    // FIX v3: M5.begin() PRIMA di Serial.begin()
    auto cfg = M5.config();
    M5.begin(cfg);

    // Spegni il vibratore subito (evita che il pin flotti HIGH a boot)
    pinMode(VIBRATOR_PIN, OUTPUT);
    digitalWrite(VIBRATOR_PIN, LOW);

    // Serial con timeout 1.5s (funziona anche senza PC collegato)
    Serial.begin(115200);
    {
        uint32_t t0 = millis();
        while (!Serial && (millis() - t0 < 1500)) delay(10);
    }

    vibSetup();

    M5.Display.setRotation(3);
    M5.Display.setBrightness(200);
    M5.Display.fillScreen(COL_BG);
    M5.Display.setTextColor(COL_CYAN, COL_BG);
    M5.Display.setTextSize(2);
    M5.Display.setCursor(4, 20);
    M5.Display.printf("BOOT M%d...", MISSION_ID);

    Serial.printf("[M%d] setupEspNow...\n", MISSION_ID);
    bool ok = setupEspNow();
    Serial.printf("[M%d] setupEspNow: %s\n", MISSION_ID, ok ? "OK" : "FAIL");

    M5.Display.fillScreen(COL_BG);
    M5.Display.setTextSize(1);
    M5.Display.setCursor(4, 4);
    if (ok) {
        M5.Display.setTextColor(COL_CYAN, COL_BG);
        M5.Display.printf("ESP-NOW OK  (M%d)", MISSION_ID);
        delay(600);
    } else {
        M5.Display.setTextColor(0xF800, COL_BG);
        M5.Display.print("ESP-NOW FAIL");
        M5.Display.setCursor(4, 18);
        M5.Display.setTextColor(0x7BEF, COL_BG);
        M5.Display.print("Vedi monitor seriale");
        while (true) delay(1000);
    }

    g_smoothRssi   = (float)(RSSI_ZONE0 - 10);
    g_lastPktMs    = millis();
    g_timerStartMs = millis();

#if MISSION_ID == 1
    drawNoSignalScreen();
#endif

#if MISSION_ID == 2
    g_bombPhase  = BOMB_BRIEFING;
    g_vita       = 100.0f;
    g_vitaLastMs = millis();
    drawBombBriefingScreen();
#endif
}

// ═══════════════════════════════════════════════════════════
//  LOOP MISSIONE 1 — Messaggio dallo Spazio
// ═══════════════════════════════════════════════════════════
#if MISSION_ID == 1
void loopMission1() {
    M5.update();
    uint32_t now = millis();

    if (!M5.Display.getBrightness()) {
        digitalWrite(VIBRATOR_PIN, LOW);
        g_vibOn = false;
        return;
    }

    bool signalPresent = (now - g_lastPktMs) < RSSI_TIMEOUT_MS;
    if (signalPresent && g_pktReceived) {
        g_pktReceived = false;
        g_smoothRssi  = g_smoothRssi * (1.0f - RSSI_SMOOTH)
                      + (float)g_rawRssi * RSSI_SMOOTH;
    } else if (!signalPresent) {
        g_smoothRssi += ((float)(RSSI_ZONE0 - 10) - g_smoothRssi) * 0.05f;
    }

    int   zone     = rssiToZone(g_smoothRssi);
    float progress = rssiToProgress(g_smoothRssi);

    if (!g_missionDone) vibUpdate(VIB_MSG, zone, now);

    if (M5.BtnA.wasPressed() && !g_missionDone && zone == 4) {
        g_missionDone = true;
        vibStop();
        M5.Display.fillScreen(TFT_WHITE);
        delay(60);
        drawCompletedScreen();
    }
    if (g_missionDone) return;

    uint32_t refreshMs = signalPresent ? ZONES[zone].glitchMs : 400;
    if (now - g_lastDisplay >= refreshMs) {
        g_lastDisplay = now;
        if (!signalPresent || zone == 0) {
            drawNoSignalScreen();
        } else {
            float baseProb  = ZONES[zone].decryptProb;
            float nextProb  = (zone < 4) ? ZONES[zone + 1].decryptProb : 1.0f;
            float zoneStart = (zone == 1) ? (float)RSSI_ZONE0 :
                              (zone == 2) ? (float)RSSI_ZONE1 :
                              (zone == 3) ? (float)RSSI_ZONE2 :
                                            (float)RSSI_ZONE3;
            float zoneEnd   = (zone == 1) ? (float)RSSI_ZONE1 :
                              (zone == 2) ? (float)RSSI_ZONE2 :
                              (zone == 3) ? (float)RSSI_ZONE3 :
                                            (float)RSSI_ZONE3;
            float t = (zoneEnd > zoneStart)
                ? (g_smoothRssi - zoneStart) / (zoneEnd - zoneStart) : 1.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            uint32_t frame = now / ZONES[zone].glitchMs;
            buildDisplayBuffer(baseProb + t * (nextProb - baseProb), frame);
            drawMainScreen(zone, progress);
        }
    }
}
#endif  // MISSION_ID == 1

// ═══════════════════════════════════════════════════════════
//  LOOP MISSIONE 2 — Bomba Radioattiva
// ═══════════════════════════════════════════════════════════
#if MISSION_ID == 2
void loopMission2() {
    M5.update();
    uint32_t now = millis();

    if (!M5.Display.getBrightness()) {
        digitalWrite(VIBRATOR_PIN, LOW);
        g_vibOn = false;
        return;
    }

    // ── Aggiorna RSSI smoothed ──────────────────────────────
    bool signalPresent = (now - g_lastPktMs) < RSSI_TIMEOUT_MS;
    if (signalPresent && g_pktReceived) {
        g_pktReceived = false;
        g_smoothRssi  = g_smoothRssi * (1.0f - RSSI_SMOOTH)
                      + (float)g_rawRssi * RSSI_SMOOTH;
    } else if (!signalPresent) {
        g_smoothRssi += ((float)(RSSI_ZONE0 - 10) - g_smoothRssi) * 0.05f;
    }
    int zone = rssiToZone(g_smoothRssi);

    // ── Consuma evento Atom ─────────────────────────────────
    // Best-effort: l'Atom ripete ogni evento per ~1 s (multipli beacon),
    // quindi una singola miss per race condition è ininfluente.
    uint8_t atomEv = g_atomEvent;
    if (atomEv) g_atomEvent = 0;

    // ══════════════════════════════════════════════════════
    //  STATE MACHINE BOMBA
    // ══════════════════════════════════════════════════════
    switch (g_bombPhase) {

    // ────────────────────────────────────────────────────────
    case BOMB_BRIEFING:
    // ────────────────────────────────────────────────────────
        if (now - g_lastDisplay > 350) {
            g_lastDisplay = now;
            drawBombBriefingScreen();
        }
        if (M5.BtnA.wasPressed()) {
            g_bombPhase    = BOMB_SEARCHING;
            g_vita         = 100.0f;
            g_vitaLastMs   = now;
            g_inDangerZone = false;
            g_vibStopped   = false;   // riabilita vibrazione
            g_lastDisplay  = 0;
            Serial.println("[Bomb] BRIEFING -> SEARCHING");
        }
        break;

    // ────────────────────────────────────────────────────────
    case BOMB_SEARCHING:
    // ────────────────────────────────────────────────────────

        // ── Lock anti-multigiocatore ─────────────────────────
        // Al primo ingresso in zona pericolo, g_inDangerZone resta
        // true per tutto il resto della run (non si "disingaggia").
        if (zone >= 1 && !g_inDangerZone) {
            g_inDangerZone = true;
            g_vitaLastMs   = now;
            Serial.println("[Bomb] Danger zone entered!");
        }

        // ── Drain vita ────────────────────────────────────────
        if (g_inDangerZone) {
            float drainRate = 100.0f / ((float)VITA_DRAIN_MS / 1000.0f);
            float delta     = drainRate * (float)(now - g_vitaLastMs) / 1000.0f;
            g_vita         -= delta;
            g_vitaLastMs    = now;

            if (g_vita <= 0.0f) {
                g_vita           = 0.0f;
                g_bombPhase      = BOMB_GAMEOVER;
                g_phaseChangedMs = now;
                g_lastDisplay    = 0;
                vibStop();
                M5.Display.fillScreen(0xF800);
                delay(80);
                Serial.println("[Bomb] VITA=0 -> GAMEOVER");
                break;
            }
        } else {
            g_vitaLastMs = now;   // nessun drain fuori zona
        }

        // ── Vibrazione radar ──────────────────────────────────
        vibUpdate(VIB_BOMB, zone, now);

        // ── Transizione: valigia aperta (atom_event = 1) ──────
        if (atomEv == 1) {
            vibStop();
            g_bombPhase   = BOMB_DISARMING;
            g_codePos     = 0;
            memset(g_codeEntry, 0, sizeof(g_codeEntry));
            g_lastDisplay = 0;
            Serial.println("[Bomb] Suitcase opened -> DISARMING");
        }

        // ── Refresh display ───────────────────────────────────
        {
            // Quando la vita è bassa il refresh accelera (crea tensione)
            uint32_t refMs = g_inDangerZone
                ? (uint32_t)(50 + (uint32_t)(g_vita * 2.0f))
                : 300UL;
            if (now - g_lastDisplay > refMs) {
                g_lastDisplay = now;
                drawBombSearchingScreen(zone, g_vita);
            }
        }
        break;

    // ────────────────────────────────────────────────────────
    case BOMB_DISARMING:
    // ────────────────────────────────────────────────────────
        if (now - g_lastDisplay > 80) {
            g_lastDisplay = now;
            drawBombDisarmScreen();
        }

        // [A] scorre la cifra corrente 0 → 9 → 0
        if (M5.BtnA.wasPressed() && g_codePos < 4) {
            g_codeEntry[g_codePos] = (g_codeEntry[g_codePos] + 1) % 10;
        }

        // [B] conferma cifra e avanza alla prossima
        if (M5.BtnB.wasPressed() && g_codePos < 4) {
            g_codePos++;
            if (g_codePos >= 4) {
                // Tutte e 4 le cifre inserite: verifica codice
                bool correct = true;
                for (int i = 0; i < 4; i++)
                    if (g_codeEntry[i] != BOMB_CODE[i]) { correct = false; break; }

                if (correct) {
                    g_bombPhase      = BOMB_WAIT_BTN;
                    g_phaseChangedMs = now;
                    g_lastDisplay    = 0;
                    M5.Display.fillScreen(TFT_WHITE);   // flash: codice ok
                    delay(50);
                    Serial.println("[Bomb] Code correct -> WAIT_BTN");
                } else {
                    // Codice sbagliato: flash rosso + reset
                    M5.Display.fillScreen(0xF800);
                    delay(150);
                    g_codePos = 0;
                    memset(g_codeEntry, 0, sizeof(g_codeEntry));
                    Serial.println("[Bomb] Wrong code, reset.");
                }
            }
        }
        break;

    // ────────────────────────────────────────────────────────
    case BOMB_WAIT_BTN:
    // ────────────────────────────────────────────────────────
        if (now - g_lastDisplay > 200) {
            g_lastDisplay = now;
            drawBombWaitBtnScreen();
        }
        // atom_event = 3: pulsante fisico premuto sull'Atom
        if (atomEv == 3) {
            g_bombPhase      = BOMB_CLOSING;
            g_phaseChangedMs = now;
            g_lastDisplay    = 0;
            M5.Display.fillScreen(0x07E0);   // flash verde
            delay(80);
            Serial.println("[Bomb] Physical btn -> CLOSING");
        }
        break;

    // ────────────────────────────────────────────────────────
    case BOMB_CLOSING:
    // ────────────────────────────────────────────────────────
        if (now - g_lastDisplay > 100) {
            g_lastDisplay = now;
            drawBombClosingScreen();
        }
        // atom_event = 2: valigia richiusa (reed switch)
        if (atomEv == 2) {
            g_bombPhase      = BOMB_COMPLETE;
            g_phaseChangedMs = now;
            g_lastDisplay    = 0;
            M5.Display.fillScreen(0x07E0);
            delay(200);
            drawBombCompleteScreen();
            Serial.printf("[Bomb] COMPLETE! vita=%.0f%%\n", g_vita);
        }
        // Nessun timeout punitivo: se tardano a chiudere,
        // il conto alla rovescia è solo visivo (tensione drammatica).
        break;

    // ────────────────────────────────────────────────────────
    case BOMB_COMPLETE:
    // ────────────────────────────────────────────────────────
        // Aggiorna il timer ogni secondo (il gioco potrebbe continuare)
        if (now - g_lastDisplay > 1000) {
            g_lastDisplay = now;
            drawBombCompleteScreen();
        }
        break;

    // ────────────────────────────────────────────────────────
    case BOMB_GAMEOVER:
    // ────────────────────────────────────────────────────────
        if (now - g_lastDisplay > 250) {
            g_lastDisplay = now;
            drawBombGameOverScreen();
        }
        // Auto-reset: torna al briefing dopo GAMEOVER_RESET_MS
        if (now - g_phaseChangedMs >= GAMEOVER_RESET_MS) {
            g_bombPhase    = BOMB_BRIEFING;
            g_vita         = 100.0f;
            g_inDangerZone = false;
            g_vitaLastMs   = now;
            g_lastDisplay  = 0;
            g_atomEvent    = 0;           // scarica eventuali eventi pendenti
            g_vibStopped   = false;       // riabilita vibrazione
            Serial.println("[Bomb] Auto-reset -> BRIEFING");
        }
        break;
    }
}
#endif  // MISSION_ID == 2

// ═══════════════════════════════════════════════════════════
//  LOOP PRINCIPALE
// ═══════════════════════════════════════════════════════════
void loop() {
#if MISSION_ID == 1
    loopMission1();
#elif MISSION_ID == 2
    loopMission2();
#endif
}
