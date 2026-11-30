#include "GT911.h"
#include "i2c.h"
#include <SPI.h>
#include <Arduino.h>
#include <string.h>
#include <stdio.h>
#include <pgmspace.h>
#include <WiFi.h>

// ESP32-M1 / TP2 pin mapping
const int IRQ_Pin  = 36;  // TP2 INT / A0
const int BUSY_Pin = 13;  // e-paper BUSY / A14
const int RES_Pin  = 12;  // e-paper RESET / A15
const int DC_Pin   = 14;  // e-paper DC / A16
const int CS_Pin   = 27;  // e-paper CS / A17

#define EPD_CS_LOW()   digitalWrite(CS_Pin, LOW)
#define EPD_CS_HIGH()  digitalWrite(CS_Pin, HIGH)
#define EPD_DC_LOW()   digitalWrite(DC_Pin, LOW)
#define EPD_DC_HIGH()  digitalWrite(DC_Pin, HIGH)
#define EPD_RST_LOW()  digitalWrite(RES_Pin, LOW)
#define EPD_RST_HIGH() digitalWrite(RES_Pin, HIGH)

const int SCREEN_W = 800;
const int SCREEN_H = 480;
const int BYTES_PER_ROW = SCREEN_W / 8;
const int FRAME_BYTES = BYTES_PER_ROW * SCREEN_H;

// One bit per pixel. A 1 is drawn as black by this sketch.
uint8_t frame[FRAME_BYTES];

const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

const int MAX_ITEMS = 30;
const int VISIBLE_ITEMS = 5;
String shoppingList[MAX_ITEMS];
int itemCount = 0;
int firstVisibleItem = 0;
int selectedItem = -1;

enum ScreenMode { IDLE_SCREEN, LIST_SCREEN, DELETE_SCREEN, KEYBOARD_SCREEN };
ScreenMode screenMode = IDLE_SCREEN;
String newItemText = "";
bool redrawNeeded = true;
bool partialTextUpdateNeeded = false;
unsigned long lastTouch = 0;
unsigned long lastInteraction = 0;
const unsigned long IDLE_TIMEOUT_MS = 60000UL;

// -----------------------------------------------------------------------------
// Small 5x7 font. This is intentionally simple so the same GUI can be ported
// to a computer canvas, an ESP32 framebuffer, or another e-paper controller.
// -----------------------------------------------------------------------------
const uint8_t font[] PROGMEM = {
  // A-Z, five columns each
  0x7E,0x09,0x09,0x09,0x7E,  0x7F,0x49,0x49,0x49,0x36,
  0x3E,0x41,0x41,0x41,0x22,  0x7F,0x41,0x41,0x22,0x1C,
  0x7F,0x49,0x49,0x49,0x41,  0x7F,0x09,0x09,0x09,0x01,
  0x3E,0x41,0x49,0x49,0x7A,  0x7F,0x08,0x08,0x08,0x7F,
  0x00,0x41,0x7F,0x41,0x00,  0x20,0x40,0x41,0x3F,0x01,
  0x7F,0x08,0x14,0x22,0x41,  0x7F,0x40,0x40,0x40,0x40,
  0x7F,0x02,0x0C,0x02,0x7F,  0x7F,0x04,0x08,0x10,0x7F,
  0x3E,0x41,0x41,0x41,0x3E,  0x7F,0x09,0x09,0x09,0x06,
  0x3E,0x41,0x51,0x21,0x5E,  0x7F,0x09,0x19,0x29,0x46,
  0x46,0x49,0x49,0x49,0x31,  0x01,0x01,0x7F,0x01,0x01,
  0x3F,0x40,0x40,0x40,0x3F,  0x1F,0x20,0x40,0x20,0x1F,
  0x7F,0x20,0x18,0x20,0x7F,  0x63,0x14,0x08,0x14,0x63,
  0x07,0x08,0x70,0x08,0x07,  0x61,0x51,0x49,0x45,0x43,
  // 0-9
  0x3E,0x45,0x49,0x51,0x3E,  0x00,0x41,0x7F,0x40,0x00,
  0x42,0x61,0x51,0x49,0x46,  0x21,0x41,0x45,0x4B,0x31,
  0x18,0x14,0x12,0x7F,0x10,  0x27,0x45,0x45,0x45,0x39,
  0x3C,0x4A,0x49,0x49,0x30,  0x01,0x71,0x09,0x05,0x03,
  0x36,0x49,0x49,0x49,0x36,  0x06,0x49,0x49,0x29,0x1E
};

void clearFrame() {
  memset(frame, 0, sizeof(frame));
}

void setPixel(int x, int y, bool black = true) {
  if (x < 0 || x >= SCREEN_W || y < 0 || y >= SCREEN_H) return;
  uint8_t mask = 0x80 >> (x & 7);
  if (black) frame[y * BYTES_PER_ROW + (x >> 3)] |= mask;
  else       frame[y * BYTES_PER_ROW + (x >> 3)] &= ~mask;
}

void drawRect(int x, int y, int w, int h, bool filled = false) {
  if (filled) {
    for (int yy = y; yy < y + h; yy++)
      for (int xx = x; xx < x + w; xx++) setPixel(xx, yy);
  } else {
    for (int xx = x; xx < x + w; xx++) {
      setPixel(xx, y);
      setPixel(xx, y + h - 1);
    }
    for (int yy = y; yy < y + h; yy++) {
      setPixel(x, yy);
      setPixel(x + w - 1, yy);
    }
  }
}

void clearRect(int x, int y, int w, int h) {
  for (int yy = y; yy < y + h; yy++) {
    for (int xx = x; xx < x + w; xx++) setPixel(xx, yy, false);
  }
}

int glyphIndex(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= '0' && c <= '9') return 26 + c - '0';
  return -1;
}

void drawCharColor(int x, int y, char c, int scale, bool black) {
  if (c == '-' || c == '+') {
    int mid = y + 3 * scale;
    for (int xx = 0; xx < 5 * scale; xx++) setPixel(x + xx, mid, black);
    if (c == '+') {
      for (int yy = 0; yy < 7 * scale; yy++) setPixel(x + 2 * scale, y + yy, black);
    }
    return;
  }
  int index = glyphIndex(c);
  if (index < 0) return;
  for (int col = 0; col < 5; col++) {
    uint8_t bits = pgm_read_byte(&font[index * 5 + col]);
    for (int row = 0; row < 7; row++) {
      if (bits & (1 << row)) {
        for (int dx = 0; dx < scale; dx++)
          for (int dy = 0; dy < scale; dy++)
            setPixel(x + col * scale + dx, y + row * scale + dy, black);
      }
    }
  }
}

void drawChar(int x, int y, char c, int scale = 3) {
  drawCharColor(x, y, c, scale, true);
}

void drawText(int x, int y, const char *s, int scale = 3) {
  while (*s) {
    if (*s == ' ') x += 6 * scale;
    else {
      drawChar(x, y, *s, scale);
      x += 6 * scale;
    }
    s++;
  }
}

void drawTextColor(int x, int y, const char *s, int scale, bool black) {
  while (*s) {
    if (*s == ' ') x += 6 * scale;
    else {
      drawCharColor(x, y, *s, scale, black);
      x += 6 * scale;
    }
    s++;
  }
}

int textWidth(const char *s, int scale) {
  int width = 0;
  while (*s) {
    width += 6 * scale;
    s++;
  }
  return width;
}

void drawCenteredText(int y, const char *s, int scale) {
  drawText((SCREEN_W - textWidth(s, scale)) / 2, y, s, scale);
}

void drawButton(int x, int y, int w, int h, const char *label, int scale = 3) {
  drawRect(x, y, w, h, false);
  int tx = x + (w - textWidth(label, scale)) / 2;
  int ty = y + (h - 7 * scale) / 2;
  drawText(tx, ty, label, scale);
}

void drawLine(int x1, int y1, int x2, int y2) {
  int dx = abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
  int dy = -abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
  int error = dx + dy;
  while (true) {
    setPixel(x1, y1);
    if (x1 == x2 && y1 == y2) break;
    int e2 = 2 * error;
    if (e2 >= dy) { error += dy; x1 += sx; }
    if (e2 <= dx) { error += dx; y1 += sy; }
  }
}

void drawThickRect(int x, int y, int w, int h, int thickness) {
  for (int i = 0; i < thickness; i++) {
    drawRect(x + i, y + i, w - 2 * i, h - 2 * i, false);
  }
}

void drawArrowButton(int x, int y, int w, int h, bool up) {
  drawRect(x, y, w, h, false);
  int cx = x + w / 2;
  int cy = y + h / 2;
  if (up) {
    drawLine(cx, cy - 14, cx - 18, cy + 10);
    drawLine(cx, cy - 14, cx + 18, cy + 10);
    drawLine(cx - 18, cy + 10, cx + 18, cy + 10);
  } else {
    drawLine(cx, cy + 14, cx - 18, cy - 10);
    drawLine(cx, cy + 14, cx + 18, cy - 10);
    drawLine(cx - 18, cy - 10, cx + 18, cy - 10);
  }
}

void drawIdleScreen() {
  drawCenteredText(80, "SHOPPING LIST", 4);
  drawThickRect(300, 165, 200, 170, 3);
  drawLine(345, 245, 390, 290);
  drawLine(390, 290, 465, 205);
  drawCenteredText(375, "TOUCH TO WAKE", 2);
}

String displayItem(const String& item) {
  return item.length() <= 27 ? item : item.substring(0, 27);
}

void drawListScreen() {
  drawText(24, 24, "SHOPPING LIST", 3);
  if (screenMode == DELETE_SCREEN) drawText(580, 24, "REMOVE", 2);

  if (itemCount == 0) {
    drawCenteredText(180, "LIST EMPTY", 4);
  } else {
    for (int row = 0; row < VISIBLE_ITEMS; row++) {
      int index = firstVisibleItem + row;
      if (index >= itemCount) break;
      int y = 95 + row * 52;
      bool selected = screenMode == DELETE_SCREEN && index == selectedItem;
      drawRect(24, y, 752, 42, selected);
      if (screenMode == DELETE_SCREEN && index == selectedItem) {
        drawTextColor(70, y + 14, displayItem(shoppingList[index]).c_str(), 2, false);
      } else {
        drawText(70, y + 14, displayItem(shoppingList[index]).c_str(), 2);
      }
    }
  }

  drawArrowButton(20, 405, 120, 55, true);
  drawArrowButton(150, 405, 120, 55, false);
  drawButton(300, 405, 180, 55,
             screenMode == DELETE_SCREEN ? "DELETE" : "-", 2);
  drawButton(510, 405, 180, 55,
             screenMode == DELETE_SCREEN ? "CANCEL" : "+", 2);
}

const char keyboardLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

const char* keyboardRows[] = {
  "QWERTYUIOP",
  "ASDFGHJKL",
  "ZXCVBNM"
};

void drawKeyboardScreen() {
  drawText(24, 24, "ADD ITEM", 3);
  drawRect(24, 72, 752, 42, false);
  drawText(38, 82, newItemText.c_str(), 2);

  const int buttonW = 68, buttonH = 55, gapX = 6, gapY = 10;
  for (int row = 0; row < 3; row++) {
    int count = strlen(keyboardRows[row]);
    int rowWidth = count * buttonW + (count - 1) * gapX;
    int startX = (SCREEN_W - rowWidth) / 2;
    int startY = 130 + row * (buttonH + gapY);
    for (int col = 0; col < count; col++) {
      char label[2] = { keyboardRows[row][col], '\0' };
      drawButton(startX + col * (buttonW + gapX), startY,
                 buttonW, buttonH, label, 2);
    }
  }
  drawButton(15, 390, 430, 65, "SPACE", 2);
  drawButton(457, 390, 328, 65, "ENTER", 2);
}

void drawGui() {
  clearFrame();
  if (screenMode == IDLE_SCREEN) drawIdleScreen();
  else if (screenMode == KEYBOARD_SCREEN) drawKeyboardScreen();
  else drawListScreen();
}

// -----------------------------------------------------------------------------
// UC8179 e-paper driver for the GDEY075T7-T01.
// -----------------------------------------------------------------------------
void SPI_Write(uint8_t value) { SPI.transfer(value); }

void EPD_WriteCommand(uint8_t command) {
  EPD_CS_LOW();
  EPD_DC_LOW();
  SPI_Write(command);
  EPD_CS_HIGH();
}

void EPD_WriteData(uint8_t data) {
  EPD_CS_LOW();
  EPD_DC_HIGH();
  SPI_Write(data);
  EPD_CS_HIGH();
}

void waitEPDReady() {
  while (digitalRead(BUSY_Pin) == LOW) delay(1);
}

void resetEPD() {
  EPD_RST_LOW();
  delay(10);
  EPD_RST_HIGH();
  delay(10);
}

void initEPD() {
  resetEPD();

  EPD_WriteCommand(0x00);
  EPD_WriteData(0x1F);

  EPD_WriteCommand(0x50);
  EPD_WriteData(0x10);
  EPD_WriteData(0x07);

  EPD_WriteCommand(0x04);
  delay(100);
  waitEPDReady();

  EPD_WriteCommand(0x06);
  EPD_WriteData(0x27);
  EPD_WriteData(0x27);
  EPD_WriteData(0x18);
  EPD_WriteData(0x17);

  EPD_WriteCommand(0xE0);
  EPD_WriteData(0x02);
  EPD_WriteCommand(0xE5);
  EPD_WriteData(0x5A);
}

void displayFrame() {
  // Old image
  EPD_WriteCommand(0x10);
  for (int i = 0; i < FRAME_BYTES; i++) EPD_WriteData(0xFF);

  // New image
  EPD_WriteCommand(0x13);
  for (int i = 0; i < FRAME_BYTES; i++) EPD_WriteData(frame[i]);

  EPD_WriteCommand(0x12);
  delay(10);
  waitEPDReady();
}

void displayRegion(int x, int y, int w, int h) {
  // UC8179 partial-window update. x and w must be byte-aligned.
  // Good Display's UC8179 example sends the end coordinates one pixel before
  // the nominal end of the requested region.
  int xEnd = x + w - 1;
  int yEnd = y + h - 1;

  EPD_WriteCommand(0x50);
  EPD_WriteData(0xA9);
  EPD_WriteData(0x07);

  EPD_WriteCommand(0x91);
  EPD_WriteCommand(0x90);
  EPD_WriteData(x / 256);
  EPD_WriteData(x % 256);
  EPD_WriteData(xEnd / 256);
  EPD_WriteData((xEnd % 256) - 1);
  EPD_WriteData(y / 256);
  EPD_WriteData(y % 256);
  EPD_WriteData(yEnd / 256);
  EPD_WriteData((yEnd % 256) - 1);
  EPD_WriteData(0x01);

  EPD_WriteCommand(0x13);
  for (int yy = y; yy < y + h; yy++) {
    for (int xx = x; xx < x + w; xx += 8) {
      EPD_WriteData(frame[yy * BYTES_PER_ROW + (xx / 8)]);
    }
  }

  EPD_WriteCommand(0x12);
  delay(10);
  waitEPDReady();
  EPD_WriteCommand(0x92);
}

void updateTextEntryRegion() {
  clearRect(24, 72, 752, 42);
  drawRect(24, 72, 752, 42, false);
  drawText(38, 82, newItemText.c_str(), 2);
  displayRegion(24, 72, 752, 42);
}

// -----------------------------------------------------------------------------
// Touch handling. The existing GT911 support files already use TP2/P7:
// SDA GPIO32, SCL GPIO33, INT GPIO36, RST GPIO39.
// -----------------------------------------------------------------------------
bool inBox(uint16_t x, uint16_t y, int bx, int by, int bw, int bh) {
  return x >= bx && x <= bx + bw && y >= by && y <= by + bh;
}

void addLocalItem(const String& item) {
  if (item.length() > 0 && itemCount < MAX_ITEMS) shoppingList[itemCount++] = item;
}

void removeLocalItem(int index) {
  if (index < 0 || index >= itemCount) return;
  for (int i = index; i < itemCount - 1; i++) shoppingList[i] = shoppingList[i + 1];
  shoppingList[itemCount - 1] = "";
  itemCount--;
  if (itemCount == 0) firstVisibleItem = selectedItem = 0;
  else if (selectedItem >= itemCount) selectedItem = itemCount - 1;
}

void fetchListFromAPI() {
  // #ADD API HERE
  // Add the HTTP GET here. Clear shoppingList[], repopulate it in server order,
  // and update itemCount using the response.
}

void pushNewItemToAPI(const String& item) {
  // #ADD API HERE
  // Add the HTTP POST here, for example: {"text":"MILK"}.
}

void deleteItemFromAPI(const String& item) {
  // #ADD API HERE
  // Add the HTTP DELETE here when the API provides stable item IDs.
}

void wakeToList() {
  fetchListFromAPI();
  screenMode = LIST_SCREEN;
  firstVisibleItem = 0;
  selectedItem = -1;
  redrawNeeded = true;
}

void handleKeyboardTouch(uint16_t x, uint16_t y) {
  const int buttonW = 68, buttonH = 55, gapX = 6, gapY = 10;

  for (int row = 0; row < 3; row++) {
    int count = strlen(keyboardRows[row]);
    int rowWidth = count * buttonW + (count - 1) * gapX;
    int startX = (SCREEN_W - rowWidth) / 2;
    int by = 130 + row * (buttonH + gapY);
    for (int col = 0; col < count; col++) {
      int bx = startX + col * (buttonW + gapX);
      if (inBox(x, y, bx, by, buttonW, buttonH)) {
        if (newItemText.length() < 27) newItemText += keyboardRows[row][col];
        partialTextUpdateNeeded = true;
        lastInteraction = millis();
        return;
      }
    }
  }

  if (inBox(x, y, 15, 390, 430, 65)) {
    if (newItemText.length() < 27) newItemText += ' ';
    partialTextUpdateNeeded = true;
    lastInteraction = millis();
  } else if (inBox(x, y, 457, 390, 328, 65)) {
    if (newItemText.length() > 0) {
      addLocalItem(newItemText);
      pushNewItemToAPI(newItemText);
      newItemText = "";
      fetchListFromAPI();
    }
    screenMode = LIST_SCREEN;
    redrawNeeded = true;
  }
}

void handleTouch(uint16_t x, uint16_t y) {
  if (millis() - lastTouch < 350) return;
  lastTouch = millis();
  lastInteraction = millis();

  if (screenMode == IDLE_SCREEN) {
    wakeToList();
    return;
  }

  if (screenMode == KEYBOARD_SCREEN) {
    handleKeyboardTouch(x, y);
    return;
  }

  if (screenMode == DELETE_SCREEN && y >= 95 && y < 95 + VISIBLE_ITEMS * 52) {
    int row = (y - 95) / 52;
    int index = firstVisibleItem + row;
    if (index < itemCount) {
      selectedItem = index;
      redrawNeeded = true;
    }
    return;
  }

  if (inBox(x, y, 20, 405, 120, 55)) {
    if (firstVisibleItem > 0) firstVisibleItem--;
    redrawNeeded = true;
  } else if (inBox(x, y, 150, 405, 120, 55)) {
    if (firstVisibleItem + VISIBLE_ITEMS < itemCount) {
      firstVisibleItem++;
    }
    redrawNeeded = true;
  } else if (inBox(x, y, 300, 405, 180, 55)) {
    if (screenMode == DELETE_SCREEN) {
      if (selectedItem >= 0 && selectedItem < itemCount) {
        deleteItemFromAPI(shoppingList[selectedItem]);
        removeLocalItem(selectedItem);
        fetchListFromAPI();
      }
      screenMode = LIST_SCREEN;
    } else {
      screenMode = DELETE_SCREEN;
      selectedItem = -1;
    }
    redrawNeeded = true;
  } else if (inBox(x, y, 510, 405, 180, 55)) {
    if (screenMode == DELETE_SCREEN) screenMode = LIST_SCREEN;
    else {
      newItemText = "";
      screenMode = KEYBOARD_SCREEN;
    }
    redrawNeeded = true;
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(IRQ_Pin, INPUT);
  pinMode(BUSY_Pin, INPUT);
  pinMode(RES_Pin, OUTPUT);
  pinMode(DC_Pin, OUTPUT);
  pinMode(CS_Pin, OUTPUT);

  digitalWrite(CS_Pin, HIGH);
  digitalWrite(RES_Pin, HIGH);

  SPI.begin();
  SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to WiFi");
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi connected. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi not connected; continuing with local list.");
  }

  // Temporary local data until the API is available.
  addLocalItem("MILK");
  addLocalItem("EGGS");
  addLocalItem("BREAD");

  GT9XX_Initial();
  initEPD();

  lastInteraction = millis();
  drawGui();
  displayFrame();

  Serial.println("E-paper GUI ready");
}

void loop() {
  if (screenMode != IDLE_SCREEN && millis() - lastInteraction >= IDLE_TIMEOUT_MS) {
    screenMode = IDLE_SCREEN;
    selectedItem = -1;
    partialTextUpdateNeeded = false;
    redrawNeeded = true;
  }

  if (redrawNeeded) {
    drawGui();
    displayFrame();
    redrawNeeded = false;
    partialTextUpdateNeeded = false;
  } else if (partialTextUpdateNeeded) {
    updateTextEntryRegion();
    partialTextUpdateNeeded = false;
  }

  // GT911 INT goes low when touch data is available.
  if (digitalRead(IRQ_Pin) == LOW) {
    TPR_Structure.TouchSta |= TP_COORD_UD;
    gt910_isr();

    if (touch_num > 0) {
      uint16_t x = TPR_Structure.x[0];
      uint16_t y = TPR_Structure.y[0];

      Serial.print("Touch X=");
      Serial.print(x);
      Serial.print(" Y=");
      Serial.println(y);

      handleTouch(x, y);
    }

    TPR_Structure.TouchSta = 0;
    for (int i = 0; i < 5; i++) {
      TPR_Structure.x[i] = 0;
      TPR_Structure.y[i] = 0;
    }

    delay(30);
  }
}
