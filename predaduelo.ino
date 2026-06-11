#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_PN532.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <TJpg_Decoder.h>
#include <PNGdec.h>

#define TFT_CS   15
#define TFT_DC    2
#define TFT_RST   4

#define SDA_PIN  21
#define SCL_PIN  22

#define BUZZER_PIN 27

#define LED1_PIN 33
#define LED2_PIN 25
#define LED3_PIN 26

#define BUTTON1 13
#define BUTTON2 14

#define MAX_LIVES            3
#define POINTS_PER_HIT       10
#define POINTS_PACK          30

#define MAX_PREDATORS 32
#define MAX_PREYS     32
#define MAX_EVENTS    8

#define DEBOUNCE_MS 500

#define PATH_CONFIG    "/predaduelo/config.json"
#define PATH_UI        "/predaduelo/ui/"
#define PATH_BG        "/predaduelo/eventos/"
#define PATH_PREDATORS "/predaduelo/predadores/"
#define PATH_PREYS     "/predaduelo/presas/"
#define PATH_SCORES    "/predaduelo/scores.json"

#define DEFAULT_EVENT "default"
#define EASY_TIME   15000
#define HARD_TIME    8000
#define MIN_TIME     2000

#define POISON_ROUNDS 2
#define PACK_SCANS    3

#define HIGHSCORE_HOLD_MS 1000

enum GameState  { MENU, PLAYING, GAME_OVER };
enum Difficulty { EASY, HARD };

struct PredatorEntry { char uuid[16]; char fileId[32]; };
struct PreyEntry     { uint8_t id;    char fileId[32]; };
struct EventEntry    { char name[16]; char background[32]; };

struct Predator {
  char    uuid[16];
  char    name[64];
  char    events[3][16];
  uint8_t eventCount;
  char    hunt[16];
  char    overview[256];
  char    curiosities[7][256];
  uint8_t curiosityCount;
};

struct Prey {
  char    name[64];
  char    events[3][16];
  uint8_t eventCount;
  char    predators[2][32];
  uint8_t predatorCount;
  char    tips[5][256];
  uint8_t tipCount;
  bool    poison;
};

PredatorEntry PREDATOR_MAP[MAX_PREDATORS];
PreyEntry     PREY_MAP[MAX_PREYS];
EventEntry    EVENT_MAP[MAX_EVENTS];

uint8_t PREDATOR_COUNT = 0;
uint8_t PREY_COUNT     = 0;
uint8_t EVENT_COUNT    = 0;

GameState  gameState  = MENU;
Difficulty difficulty = EASY;

uint8_t lives = MAX_LIVES;
int     score = 0;

char currentEvent[16] = DEFAULT_EVENT;
Prey currentPrey;
char currentPreyFileId[32];
char TUTORIAL_UUID[16] = "";

Predator currentPredator;

uint8_t poisonRoundsLeft = 0;

bool  pendingTip        = false;
char  pendingTipName[64]  = "";
char  pendingTipText[256] = "";

bool pendingCuriosity        = false;
char pendingCuriosityName[64]  = "";
char pendingCuriosityText[256] = "";

unsigned long lastBtn1Press = 0;
unsigned long lastBtn2Press = 0;
unsigned long btn1HoldStart = 0;
bool          btn1Held      = false;

unsigned long btn2MenuHoldStart = 0;
bool          btn2MenuHeld      = false;
bool          btn2MenuFired     = false;

int16_t pngX, pngY;

static const int ROUND_NOTES[] = {
  220, 220, 233, 220, 0,   196, 0,   220,
  220, 220, 233, 220, 0,   247, 0,   220,
  262, 0,   233, 0,   220, 0,   196, 0,
  175, 196, 220, 233, 196, 175, 165, 0
};
static const int ROUND_DURS[] = {
  80,  80,  80,  80,  60,  80,  60,  160,
  80,  80,  80,  80,  60,  80,  60,  160,
  120, 60,  120, 60,  120, 60,  120, 60,
  80,  80,  80,  80,  80,  80,  160, 100
};
static const int ROUND_MUSIC_LEN = 32;

int  roundMusicIdx     = 0;
bool roundMusicPlaying = false;

Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RST);
Adafruit_PN532   nfc(SDA_PIN, SCL_PIN);
PNG png;

String removeAccents(const char* str) {
  String s = String(str);
  s.replace("á","a"); s.replace("à","a"); s.replace("ã","a"); s.replace("â","a");
  s.replace("é","e"); s.replace("ê","e");
  s.replace("í","i");
  s.replace("ó","o"); s.replace("õ","o"); s.replace("ô","o");
  s.replace("ú","u");
  s.replace("ç","c");
  s.replace("Á","A"); s.replace("À","A"); s.replace("Ã","A");
  s.replace("É","E"); s.replace("Ê","E");
  s.replace("Í","I");
  s.replace("Ó","O"); s.replace("Õ","O");
  s.replace("Ú","U");
  s.replace("Ç","C");
  return s;
}

String fsReadString(const char* path) {
  File f = LittleFS.open(path, "r");
  if (!f) return "";
  String content = f.readString();
  f.close();
  return content;
}

bool fsReadBytes(const char* path, uint8_t** outBuf, size_t* outLen) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  *outLen = f.size();
  if (*outLen == 0) { f.close(); return false; }
  *outBuf = (uint8_t*)malloc(*outLen);
  if (!*outBuf) { f.close(); return false; }
  size_t read = f.read(*outBuf, *outLen);
  f.close();
  if (read != *outLen) { free(*outBuf); *outBuf = nullptr; return false; }
  return true;
}

JsonDocument readJson(const char* path) {
  JsonDocument doc;
  String body = fsReadString(path);
  if (body.length() == 0) return doc;
  deserializeJson(doc, body);
  return doc;
}

bool loadConfig() {
  String body = fsReadString(PATH_CONFIG);
  if (body.length() == 0) return false;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;

  strlcpy(TUTORIAL_UUID, doc["tutorial"] | "", sizeof(TUTORIAL_UUID));

  PREDATOR_COUNT = 0;
  for (JsonObject p : doc["predators"].as<JsonArray>()) {
    if (PREDATOR_COUNT >= MAX_PREDATORS) break;
    strlcpy(PREDATOR_MAP[PREDATOR_COUNT].uuid,   p["uuid"]   | "", 16);
    strlcpy(PREDATOR_MAP[PREDATOR_COUNT].fileId, p["fileId"] | "", 32);
    PREDATOR_COUNT++;
  }

  PREY_COUNT = 0;
  for (JsonObject a : doc["preys"].as<JsonArray>()) {
    if (PREY_COUNT >= MAX_PREYS) break;
    PREY_MAP[PREY_COUNT].id = a["id"] | 0;
    strlcpy(PREY_MAP[PREY_COUNT].fileId, a["fileId"] | "", 32);
    PREY_COUNT++;
  }

  EVENT_COUNT = 0;
  for (JsonObject e : doc["events"].as<JsonArray>()) {
    if (EVENT_COUNT >= MAX_EVENTS) break;
    strlcpy(EVENT_MAP[EVENT_COUNT].name,       e["name"]       | "", 16);
    strlcpy(EVENT_MAP[EVENT_COUNT].background, e["background"] | "", 32);
    EVENT_COUNT++;
  }

  return true;
}

Prey parsePrey(JsonDocument& doc) {
  Prey prey = {};
  strlcpy(prey.name, doc["name"] | "", sizeof(prey.name));
  for (JsonVariant e : doc["events"].as<JsonArray>()) {
    if (prey.eventCount >= 3) break;
    strlcpy(prey.events[prey.eventCount++], e | "", 16);
  }
  for (JsonVariant p : doc["predators"].as<JsonArray>()) {
    if (prey.predatorCount >= 2) break;
    strlcpy(prey.predators[prey.predatorCount++], p | "", 32);
  }
  for (JsonVariant d : doc["tips"].as<JsonArray>()) {
    if (prey.tipCount >= 5) break;
    strlcpy(prey.tips[prey.tipCount++], d | "", 256);
  }
  prey.poison = doc["poison"] | false;
  return prey;
}

void parsePredatorInto(JsonDocument& doc, Predator& predator) {
  predator = {};
  strlcpy(predator.uuid,     doc["uuid"]     | "", sizeof(predator.uuid));
  strlcpy(predator.name,     doc["name"]     | "", sizeof(predator.name));
  strlcpy(predator.hunt,     doc["hunt"]     | "", sizeof(predator.hunt));
  strlcpy(predator.overview, doc["overview"] | "", sizeof(predator.overview));
  for (JsonVariant e : doc["events"].as<JsonArray>()) {
    if (predator.eventCount >= 3) break;
    strlcpy(predator.events[predator.eventCount++], e | "", 16);
  }
  for (JsonVariant c : doc["curiosities"].as<JsonArray>()) {
    if (predator.curiosityCount >= 7) break;
    strlcpy(predator.curiosities[predator.curiosityCount++], c | "", 256);
  }
}

bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height()) return 0;
  tft.drawRGBBitmap(x, y, bitmap, w, h);
  return 1;
}

void drawJpeg(const char* path, int16_t x, int16_t y, bool centered = false) {
  uint8_t* buf = nullptr;
  size_t   len = 0;
  if (!fsReadBytes(path, &buf, &len)) return;
  if (centered) {
    uint16_t w = 0, h = 0;
    TJpgDec.getJpgSize(&w, &h, buf, len);
    x = (tft.width()  - w) / 2;
    y = (tft.height() - h) / 2;
  }
  TJpgDec.drawJpg(x, y, buf, len);
  free(buf);
}

int pngDraw(PNGDRAW* pDraw) {
  uint16_t pixels[320];
  uint8_t  mask[40];
  png.getLineAsRGB565(pDraw, pixels, PNG_RGB565_LITTLE_ENDIAN, 0xffffffff);
  png.getAlphaMask(pDraw, mask, 128);
  for (int x = 0; x < pDraw->iWidth; x++) {
    if (mask[x / 8] & (1 << (7 - (x % 8)))) {
      tft.drawPixel(pngX + x, pngY + pDraw->y, pixels[x]);
    }
  }
  return 1;
}

void drawPng(const char* path, bool centerX = false, bool centerY = false,
             int16_t x = 0, int16_t y = 0) {
  uint8_t* buf = nullptr;
  size_t   len = 0;
  if (!fsReadBytes(path, &buf, &len)) return;
  int rc = png.openRAM(buf, len, pngDraw);
  if (rc == PNG_SUCCESS) {
    if (centerX) x = (tft.width()  - png.getWidth())  / 2;
    if (centerY) y = (tft.height() - png.getHeight()) / 2;
    pngX = x; pngY = y;
    png.decode(nullptr, 0);
    png.close();
  }
  free(buf);
}

const char* getEventBackground() {
  for (uint8_t i = 0; i < EVENT_COUNT; i++)
    if (strcmp(EVENT_MAP[i].name, currentEvent) == 0) return EVENT_MAP[i].background;
  return "default.jpg";
}

const char* getPreyFileId(uint8_t id) {
  for (uint8_t i = 0; i < PREY_COUNT; i++)
    if (PREY_MAP[i].id == id) return PREY_MAP[i].fileId;
  return nullptr;
}

const char* getPredatorFileId(const char* uuid) {
  for (uint8_t i = 0; i < PREDATOR_COUNT; i++)
    if (strcmp(PREDATOR_MAP[i].uuid, uuid) == 0) return PREDATOR_MAP[i].fileId;
  return nullptr;
}

Prey loadPrey() {
  char path[64];
  snprintf(path, sizeof(path), "%s%s.json", PATH_PREYS, currentPreyFileId);
  JsonDocument doc = readJson(path);
  Prey prey = parsePrey(doc);
  doc.clear();
  return prey;
}

bool loadPredatorIntoGlobal(const char* uuid) {
  const char* fileId = getPredatorFileId(uuid);
  if (!fileId) return false;
  char path[64];
  snprintf(path, sizeof(path), "%s%s.json", PATH_PREDATORS, fileId);
  JsonDocument doc = readJson(path);
  parsePredatorInto(doc, currentPredator);
  doc.clear();
  return true;
}

String pollNFC() {
  uint8_t uid[7], uidLength;
  bool found = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 100);
  if (!found) return "";
  String result = "";
  for (int i = 0; i < uidLength; i++) {
    if (uid[i] < 0x10) result += "0";
    result += String(uid[i], HEX);
    if (i < uidLength - 1) result += ":";
  }
  result.toUpperCase();
  return result;
}

void stopRoundMusic() {
  noTone(BUZZER_PIN);
  roundMusicPlaying = false;
}

void soundHit() {
  stopRoundMusic();
  tone(BUZZER_PIN, 1500, 100); delay(150); tone(BUZZER_PIN, 2000, 100); delay(110);
  roundMusicPlaying = true;
}

void soundMiss() {
  stopRoundMusic();
  tone(BUZZER_PIN, 400, 300); delay(350); tone(BUZZER_PIN, 200, 500); delay(510);
  roundMusicPlaying = true;
}

void soundGameOver() {
  stopRoundMusic();
  tone(BUZZER_PIN, 500, 200); delay(250); tone(BUZZER_PIN, 400, 200); delay(250); tone(BUZZER_PIN, 300, 400); delay(410);
}

void soundPoison() {
  stopRoundMusic();
  tone(BUZZER_PIN, 300, 120); delay(160); tone(BUZZER_PIN, 250, 120); delay(160); tone(BUZZER_PIN, 200, 200); delay(210);
  roundMusicPlaying = true;
}

void soundPackScan() {
  stopRoundMusic();
  tone(BUZZER_PIN, 1200, 80); delay(90);
  roundMusicPlaying = true;
}

void soundMenuDifficulty() {
  tone(BUZZER_PIN, 660, 60); delay(80); tone(BUZZER_PIN, 880, 60); delay(70);
  noTone(BUZZER_PIN);
}

void soundMenuStart() {
  tone(BUZZER_PIN, 523, 80); delay(100);
  tone(BUZZER_PIN, 659, 80); delay(100);
  tone(BUZZER_PIN, 784, 80); delay(100);
  tone(BUZZER_PIN, 1047, 120); delay(130);
  noTone(BUZZER_PIN);
}

void tickRoundMusic() {
  if (!roundMusicPlaying) return;
  static unsigned long nextNoteAt = 0;
  unsigned long now = millis();
  if (now < nextNoteAt) return;
  int note = ROUND_NOTES[roundMusicIdx];
  if (note == 0) noTone(BUZZER_PIN);
  else tone(BUZZER_PIN, note, ROUND_DURS[roundMusicIdx]);
  nextNoteAt = now + ROUND_DURS[roundMusicIdx] + 15;
  roundMusicIdx = (roundMusicIdx + 1) % ROUND_MUSIC_LEN;
}

void drawPackIndicator(uint8_t scansLeft) {
  int dotY = 215;
  int dotSpacing = 18;
  int totalDots = PACK_SCANS;
  int startX = (tft.width() - (totalDots * dotSpacing)) / 2;

  for (uint8_t i = 0; i < totalDots; i++) {
    uint16_t color = (i < (totalDots - scansLeft)) ? tft.color565(255, 180, 0) : tft.color565(80, 80, 80);
    tft.fillCircle(startX + i * dotSpacing + 6, dotY, 5, color);
    tft.drawCircle(startX + i * dotSpacing + 6, dotY, 5, ILI9341_WHITE);
  }

  tft.setTextColor(tft.color565(255, 180, 0));
  tft.setTextSize(1);
  tft.setCursor(startX + totalDots * dotSpacing + 6, 230);
}

void updateLives() {
  digitalWrite(LED1_PIN, lives >= 1 ? HIGH : LOW);
  digitalWrite(LED2_PIN, lives >= 2 ? HIGH : LOW);
  digitalWrite(LED3_PIN, lives >= 3 ? HIGH : LOW);
}

bool hasEvent() {
  for (int i = 0; i < currentPrey.eventCount; i++)
    if (strcmp(currentPrey.events[i], currentEvent) == 0) return true;
  return false;
}

void drawDifficultyButton() {
  tft.fillRoundRect(95, 265, 60, 28, 4, tft.color565(45, 80, 45));
  tft.drawRoundRect(95, 265, 60, 28, 4, ILI9341_WHITE);
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(1);
  int chars = (difficulty == EASY) ? 5 : 7;
  tft.setCursor(125 - (chars * 3), 275);
  tft.print(difficulty == EASY ? "FACIL" : "DIFICIL");
}

void drawStartButton(bool pressed) {
  uint16_t bg  = pressed ? ILI9341_WHITE : tft.color565(45, 80, 45);
  uint16_t txt = pressed ? tft.color565(45, 80, 45) : ILI9341_WHITE;
  tft.fillRoundRect(95, 227, 60, 28, 4, bg);
  tft.drawRoundRect(95, 227, 60, 28, 4, ILI9341_WHITE);
  tft.setTextColor(txt); tft.setTextSize(1);
  tft.setCursor(110, 237); tft.print("START");
}

void drawTimerBar(int currentTime, int totalTime) {
  int barX = 20, barY = 250, barW = 200, barH = 20;

  uint16_t color;
  if (poisonRoundsLeft > 0) {
    color = tft.color565(140, 0, 200);
  } else {
    color = (currentTime > totalTime * 0.5)  ? ILI9341_GREEN
          : (currentTime > totalTime * 0.25) ? ILI9341_YELLOW
                                             : ILI9341_RED;
  }

  tft.fillRoundRect(barX, barY, barW, barH, 4, tft.color565(60, 60, 60));
  int fill = map(currentTime, 0, totalTime, 0, barW);
  tft.fillRoundRect(barX, barY, fill, barH, 4, color);
  tft.drawRoundRect(barX, barY, barW, barH, 4, ILI9341_WHITE);
}

void drawScore() {
  tft.fillRoundRect(0, 292, 70, 28, 0, ILI9341_BLACK);
  tft.setTextColor(ILI9341_WHITE); tft.setTextSize(1);
  tft.setCursor(7, 302);
  tft.print("SCORE: "); tft.print(score);
}

void drawGameOver() {
  int16_t x1, y1; uint16_t w, h; String text;
  tft.setTextColor(ILI9341_WHITE, ILI9341_BLACK); tft.setTextSize(2);

  text = "SCORE: " + String(score);
  tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((tft.width() - w) / 2, (tft.height() / 2) - 10); tft.print(text);

  text = "APERTE QUALQUER";
  tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((tft.width() - w) / 2, (tft.height() / 2) + 20); tft.print(text);

  text = "BOTAO PRA VOLTAR";
  tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((tft.width() - w) / 2, (tft.height() / 2) + 40); tft.print(text);
}

void showMenu() {
  drawJpeg(PATH_UI "start_screen.jpg", 0, 0);
  drawStartButton(false);
  drawDifficultyButton();

  tft.setTextColor(tft.color565(180, 180, 180));
  tft.setTextSize(1);
  String hint = "carta branca = tutorial";
  int16_t x1, y1; uint16_t tw, th;
  tft.getTextBounds(hint, 0, 0, &x1, &y1, &tw, &th);
  tft.setCursor((tft.width() - tw) / 2, 304);
  tft.print(hint);
}

void toggleDifficulty() {
  difficulty = (difficulty == EASY) ? HARD : EASY;
  drawDifficultyButton();
  soundMenuDifficulty();
}

void setRandomEvent() {
  if (difficulty == HARD) {
    uint8_t eventIdx = random(0, EVENT_COUNT);
    strlcpy(currentEvent, EVENT_MAP[eventIdx].name, sizeof(currentEvent));
  } else {
    strlcpy(currentEvent, DEFAULT_EVENT, sizeof(currentEvent));
  }
}

void setRandomPrey() {
  uint8_t preyId = random(0, PREY_COUNT + 1);
  const char* preyFileId = getPreyFileId(preyId);
  if (!preyFileId) { setRandomPrey(); return; }
  strlcpy(currentPreyFileId, preyFileId, sizeof(currentPreyFileId));
  currentPrey = loadPrey();
  if (strcmp(currentEvent, DEFAULT_EVENT) != 0 && !hasEvent()) { setRandomPrey(); return; }
}

void drawExclamation() {
  int cx = tft.width() - 21;
  int cy = 21;
  tft.drawCircle(cx, cy, 13, ILI9341_WHITE);
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  tft.setCursor(cx - 4, cy - 8);
  tft.print("!");
}

void drawQuestionMark() {
  int cx = tft.width() - 21;
  int cy = 21;
  tft.drawCircle(cx, cy, 13, ILI9341_WHITE);
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  tft.setCursor(cx - 4, cy - 8);
  tft.print("?");
}

void renderRound() {
  char bgPath[64];
  snprintf(bgPath, sizeof(bgPath), "%s%s", PATH_BG, getEventBackground());
  drawJpeg(bgPath, 0, 0);

  char preyPath[64];
  snprintf(preyPath, sizeof(preyPath), "%s%s.png", PATH_PREYS, currentPreyFileId);
  drawPng(preyPath, true, true);

  drawScore();

  if (pendingTip) {
    drawExclamation();
  } else if (pendingCuriosity) {
    drawQuestionMark();
  }
}

bool checkAnswer() {
  bool preyHasPredator = false;
  for (int i = 0; i < currentPrey.predatorCount; i++) {
    if (strcmp(currentPrey.predators[i], currentPredator.name) == 0) {
      preyHasPredator = true; break;
    }
  }
  if (!preyHasPredator) return false;
  if (difficulty == EASY) return true;
  if (strcmp(currentEvent, DEFAULT_EVENT) == 0) return true;
  for (int i = 0; i < currentPredator.eventCount; i++)
    if (strcmp(currentPredator.events[i], currentEvent) == 0) return true;
  return false;
}

void drawTextBlock(const char* text, int startY) {
  int16_t x1, y1; uint16_t tw, th;
  String str = removeAccents(text);
  int lineY  = startY;
  int lineH  = 12;
  int maxW   = 190;
  int startX = 28;

  while (str.length() > 0 && lineY < 280) {
    int breakAt = str.length();
    String line = str;
    tft.getTextBounds(line, 0, 0, &x1, &y1, &tw, &th);
    while (tw > maxW && breakAt > 0) {
      int spaceAt = str.lastIndexOf(' ', breakAt - 1);
      if (spaceAt > 0) breakAt = spaceAt;
      else breakAt--;
      line = str.substring(0, breakAt);
      tft.getTextBounds(line, 0, 0, &x1, &y1, &tw, &th);
    }
    tft.setCursor(startX, lineY);
    tft.print(line);
    lineY += lineH + 2;
    str = str.substring(breakAt);
    str.trim();
  }
}

void drawFactCard(const char* title, const char* body) {
  drawJpeg(PATH_UI "fact.jpg", 0, 0);

  int16_t x1, y1; uint16_t tw, th;
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  String titleStr = removeAccents(title);
  tft.getTextBounds(titleStr, 0, 0, &x1, &y1, &tw, &th);
  tft.setCursor((tft.width() - tw) / 2, 72);
  tft.print(titleStr);

  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  drawTextBlock(body, 130);
}

void gameOver();

void storePendingTip() {
  uint8_t tipIdx = random(0, currentPrey.tipCount);
  strlcpy(pendingTipName, currentPrey.name, sizeof(pendingTipName));
  strlcpy(pendingTipText, currentPrey.tips[tipIdx], sizeof(pendingTipText));
  pendingTip = true;
}

void clearPendingTip() {
  pendingTip = false;
  pendingTipName[0] = '\0';
  pendingTipText[0] = '\0';
}

void showPendingTipAndWait() {
  drawFactCard(pendingTipName, pendingTipText);
  while (digitalRead(BUTTON1) == HIGH && digitalRead(BUTTON2) == HIGH) delay(10);
  while (digitalRead(BUTTON1) == LOW  || digitalRead(BUTTON2) == LOW)  delay(10);
  delay(DEBOUNCE_MS);
  clearPendingTip();
}

void storePendingCuriosity() {
  if (currentPredator.curiosityCount == 0) return;
  uint8_t idx = random(0, currentPredator.curiosityCount);
  strlcpy(pendingCuriosityName, currentPredator.name, sizeof(pendingCuriosityName));
  strlcpy(pendingCuriosityText, currentPredator.curiosities[idx], sizeof(pendingCuriosityText));
  pendingCuriosity = true;
}

void clearPendingCuriosity() {
  pendingCuriosity = false;
  pendingCuriosityName[0] = '\0';
  pendingCuriosityText[0] = '\0';
}

void showPendingCuriosityAndWait() {
  drawFactCard(pendingCuriosityName, pendingCuriosityText);
  while (digitalRead(BUTTON1) == HIGH && digitalRead(BUTTON2) == HIGH) delay(10);
  while (digitalRead(BUTTON1) == LOW  || digitalRead(BUTTON2) == LOW)  delay(10);
  delay(DEBOUNCE_MS);
  clearPendingCuriosity();
}

void loseLife() {
  if (lives > 0) lives--;
  updateLives();
  if (lives <= 0) { gameOver(); return; }

  if (difficulty == EASY) {
    storePendingTip();
  }
}

void applyPoisonIfNeeded() {
  if (difficulty == HARD && currentPrey.poison && poisonRoundsLeft == 0) {
    poisonRoundsLeft = POISON_ROUNDS;
    soundPoison();
  }
}

int getBaseTime() {
  int base = (difficulty == EASY) ? EASY_TIME : HARD_TIME;
  int reduction = (score / 125) * 500;
  return max(MIN_TIME, base - reduction);
}

void loadHighScores(int scores[3]) {
  scores[0] = 0; scores[1] = 0; scores[2] = 0;
  JsonDocument doc = readJson(PATH_SCORES);
  if (doc.isNull()) return;
  JsonArray arr = doc["scores"].as<JsonArray>();
  int i = 0;
  for (JsonVariant v : arr) {
    if (i >= 3) break;
    scores[i++] = v | 0;
  }
}

void saveHighScores(int scores[3]) {
  JsonDocument doc;
  JsonArray arr = doc["scores"].to<JsonArray>();
  for (int i = 0; i < 3; i++) arr.add(scores[i]);
  File f = LittleFS.open(PATH_SCORES, "w");
  if (!f) return;
  serializeJson(doc, f);
  f.close();
}

void submitScore(int newScore) {
  int scores[3];
  loadHighScores(scores);
  for (int i = 0; i < 3; i++) {
    if (newScore > scores[i]) {
      for (int j = 2; j > i; j--) scores[j] = scores[j - 1];
      scores[i] = newScore;
      break;
    }
  }
  saveHighScores(scores);
}

void drawCenteredTextWithBg(const char* text, int y, uint8_t textSize) {
  int16_t x1, y1; uint16_t tw, th;
  tft.setTextSize(textSize);
  tft.getTextBounds(text, 0, 0, &x1, &y1, &tw, &th);
  int tx = (tft.width() - tw) / 2;
  tft.fillRect(tx - 4, y - 2, tw + 8, th + 4, ILI9341_BLACK);
  tft.setTextColor(ILI9341_WHITE);
  tft.setCursor(tx, y);
  tft.print(text);
}

void showHighScores() {
  while (digitalRead(BUTTON2) == LOW) delay(10);

  if (EVENT_COUNT > 0) {
    uint8_t idx = random(0, EVENT_COUNT);
    char bgPath[64];
    snprintf(bgPath, sizeof(bgPath), "%s%s", PATH_BG, EVENT_MAP[idx].background);
    drawJpeg(bgPath, 0, 0);
  } else {
    tft.fillScreen(ILI9341_BLACK);
  }

  int scores[3];
  loadHighScores(scores);

  drawCenteredTextWithBg("HIGH SCORES", 60, 2);

  char buf[32];
  snprintf(buf, sizeof(buf), "1.  %d", scores[0]);
  drawCenteredTextWithBg(buf, 120, 2);
  snprintf(buf, sizeof(buf), "2.  %d", scores[1]);
  drawCenteredTextWithBg(buf, 155, 2);
  snprintf(buf, sizeof(buf), "3.  %d", scores[2]);
  drawCenteredTextWithBg(buf, 190, 2);

  drawCenteredTextWithBg("aperte qualquer botao", 260, 1);

  while (digitalRead(BUTTON1) == HIGH && digitalRead(BUTTON2) == HIGH) delay(10);
  while (digitalRead(BUTTON1) == LOW  || digitalRead(BUTTON2) == LOW)  delay(10);
  delay(DEBOUNCE_MS);
  showMenu();
}

void drawTutorialPage(uint8_t page) {
  tft.fillScreen(ILI9341_BLACK);
  drawJpeg(PATH_UI "fact.jpg", 0, 0);

  int16_t x1, y1; uint16_t tw, th;
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);

  const char* titles[] = { "OBJETIVO", "AS CARTAS", "O JOGO", "NOTIFICACOES", "MODO DIFICIL", "ESPECIAIS", "DIFICULDADE", "CONTROLES" };
  String title = titles[page];
  tft.getTextBounds(title, 0, 0, &x1, &y1, &tw, &th);
  tft.setCursor((tft.width() - tw) / 2, 72);
  tft.print(title);

  const char* bodies[] = {
    "Voce e um predador! Quando aparecer uma presa na tela, escaneie a carta do predador certo antes do tempo acabar.",
    "Aproxime a carta do leitor para identifica-la. No menu, qualquer carta mostra uma descricao do predador.",
    "Acertou? Ganhou pontos. Errou ou o tempo esgotou? Perdeu uma vida. Sao 3 vidas no total.",
    "! = dica sobre a presa (so no facil). ? = curiosidade sobre o predador. Aperte qualquer botao para ver. O timer pausa enquanto le.",
    "Eventos como seca ou inundacao mudam o cenario. Nesse caso, so vale o predador adaptado ao ambiente atual.",
    "Presas venenosas reduzem o tempo pela metade por 2 rodadas. Predadores de bando exigem 3 scans da mesma carta seguidos.",
    "Facil: mais tempo, sem eventos, dica ao errar. Dificil: menos tempo, eventos aleatorios, veneno e ambiente importam.",
    "AZUL: mudar dificuldade (1s = high score). VERMELHO: iniciar jogo (3s: repouso). Game over: qualquer botao volta ao menu."
  };

  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  drawTextBlock(bodies[page], 130);

  uint8_t totalPages = 8;
  int dotSpacing = 12;
  int dotsW = totalPages * dotSpacing;
  int dotX = (tft.width() - dotsW) / 2;
  int dotY = 290;
  for (uint8_t i = 0; i < totalPages; i++) {
    uint16_t color = (i == page) ? ILI9341_WHITE : tft.color565(180, 180, 180);
    tft.fillCircle(dotX + i * dotSpacing + 4, dotY, 3, color);
  }

  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(1);
  if (page < totalPages - 1) {
    tft.setCursor(10, 308);  tft.print("< VOLTAR");
    tft.setCursor(158, 308); tft.print("AVANCAR >");
  } else {
    tft.setCursor(10, 308);  tft.print("< VOLTAR");
    tft.setCursor(152, 308); tft.print("CONCLUIR >");
  }
}

void runTutorial() {
  uint8_t page       = 0;
  uint8_t totalPages = 8;

  drawTutorialPage(page);

  while (true) {
    while (digitalRead(BUTTON1) == LOW || digitalRead(BUTTON2) == LOW) delay(10);
    delay(DEBOUNCE_MS);
    while (digitalRead(BUTTON1) == HIGH && digitalRead(BUTTON2) == HIGH) delay(10);

    if (digitalRead(BUTTON1) == LOW) {
      if (page > 0) { page--; drawTutorialPage(page); }
    } else if (digitalRead(BUTTON2) == LOW) {
      if (page < totalPages - 1) {
        page++;
        drawTutorialPage(page);
      } else {
        while (digitalRead(BUTTON2) == LOW) delay(10);
        delay(DEBOUNCE_MS);
        showMenu();
        return;
      }
    }
  }
}

bool handlePowerButton() {
  unsigned long now = millis();
  bool isPressed    = (digitalRead(BUTTON1) == LOW);

  if (isPressed) {
    if (!btn1Held) {
      btn1Held      = true;
      btn1HoldStart = now;
      return false;
    }
    unsigned long held = now - btn1HoldStart;
    if (held >= 3000) {
      for (int i = 0; i < 4; i++) {
        tone(BUZZER_PIN, 400 - (i * 60), 120);
        delay(160);
        delay(120);
      }
      noTone(BUZZER_PIN);
      tft.fillScreen(ILI9341_BLACK);
      delay(80);
      btn1Held = false;
      esp_deep_sleep_start();
    }
    return false;
  } else {
    bool wasShortPress = btn1Held && (now - btn1HoldStart < 3000);
    if (btn1Held) updateLives();
    btn1Held = false;
    return wasShortPress;
  }
}

void startRound() {
  setRandomEvent();
  setRandomPrey();

  bool hadPendingTip       = pendingTip;
  bool hadPendingCuriosity = pendingCuriosity;

  renderRound();

  roundMusicIdx     = 0;
  roundMusicPlaying = true;

  int baseTime  = getBaseTime();
  int totalTime = (poisonRoundsLeft > 0) ? baseTime / 2 : baseTime;

  unsigned long startTime = millis();
  unsigned long lastDraw  = 0;

  uint8_t packScansLeft      = 0;
  char    packUuid[16]       = "";
  bool    waitingPack        = false;
  bool    waitingCardRemoval = false;

  bool notifConsumedThisRound = false;

  while (true) {
    tickRoundMusic();

    unsigned long elapsed = millis() - startTime;
    int currentTime = totalTime - (int)elapsed;

    if (elapsed >= (unsigned long)totalTime) {
      soundMiss();
      if (poisonRoundsLeft > 0) poisonRoundsLeft--;
      if (lives > 1) applyPoisonIfNeeded();
      if (hadPendingTip       && !notifConsumedThisRound) clearPendingTip();
      if (hadPendingCuriosity && !notifConsumedThisRound) clearPendingCuriosity();
      stopRoundMusic();
      loseLife();
      return;
    }

    if (!notifConsumedThisRound && (hadPendingTip || hadPendingCuriosity)) {
      if (digitalRead(BUTTON1) == LOW || digitalRead(BUTTON2) == LOW) {
        while (digitalRead(BUTTON1) == LOW || digitalRead(BUTTON2) == LOW) delay(10);
        delay(DEBOUNCE_MS);
        notifConsumedThisRound = true;
        stopRoundMusic();
        unsigned long pauseStart = millis();
        if (hadPendingTip) {
          showPendingTipAndWait();
        } else {
          showPendingCuriosityAndWait();
        }
        unsigned long pauseDuration = millis() - pauseStart;
        startTime += pauseDuration;
        renderRound();
        lastDraw = 0;
        roundMusicPlaying = true;
        continue;
      }
    }

    String scannedId = pollNFC();

    if (waitingCardRemoval) {
      if (scannedId == "") waitingCardRemoval = false;
    } else if (scannedId != "") {
      if (waitingPack) {
        if (scannedId != String(packUuid)) {
          soundMiss();
          if (poisonRoundsLeft > 0) poisonRoundsLeft--;
          if (lives > 1) applyPoisonIfNeeded();
          if (hadPendingTip       && !notifConsumedThisRound) clearPendingTip();
          if (hadPendingCuriosity && !notifConsumedThisRound) clearPendingCuriosity();
          stopRoundMusic();
          loseLife();
          return;
        }
        packScansLeft--;
        if (packScansLeft > 0) {
          soundPackScan();
          drawPackIndicator(packScansLeft);
          waitingCardRemoval = true;
        } else {
          soundHit();
          score += POINTS_PACK;
          drawScore();
          if (hadPendingTip       && !notifConsumedThisRound) clearPendingTip();
          if (hadPendingCuriosity && !notifConsumedThisRound) clearPendingCuriosity();
          storePendingCuriosity();
          stopRoundMusic();
          return;
        }
      } else {
        if (!loadPredatorIntoGlobal(scannedId.c_str())) {
          soundMiss();
          if (poisonRoundsLeft > 0) poisonRoundsLeft--;
          if (lives > 1) applyPoisonIfNeeded();
          if (hadPendingTip       && !notifConsumedThisRound) clearPendingTip();
          if (hadPendingCuriosity && !notifConsumedThisRound) clearPendingCuriosity();
          stopRoundMusic();
          loseLife();
          return;
        }
        if (checkAnswer()) {
          if (difficulty == HARD && strcmp(currentPredator.hunt, "bando") == 0) {
            packScansLeft      = PACK_SCANS - 1;
            strlcpy(packUuid, scannedId.c_str(), sizeof(packUuid));
            waitingPack        = true;
            waitingCardRemoval = true;
            soundPackScan();
            drawPackIndicator(packScansLeft);
          } else {
            soundHit();
            score += POINTS_PER_HIT;
            if (poisonRoundsLeft > 0) poisonRoundsLeft--;
            if (hadPendingTip       && !notifConsumedThisRound) clearPendingTip();
            if (hadPendingCuriosity && !notifConsumedThisRound) clearPendingCuriosity();
            storePendingCuriosity();
            stopRoundMusic();
            return;
          }
        } else {
          soundMiss();
          if (poisonRoundsLeft > 0) poisonRoundsLeft--;
          if (lives > 1) applyPoisonIfNeeded();
          if (hadPendingTip       && !notifConsumedThisRound) clearPendingTip();
          if (hadPendingCuriosity && !notifConsumedThisRound) clearPendingCuriosity();
          stopRoundMusic();
          loseLife();
          return;
        }
      }
    }

    if (millis() - lastDraw >= 50) {
      drawTimerBar(currentTime, totalTime);
      lastDraw = millis();
    }
  }
}

void startGame() {
  lives = MAX_LIVES;
  score = 0;
  poisonRoundsLeft = 0;
  clearPendingTip();
  clearPendingCuriosity();
  updateLives();
  gameState = PLAYING;
}

void resetGame() {
  gameState = MENU;
  showMenu();
}

void gameOver() {
  clearPendingTip();
  clearPendingCuriosity();
  stopRoundMusic();
  submitScore(score);
  gameState = GAME_OVER;
  drawJpeg(PATH_UI "game_over.jpg", 0, 0);
  drawGameOver();
  soundGameOver();
}

void setup() {
  Serial.begin(115200);
  randomSeed(esp_random());

  if (!LittleFS.begin(true)) {
    tft.begin();
    tft.fillScreen(ILI9341_BLACK);
    tft.setTextColor(ILI9341_RED);
    tft.setTextSize(2);
    tft.setCursor(10, 80);
    tft.print("ERRO: LittleFS");
    while (true);
  }

  pinMode(BUTTON1, INPUT_PULLUP);
  pinMode(BUTTON2, INPUT_PULLUP);
  pinMode(LED1_PIN, OUTPUT);
  pinMode(LED2_PIN, OUTPUT);
  pinMode(LED3_PIN, OUTPUT);

  tft.begin();
  tft.setRotation(2);
  tft.fillScreen(ILI9341_BLACK);

  TJpgDec.setJpgScale(1);
  TJpgDec.setSwapBytes(false);
  TJpgDec.setCallback(tft_output);

  if (!loadConfig()) {
    tft.fillScreen(ILI9341_BLACK);
    tft.setTextColor(ILI9341_RED);
    tft.setTextSize(2);
    tft.setCursor(10, 100);
    tft.print("ERRO: config.json");
    while (true);
  }

  nfc.begin();
  nfc.SAMConfig();

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause == ESP_SLEEP_WAKEUP_EXT0 || cause == ESP_SLEEP_WAKEUP_EXT1) {
    while (digitalRead(BUTTON1) == LOW || digitalRead(BUTTON2) == LOW) delay(10);
    delay(DEBOUNCE_MS);
  }

  esp_sleep_enable_ext0_wakeup(GPIO_NUM_13, LOW);
  esp_sleep_enable_ext1_wakeup(1ULL << GPIO_NUM_14, ESP_EXT1_WAKEUP_ALL_LOW);

  showMenu();
}

void loop() {
  unsigned long now = millis();

  if (gameState == PLAYING) {
    startRound();
    return;
  }

  String scannedId = pollNFC();

  if (gameState == MENU) {
    bool btn1ShortPress = handlePowerButton();

    bool btn2Pressed = (digitalRead(BUTTON2) == LOW);
    if (btn2Pressed) {
      if (!btn2MenuHeld) {
        btn2MenuHeld      = true;
        btn2MenuHoldStart = now;
        btn2MenuFired     = false;
      } else if (!btn2MenuFired && (now - btn2MenuHoldStart >= HIGHSCORE_HOLD_MS)) {
        btn2MenuFired = true;
        btn2MenuHeld  = false;
        showHighScores();
        return;
      }
    } else {
      if (btn2MenuHeld && !btn2MenuFired) {
        if (now - lastBtn2Press > DEBOUNCE_MS) {
          lastBtn2Press = now;
          toggleDifficulty();
        }
      }
      btn2MenuHeld  = false;
      btn2MenuFired = false;
    }

    if (btn1ShortPress && now - lastBtn1Press > DEBOUNCE_MS) {
      lastBtn1Press = now;
      soundMenuStart();
      drawStartButton(true);
      delay(150);
      drawStartButton(false);
      startGame();
      return;
    }

    if (scannedId != "") {
      if (strcmp(scannedId.c_str(), TUTORIAL_UUID) == 0) {
        runTutorial();
      } else if (loadPredatorIntoGlobal(scannedId.c_str())) {
        drawFactCard(currentPredator.name, currentPredator.overview);
        while (digitalRead(BUTTON1) == HIGH && digitalRead(BUTTON2) == HIGH) delay(10);
        while (digitalRead(BUTTON1) == LOW  || digitalRead(BUTTON2) == LOW)  delay(10);
        delay(DEBOUNCE_MS);
        showMenu();
      }
    }
  }

  if (gameState == GAME_OVER) {
    if ((digitalRead(BUTTON1) == LOW && now - lastBtn1Press > DEBOUNCE_MS) ||
        (digitalRead(BUTTON2) == LOW && now - lastBtn2Press > DEBOUNCE_MS)) {
      lastBtn1Press = now;
      lastBtn2Press = now;
      resetGame();
    }
  }
}