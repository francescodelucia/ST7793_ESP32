/*
 * TouchPaint.ino - Demo interattiva di disegno touch su ST7793 + ESP32
 *
 * Mostra il funzionamento simultaneo di display parallelo 8-bit e touch resistivo
 * su pin condivisi senza artefatti grafici.
 *
 * Suggerimento: esegui prima TouchCalibration.ino e incolla qui i tuoi valori!
 */

#include <Arduino.h>
#include <ST7793_ESP32.h>
#include <ST7793_Touch.h>

ST7793_ESP32 tft(ST7793_Pins::defaultPins());
ST7793_Touch touch(tft, ST7793_TouchPins::defaultPins());

// Incolla qui i valori ottenuti da TouchCalibration.ino
ST7793_TouchCalibration myCal = {
    /* xMin   */ 450,
    /* xMax   */ 3650,
    /* yMin   */ 3720,
    /* yMax   */ 380,
    /* swapXY */ false
};

static constexpr int16_t BAR_H = 38;
static const uint16_t PALETTE[6] = {
    ST7793_RED, ST7793_YELLOW, ST7793_GREEN,
    ST7793_CYAN, ST7793_BLUE, ST7793_WHITE
};

uint16_t activeColor = ST7793_CYAN;
uint8_t  brushRadius = 3;
uint8_t  currentRot  = 0;

void drawUI() {
    tft.fillScreen(ST7793_BLACK);

    int16_t w = tft.width();
    int16_t slotW = w / 8; // 6 colori + CLEAR + ROT

    for (int i = 0; i < 6; ++i) {
        int16_t bx = i * slotW;
        tft.fillRect(bx, 0, slotW, BAR_H, PALETTE[i]);
        if (PALETTE[i] == activeColor) {
            tft.drawRect(bx + 1, 1, slotW - 2, BAR_H - 2, ST7793_BLACK);
            tft.drawRect(bx + 2, 2, slotW - 4, BAR_H - 4, ST7793_BLACK);
        }
    }

    // Pulsante CLEAR
    int16_t clrX = 6 * slotW;
    tft.fillRect(clrX, 0, slotW, BAR_H, ST7793_DARKGREY);
    tft.drawRect(clrX, 0, slotW, BAR_H, ST7793_WHITE);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(1);
    tft.setCursor(clrX + 4, 15);
    tft.print("CLR");

    // Pulsante ROT (ruota lo schermo 0->1->2->3)
    int16_t rotX = 7 * slotW;
    tft.fillRect(rotX, 0, w - rotX, BAR_H, ST7793_NAVY);
    tft.drawRect(rotX, 0, w - rotX, BAR_H, ST7793_WHITE);
    tft.setCursor(rotX + 4, 15);
    tft.print("ROT");

    tft.drawFastHLine(0, BAR_H, w, ST7793_LIGHTGREY);
}

void setup() {
    Serial.begin(115200);
    delay(200);

    if (!tft.begin()) {
        Serial.println("Errore pin display!");
        while (true) delay(1000);
    }

    touch.begin();
    touch.setCalibration(myCal);

    tft.setRotation(currentRot);
    drawUI();
}

void loop() {
    ST7793_TouchPoint pt = touch.getPoint();
    if (!pt.touched) {
        delay(8);
        return;
    }

    if (pt.y < BAR_H) {
        int16_t slotW = tft.width() / 8;
        int16_t idx   = pt.x / slotW;

        if (idx >= 0 && idx < 6) {
            activeColor = PALETTE[idx];
            // Ridisegna solo la barra superiore
            int16_t w = tft.width();
            for (int i = 0; i < 6; ++i) {
                int16_t bx = i * slotW;
                tft.fillRect(bx, 0, slotW, BAR_H, PALETTE[i]);
                if (PALETTE[i] == activeColor) {
                    tft.drawRect(bx + 1, 1, slotW - 2, BAR_H - 2, ST7793_BLACK);
                    tft.drawRect(bx + 2, 2, slotW - 4, BAR_H - 4, ST7793_BLACK);
                }
            }
            tft.drawFastHLine(0, BAR_H, w, ST7793_LIGHTGREY);
            delay(150);
        } else if (idx == 6) {
            // CLEAR
            tft.fillRect(0, BAR_H + 1, tft.width(), tft.height() - BAR_H - 1, ST7793_BLACK);
            delay(200);
        } else {
            // ROT
            currentRot = (currentRot + 1) & 3;
            tft.setRotation(currentRot);
            drawUI();
            delay(250);
        }
    } else if (pt.y > BAR_H + brushRadius) {
        tft.fillCircle(pt.x, pt.y, brushRadius, activeColor);
    }

    delay(5);
}
