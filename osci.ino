#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>

#define TFT_CS    PA4
#define TFT_RST   PA3
#define TFT_DC    PA2
#define ENC_A     PB8
#define ENC_B     PB9
#define ENC_BTN   PB12
#define ADC_PIN   PA0

Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RST);

const int W = 320;
const int H = 240;
uint16_t samples[W];
uint16_t prevSamples[W];

int timeScale = 1;
bool paused = false;
int lastEncA = HIGH;
unsigned long lastBtnTime = 0;

void drawGrid() {
  tft.fillScreen(ILI9341_BLACK);
  for (int x = 0; x < W; x += 40) tft.drawFastVLine(x, 20, H - 20, 0x2104);
  for (int y = 20; y < H; y += 40) tft.drawFastHLine(0, y, W, 0x2104);
  tft.drawRect(0, 20, W, H - 20, ILI9341_DARKGREY);
}

void updateHeader(float vMax, float vMin) {
  tft.fillRect(0, 0, W, 19, ILI9341_NAVY);
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(1);
  tft.setCursor(5, 6);
  tft.print("Vmax:"); tft.print(vMax, 2); tft.print("V  ");
  tft.print("Vmin:"); tft.print(vMin, 2); tft.print("V  ");
  tft.print("Step:"); tft.print(timeScale); tft.print("us ");
  if (paused) {
    tft.setTextColor(ILI9341_YELLOW);
    tft.print("[STOP]");
  }
}

void setup() {
  pinMode(ENC_A, INPUT);
  pinMode(ENC_B, INPUT);
  pinMode(ENC_BTN, INPUT_PULLUP);
  pinMode(ADC_PIN, INPUT_ANALOG);
  analogReadResolution(12);

  tft.begin();
  tft.setRotation(1);
  drawGrid();
  updateHeader(0, 0);
}

void loop() {
  if (digitalRead(ENC_BTN) == LOW && millis() - lastBtnTime > 250) {
    paused = !paused;
    lastBtnTime = millis();
  }

  int curA = digitalRead(ENC_A);
  if (curA != lastEncA && curA == LOW) {
    if (digitalRead(ENC_B) == HIGH) timeScale = min(500, timeScale + 5);
    else timeScale = max(0, timeScale - 5);
  }
  lastEncA = curA;

  if (paused) {
    delay(20);
    return;
  }

  uint16_t rawMax = 0, rawMin = 4095;
  for (int i = 0; i < W; i++) {
    uint16_t val = analogRead(ADC_PIN);
    samples[i] = val;
    if (val > rawMax) rawMax = val;
    if (val < rawMin) rawMin = val;
    if (timeScale > 0) delayMicroseconds(timeScale);
  }

  for (int i = 1; i < W; i++) {
    int yPrev1 = map(prevSamples[i - 1], 0, 4095, H - 3, 22);
    int yPrev2 = map(prevSamples[i], 0, 4095, H - 3, 22);
    tft.drawLine(i - 1, yPrev1, i, yPrev2, ILI9341_BLACK);

    int yNew1 = map(samples[i - 1], 0, 4095, H - 3, 22);
    int yNew2 = map(samples[i], 0, 4095, H - 3, 22);
    tft.drawLine(i - 1, yNew1, i, yNew2, ILI9341_GREEN);
  }

  memcpy(prevSamples, samples, sizeof(samples));

  float vMax = (rawMax * 3.3f / 4095.0f) * 11.0f;
  float vMin = (rawMin * 3.3f / 4095.0f) * 11.0f;
  updateHeader(vMax, vMin);
}
