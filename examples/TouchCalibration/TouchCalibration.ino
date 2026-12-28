/*
 * TouchCalibration.ino - Utility guidata di calibrazione touch per ST7793 su ESP32
 *
 * Tocca i 4 mirini negli angoli in orientamento Portrait (rotation 0).
 * Al termine stampa su Serial Monitor la struct ST7793_TouchCalibration pronta
 * da copiare nei tuoi sketch.
 */

#include <Arduino.h>
#include <ST7793_ESP32.h>
#include <ST7793_Touch.h>

ST7793_ESP32 tft(ST7793_Pins::defaultPins());
ST7793_Touch touch(tft, ST7793_TouchPins::defaultPins());

static constexpr int16_t INSET = 24;

void drawCrosshair(int16_t x, int16_t y, uint16_t color) {
    tft.drawFastHLine(x - 12, y, 25, color);
    tft.drawFastVLine(x, y - 12, 25, color);
    tft.drawCircle(x, y, 7, color);
}

bool captureCorner(int16_t cx, int16_t cy, const char *label, int16_t &outRawX, int16_t &outRawY) {
    tft.fillScreen(ST7793_BLACK);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(2);
    tft.setCursor(16, 175);
    tft.println("Tocca il mirino:");
    tft.setTextColor(ST7793_YELLOW);
    tft.setCursor(16, 200);
    tft.println(label);

    drawCrosshair(cx, cy, ST7793_RED);

    // Attendi rilascio precedente
    while (touch.isTouched()) {
        delay(20);
    }
    delay(150);

    // Raccogli 12 campioni stabili mentre l'utente tiene premuto
    int32_t sumX = 0, sumY = 0;
    int count = 0;
    while (count < 12) {
        ST7793_TouchPoint p = touch.getRawPoint();
        if (p.touched) {
            sumX += p.rawX;
            sumY += p.rawY;
            ++count;
            delay(15);
        } else {
            // Reset se il tocco si interrompe troppo presto
            if (count > 0 && count < 4) {
                sumX = 0;
                sumY = 0;
                count = 0;
            }
            delay(15);
        }
    }

    drawCrosshair(cx, cy, ST7793_GREEN);
    outRawX = static_cast<int16_t>(sumX / count);
    outRawY = static_cast<int16_t>(sumY / count);

    Serial.printf("%-14s -> rawX=%4d  rawY=%4d\n", label, outRawX, outRawY);

    while (touch.isTouched()) {
        delay(20);
    }
    delay(200);
    return true;
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== ST7793_ESP32 Touch Calibration ===");

    if (!tft.begin()) {
        Serial.println("Errore inizializzazione display!");
        while (true) delay(1000);
    }
    touch.begin();
    tft.setRotation(0);

    int16_t tlX, tlY, trX, trY, blX, blY, brX, brY;
    captureCorner(INSET,                    INSET,                     "ALTO-SINISTRA", tlX, tlY);
    captureCorner(ST7793_WIDTH - 1 - INSET, INSET,                     "ALTO-DESTRA",   trX, trY);
    captureCorner(INSET,                    ST7793_HEIGHT - 1 - INSET, "BASSO-SINISTRA", blX, blY);
    captureCorner(ST7793_WIDTH - 1 - INSET, ST7793_HEIGHT - 1 - INSET, "BASSO-DESTRA",  brX, brY);

    // Verifica automatica se X e Y sono invertiti sullo shield
    int32_t dxHoriz = abs((trX + brX) - (tlX + blX));
    int32_t dyHoriz = abs((trY + brY) - (tlY + blY));
    bool swapXY = (dyHoriz > dxHoriz);

    auto pickX = [&](int16_t rx, int16_t ry) { return swapXY ? ry : rx; };
    auto pickY = [&](int16_t rx, int16_t ry) { return swapXY ? rx : ry; };

    float leftRaw   = (pickX(tlX, tlY) + pickX(blX, blY)) * 0.5f;
    float rightRaw  = (pickX(trX, trY) + pickX(brX, brY)) * 0.5f;
    float topRaw    = (pickY(tlX, tlY) + pickY(trX, trY)) * 0.5f;
    float bottomRaw = (pickY(blX, blY) + pickY(brX, brY)) * 0.5f;

    // Estrapola dai punti a distanza INSET fino ai bordi reali (0 .. W-1 / H-1)
    float spanW = static_cast<float>(ST7793_WIDTH - 1 - 2 * INSET);
    float spanH = static_cast<float>(ST7793_HEIGHT - 1 - 2 * INSET);

    float rawPerPxX = (rightRaw - leftRaw) / spanW;
    float rawPerPxY = (bottomRaw - topRaw) / spanH;

    ST7793_TouchCalibration cal;
    cal.xMin   = static_cast<int16_t>(lroundf(leftRaw - rawPerPxX * INSET));
    cal.xMax   = static_cast<int16_t>(lroundf(rightRaw + rawPerPxX * INSET));
    cal.yMin   = static_cast<int16_t>(lroundf(topRaw - rawPerPxY * INSET));
    cal.yMax   = static_cast<int16_t>(lroundf(bottomRaw + rawPerPxY * INSET));
    cal.swapXY = swapXY;

    touch.setCalibration(cal);

    Serial.println("\n--- Copia nel tuo sketch ---");
    Serial.println("ST7793_TouchCalibration cal = {");
    Serial.printf("    .xMin   = %d,\n", cal.xMin);
    Serial.printf("    .xMax   = %d,\n", cal.xMax);
    Serial.printf("    .yMin   = %d,\n", cal.yMin);
    Serial.printf("    .yMax   = %d,\n", cal.yMax);
    Serial.printf("    .swapXY = %s\n", cal.swapXY ? "true" : "false");
    Serial.println("};");
    Serial.println("touch.setCalibration(cal);");
    Serial.println("----------------------------\n");

    tft.fillScreen(ST7793_BLACK);
    tft.setTextColor(ST7793_GREEN);
    tft.setTextSize(2);
    tft.setCursor(12, 16);
    tft.println("Calibrazione OK!");
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(1);
    tft.setCursor(12, 44);
    tft.printf("xMin=%d xMax=%d", cal.xMin, cal.xMax);
    tft.setCursor(12, 58);
    tft.printf("yMin=%d yMax=%d swapXY=%d", cal.yMin, cal.yMax, cal.swapXY ? 1 : 0);
    tft.setCursor(12, 78);
    tft.println("Tocca lo schermo per verificare...");
}

void loop() {
    ST7793_TouchPoint pt = touch.getPoint();
    if (pt.touched) {
        tft.fillCircle(pt.x, pt.y, 3, ST7793_CYAN);
        Serial.printf("x=%3d y=%3d (raw %4d,%4d z=%4d)\n", pt.x, pt.y, pt.rawX, pt.rawY, pt.z);
    }
    delay(10);
}
