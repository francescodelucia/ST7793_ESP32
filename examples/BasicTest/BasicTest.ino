/*
 * BasicTest.ino - Test completo del display ST7793 (240x400) su ESP32
 *
 * Verifica:
 *  - Lettura ID controller (atteso: 0x7793 o 0xB509)
 *  - Benchmark velocita' riempimento schermo (FPS)
 *  - Tutte e 4 le rotazioni hardware (0, 1, 2, 3)
 *  - Primitive Adafruit_GFX e lettura pixel da GRAM (readPixel)
 *  - Inversione colori (invertDisplay)
 *  - Scroll verticale hardware (vertScroll)
 */

#include <Arduino.h>
#include <ST7793_ESP32.h>

// Usa la mappatura pin di default per ESP32 DevKit (vedi README.md)
// Oppure personalizza ST7793_Pins prima di passarlo al costruttore.
ST7793_ESP32 tft(ST7793_Pins::defaultPins());

void testRotations() {
    const char *labels[4] = {
        "Rot 0: Portrait (240x400)",
        "Rot 1: Landscape (400x240)",
        "Rot 2: Portrait 180",
        "Rot 3: Landscape 270"
    };
    const uint16_t bgColors[4] = {
        ST7793_NAVY, ST7793_DARKGREEN, ST7793_MAROON, ST7793_PURPLE
    };

    for (uint8_t r = 0; r < 4; ++r) {
        tft.setRotation(r);
        tft.fillScreen(bgColors[r]);

        // Cornice sul bordo esatto per verificare l'assenza di offset
        tft.drawRect(0, 0, tft.width(), tft.height(), ST7793_WHITE);
        tft.drawRect(2, 2, tft.width() - 4, tft.height() - 4, ST7793_YELLOW);

        // Angolo top-left evidenziato in rosso
        tft.fillTriangle(4, 4, 28, 4, 4, 28, ST7793_RED);

        tft.setTextColor(ST7793_WHITE);
        tft.setTextSize(2);
        tft.setCursor(16, 40);
        tft.println(labels[r]);

        tft.setTextSize(1);
        tft.setCursor(16, 72);
        tft.printf("width=%d  height=%d", tft.width(), tft.height());

        delay(1800);
    }
    tft.setRotation(0);
}

void testBenchmarkAndReadback() {
    tft.setRotation(0);

    uint32_t t0 = micros();
    tft.fillScreen(ST7793_RED);
    tft.fillScreen(ST7793_GREEN);
    tft.fillScreen(ST7793_BLUE);
    tft.fillScreen(ST7793_BLACK);
    uint32_t elapsedUs = micros() - t0;

    float msPerFrame = (elapsedUs / 4.0f) / 1000.0f;
    float fps        = 1000.0f / msPerFrame;

    Serial.printf("FillScreen medio: %.2f ms (%.1f FPS)\n", msPerFrame, fps);

    // Test readPixel (richiede pin RD collegato)
    tft.fillRect(10, 10, 20, 20, ST7793_CYAN);
    uint16_t readBack = tft.readPixel(15, 15);
    Serial.printf("readPixel(15,15) scritto=0x%04X  letto=0x%04X\n", ST7793_CYAN, readBack);

    tft.fillScreen(ST7793_BLACK);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(2);
    tft.setCursor(10, 20);
    tft.println("ST7793 ESP32 OK");

    tft.setTextSize(2);
    tft.setTextColor(ST7793_CYAN);
    tft.setCursor(10, 56);
    tft.printf("%.1f ms/frame", msPerFrame);
    tft.setCursor(10, 80);
    tft.printf("%.1f FPS", fps);

    // Bande colore per test inversione e scroll
    const uint16_t palette[6] = {
        ST7793_RED, ST7793_ORANGE, ST7793_YELLOW,
        ST7793_GREEN, ST7793_CYAN, ST7793_MAGENTA
    };
    for (int i = 0; i < 6; ++i) {
        tft.fillRect(10 + i * 36, 130, 32, 120, palette[i]);
    }
    tft.drawCircle(120, 320, 50, ST7793_WHITE);
    tft.fillCircle(120, 320, 30, ST7793_BLUE);
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== ST7793_ESP32 BasicTest ===");

    Serial.printf("Target compilato: %s\n", ST7793_ESP32::targetName());
    const ST7793_Pins &p = tft.pins();
    Serial.printf("Pin -> RD=%d WR=%d RS=%d CS=%d RST=%d | D0..D7={%d,%d,%d,%d,%d,%d,%d,%d}\n",
                  p.rd, p.wr, p.rs, p.cs, p.rst,
                  p.d[0], p.d[1], p.d[2], p.d[3], p.d[4], p.d[5], p.d[6], p.d[7]);

    if (!tft.begin()) {
        Serial.printf("ERRORE: configurazione pin non valida! Pin rifiutato: GPIO %d\n",
                      tft.lastInvalidPin());
        while (true) delay(1000);
    }

    uint16_t id = tft.readID();
    Serial.printf("Controller ID letto: 0x%04X\n", id);

    testBenchmarkAndReadback();
    delay(2000);

    // Test inversione colori
    Serial.println("Test invertDisplay...");
    tft.invertDisplay(true);
    delay(1200);
    tft.invertDisplay(false);
    delay(800);

    // Test scroll verticale hardware
    Serial.println("Test vertScroll hardware...");
    for (int16_t v = 0; v <= 400; v += 4) {
        tft.vertScroll(v);
        delay(10);
    }
    tft.setScrollEnabled(false);
    delay(500);

    // Test 4 rotazioni
    testRotations();
    testBenchmarkAndReadback();
}

void loop() {
    // Ciclo morbido di scroll verticale
    static int16_t scrollPos = 0;
    tft.vertScroll(scrollPos);
    scrollPos = (scrollPos + 2) % ST7793_HEIGHT;
    delay(20);
}
