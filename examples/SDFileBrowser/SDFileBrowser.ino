/*
 * SDFileBrowser.ino - Lettore e browser file microSD su ST7793 + Touch (ESP32 / ESP32-S3)
 *
 * Funzionalita':
 *  - Inizializza lo slot microSD dello shield su bus SPI hardware (FSPI su S3, VSPI su ESP32)
 *  - Mostra tipo scheda, capacita' e percorso corrente nella barra superiore
 *  - Elenca cartelle ([DIR]) e file con dimensione formattata (B / KB / MB)
 *  - Navigazione touch:
 *      * Tocca una cartella per entrarci
 *      * Tocca un file di testo (.txt, .csv, .log, .json, .md, .ini, ecc.) per leggerlo a video
 *      * Barra inferiore: < PREC | SUCC > | SU | AGGIORNA
 *  - Stampa l'elenco completo anche su Serial Monitor (115200 baud)
 *
 * Collegamento microSD (Shield UNO -> ESP32-S3 DevKitC):
 *   D10 (SD_CS)   -> GPIO 10
 *   D11 (SD_MOSI) -> GPIO 11
 *   D12 (SD_MISO) -> GPIO 13
 *   D13 (SD_SCK)  -> GPIO 12
 *
 * Collegamento microSD (Shield UNO -> ESP32 classico DevKit):
 *   D10 (SD_CS)   -> GPIO 5
 *   D11 (SD_MOSI) -> GPIO 23
 *   D12 (SD_MISO) -> GPIO 19
 *   D13 (SD_SCK)  -> GPIO 18
 */

#include <Arduino.h>
#include <SPI.h>
#include <FS.h>
#include <SD.h>
#include <ST7793_ESP32.h>
#include <ST7793_Touch.h>
#include <cstring>
#include <strings.h>

// Pin SPI hardware per lo slot microSD dello shield
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  static constexpr int8_t SD_SCK  = 12;
  static constexpr int8_t SD_MISO = 13;
  static constexpr int8_t SD_MOSI = 11;
  static constexpr int8_t SD_CS   = 10;
#else
  static constexpr int8_t SD_SCK  = 18;
  static constexpr int8_t SD_MISO = 19;
  static constexpr int8_t SD_MOSI = 23;
  static constexpr int8_t SD_CS   = 5;
#endif

// Velocita' SPI provate in cascata (da veloce a ultra-sicura per shield con resistenze serie)
static constexpr uint32_t SD_SPI_SPEEDS[] = { 4000000, 1000000, 400000 };

ST7793_ESP32 tft(ST7793_Pins::defaultPins());
ST7793_Touch touch(tft, ST7793_TouchPins::defaultPins(tft.pins()));

// Calibrazione touch (asse Y gia' invertito come sul tuo shield ST7793)
ST7793_TouchCalibration myCal = {
    /* xMin   */ 450,
    /* xMax   */ 3650,
    /* yMin   */ 3720,
    /* yMax   */ 380,
    /* swapXY */ false
};

// Layout grafico (Portrait 240x400)
static constexpr int16_t HEADER_H      = 48;
static constexpr int16_t FOOTER_H      = 42;
static constexpr int16_t ROW_H         = 26;
static constexpr int16_t ROWS_PER_PAGE = (ST7793_HEIGHT - HEADER_H - FOOTER_H) / ROW_H; // 11 righe
static constexpr size_t  MAX_ENTRIES   = 96;
static constexpr size_t  NAME_LEN      = 48;
static constexpr size_t  PATH_LEN      = 160;

struct FileEntry {
    char     name[NAME_LEN];
    uint32_t size;
    bool     isDir;
};

static FileEntry g_entries[MAX_ENTRIES];
static size_t    g_entryCount = 0;
static size_t    g_page       = 0;
static char      g_cwd[PATH_LEN] = "/";
static bool      g_sdMounted  = false;
static char      g_sdSummary[40] = "SD: --";
static char      g_sdDiag[44]    = "";

// -----------------------------------------------------------------------------
// Utilità percorsi e formattazione
// -----------------------------------------------------------------------------
static const char *extractBaseName(const char *raw) {
    if (!raw) return "";
    const char *slash = strrchr(raw, '/');
    return slash ? (slash + 1) : raw;
}

static void buildChildPath(char *out, size_t outSize, const char *dir, const char *name) {
    if (strcmp(dir, "/") == 0) {
        snprintf(out, outSize, "/%s", name);
    } else {
        snprintf(out, outSize, "%s/%s", dir, name);
    }
}

static void goParentDir() {
    if (strcmp(g_cwd, "/") == 0) return;
    char *slash = strrchr(g_cwd, '/');
    if (!slash || slash == g_cwd) {
        strcpy(g_cwd, "/");
    } else {
        *slash = '\0';
    }
}

static void formatSize(uint32_t bytes, char *out, size_t outSize) {
    if (bytes < 1024U) {
        snprintf(out, outSize, "%lu B", static_cast<unsigned long>(bytes));
    } else if (bytes < 1024UL * 1024UL) {
        snprintf(out, outSize, "%.1f KB", bytes / 1024.0f);
    } else {
        snprintf(out, outSize, "%.1f MB", bytes / (1024.0f * 1024.0f));
    }
}

static bool isPreviewableTextFile(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    static const char *EXTS[] = {
        ".txt", ".log", ".csv", ".json", ".md", ".ini", ".cfg", ".xml", ".h", ".cpp", ".ino"
    };
    for (const char *ext : EXTS) {
        if (strcasecmp(dot, ext) == 0) return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// Diagnostica SPI a basso livello (invia CMD0 a 400 kHz per capire se la SD risponde)
// -----------------------------------------------------------------------------
static uint8_t probeRawSD_CMD0() {
    pinMode(SD_CS, OUTPUT);
    digitalWrite(SD_CS, HIGH);
    pinMode(SD_MISO, INPUT_PULLUP);

    SPI.begin(SD_SCK, SD_MISO, SD_MOSI, -1);
    SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));

    // >= 74 cicli di clock con CS HIGH per svegliare la microSD in modo SPI
    for (int i = 0; i < 12; ++i) {
        SPI.transfer(0xFF);
    }

    // Invia CMD0 (GO_IDLE_STATE): risposta attesa = 0x01
    digitalWrite(SD_CS, LOW);
    SPI.transfer(0x40);
    SPI.transfer(0x00);
    SPI.transfer(0x00);
    SPI.transfer(0x00);
    SPI.transfer(0x00);
    SPI.transfer(0x95);

    uint8_t r1 = 0xFF;
    for (int i = 0; i < 10; ++i) {
        r1 = SPI.transfer(0xFF);
        if (r1 != 0xFF) break;
    }

    digitalWrite(SD_CS, HIGH);
    SPI.transfer(0xFF);
    SPI.endTransaction();
    return r1;
}

// -----------------------------------------------------------------------------
// Lettura SD e ordinamento (cartelle prima, poi file in ordine alfabetico)
// -----------------------------------------------------------------------------
static bool mountSD() {
    if (g_sdMounted) {
        SD.end();
        g_sdMounted = false;
    }
    g_sdDiag[0] = '\0';

    pinMode(SD_CS, OUTPUT);
    digitalWrite(SD_CS, HIGH);
    pinMode(SD_MISO, INPUT_PULLUP);
    SPI.begin(SD_SCK, SD_MISO, SD_MOSI, -1);

    bool ok = false;
    uint32_t usedHz = 0;
    for (uint32_t hz : SD_SPI_SPEEDS) {
        Serial.printf("Tentativo mount microSD a %lu Hz (CS=%d MOSI=%d MISO=%d SCK=%d)...\n",
                      static_cast<unsigned long>(hz), SD_CS, SD_MOSI, SD_MISO, SD_SCK);
        if (SD.begin(SD_CS, SPI, hz)) {
            ok = true;
            usedHz = hz;
            break;
        }
        SD.end();
        delay(50);
    }

    if (!ok) {
        uint8_t r1 = probeRawSD_CMD0();
        Serial.printf("ERRORE: Impossibile montare la microSD! Risposta raw CMD0 = 0x%02X\n", r1);
        if (r1 == 0xFF) {
            Serial.println(" -> 0xFF: la SD NON risponde (verifica 3.3V sullo slot SD, pin 3V3 shield, o cavi D10-D13).");
            snprintf(g_sdDiag, sizeof(g_sdDiag), "CMD0=0xFF (no risposta/3.3V?)");
        } else if (r1 == 0x00) {
            Serial.println(" -> 0x00: MISO tenuto a massa/corto o cablaggio invertito.");
            snprintf(g_sdDiag, sizeof(g_sdDiag), "CMD0=0x00 (MISO basso/corto)");
        } else if (r1 == 0x01) {
            Serial.println(" -> 0x01: cablaggio OK! Probabile filesystem non FAT32 (es. exFAT) o scheda >32GB.");
            snprintf(g_sdDiag, sizeof(g_sdDiag), "CMD0=0x01 (OK HW! Serve FAT32)");
        } else {
            Serial.printf(" -> Risposta inattesa 0x%02X (controlla cavi/resistenze shield).\n", r1);
            snprintf(g_sdDiag, sizeof(g_sdDiag), "CMD0=0x%02X (errore SPI)", r1);
        }
        g_sdMounted = false;
        snprintf(g_sdSummary, sizeof(g_sdSummary), "microSD non rilevata");
        return false;
    }

    uint8_t cardType = SD.cardType();
    if (cardType == CARD_NONE) {
        g_sdMounted = false;
        snprintf(g_sdSummary, sizeof(g_sdSummary), "Nessuna scheda inserita");
        Serial.println("ERRORE: Nessuna scheda microSD inserita!");
        return false;
    }

    const char *typeStr = "SD";
    if (cardType == CARD_MMC)       typeStr = "MMC";
    else if (cardType == CARD_SDHC) typeStr = "SDHC";
    else if (cardType != CARD_SD)   typeStr = "UNK";

    uint64_t sizeMB = SD.cardSize() / (1024ULL * 1024ULL);
    if (sizeMB >= 1024ULL) {
        snprintf(g_sdSummary, sizeof(g_sdSummary), "%s %.1f GB", typeStr, sizeMB / 1024.0f);
    } else {
        snprintf(g_sdSummary, sizeof(g_sdSummary), "%s %llu MB", typeStr, static_cast<unsigned long long>(sizeMB));
    }

    Serial.printf("microSD montata a %lu Hz: %s\n", static_cast<unsigned long>(usedHz), g_sdSummary);
    g_sdMounted = true;
    return true;
}

static void loadDirectory(const char *path) {
    g_entryCount = 0;
    g_page       = 0;

    if (!g_sdMounted) return;

    File dir = SD.open(path);
    if (!dir || !dir.isDirectory()) {
        Serial.printf("Impossibile aprire directory: %s\n", path);
        if (dir) dir.close();
        return;
    }

    Serial.printf("\n--- Contenuto di %s ---\n", path);
    File entry = dir.openNextFile();
    while (entry && g_entryCount < MAX_ENTRIES) {
        const char *base = extractBaseName(entry.name());
        // Salta cartelle di sistema nascoste (es. System Volume Information / ._*)
        if (base[0] != '\0' && base[0] != '.') {
            FileEntry &dst = g_entries[g_entryCount++];
            strncpy(dst.name, base, NAME_LEN - 1);
            dst.name[NAME_LEN - 1] = '\0';
            dst.isDir = entry.isDirectory();
            dst.size  = dst.isDir ? 0 : static_cast<uint32_t>(entry.size());

            if (dst.isDir) {
                Serial.printf("  [DIR]  %s\n", dst.name);
            } else {
                Serial.printf("  [FILE] %-28s %lu B\n", dst.name, static_cast<unsigned long>(dst.size));
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();

    // Ordina: prima le cartelle, poi i file (alfabetico case-insensitive)
    for (size_t i = 1; i < g_entryCount; ++i) {
        FileEntry key = g_entries[i];
        int j = static_cast<int>(i) - 1;
        while (j >= 0) {
            bool swapNeeded = false;
            if (key.isDir != g_entries[j].isDir) {
                swapNeeded = key.isDir;
            } else {
                swapNeeded = (strcasecmp(key.name, g_entries[j].name) < 0);
            }
            if (!swapNeeded) break;
            g_entries[j + 1] = g_entries[j];
            --j;
        }
        g_entries[j + 1] = key;
    }
}

// -----------------------------------------------------------------------------
// Interfaccia grafica sul display ST7793
// -----------------------------------------------------------------------------
static void drawFooterButton(int16_t x, int16_t w, const char *label, uint16_t bg, bool enabled) {
    int16_t y = ST7793_HEIGHT - FOOTER_H;
    uint16_t fill = enabled ? bg : ST7793_DARKGREY;
    uint16_t fg   = enabled ? ST7793_WHITE : ST7793_LIGHTGREY;

    tft.fillRect(x + 2, y + 4, w - 4, FOOTER_H - 8, fill);
    tft.drawRect(x + 2, y + 4, w - 4, FOOTER_H - 8, ST7793_LIGHTGREY);

    tft.setTextSize(1);
    tft.setTextColor(fg);
    int16_t textW = static_cast<int16_t>(strlen(label)) * 6;
    tft.setCursor(x + (w - textW) / 2, y + (FOOTER_H - 8) / 2);
    tft.print(label);
}

static void drawErrorScreen() {
    tft.fillScreen(ST7793_BLACK);
    tft.fillRect(0, 0, ST7793_WIDTH, HEADER_H, ST7793_MAROON);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(2);
    tft.setCursor(10, 14);
    tft.print("ERRORE microSD");

    tft.setTextSize(1);
    tft.setTextColor(ST7793_YELLOW);
    tft.setCursor(10, 62);
    tft.println(g_sdSummary);
    if (g_sdDiag[0] != '\0') {
        tft.setTextColor(ST7793_ORANGE);
        tft.setCursor(10, 78);
        tft.println(g_sdDiag);
    }

    tft.setTextColor(ST7793_WHITE);
    tft.setCursor(10, 96);
    tft.println("Controlla scheda FAT32 e cavi SPI:");
    tft.setCursor(10, 118);
    tft.printf("  D10 (SD_CS)   -> GPIO %d\n", SD_CS);
    tft.setCursor(10, 134);
    tft.printf("  D11 (SD_MOSI) -> GPIO %d\n", SD_MOSI);
    tft.setCursor(10, 150);
    tft.printf("  D12 (SD_MISO) -> GPIO %d\n", SD_MISO);
    tft.setCursor(10, 166);
    tft.printf("  D13 (SD_SCK)  -> GPIO %d\n", SD_SCK);

    tft.setTextColor(ST7793_CYAN);
    tft.setCursor(10, 210);
    tft.println("Inserisci la microSD e tocca AGGIORNA");

    // Mostra solo pulsante AGGIORNA in basso
    tft.fillRect(0, ST7793_HEIGHT - FOOTER_H, ST7793_WIDTH, FOOTER_H, ST7793_BLACK);
    drawFooterButton(0, ST7793_WIDTH, "AGGIORNA / RIPROVA", ST7793_DARKGREEN, true);
}

static uint16_t rowBgAltColor() {
    return ST7793_ESP32::color565(18, 22, 30);
}

static void drawFileList() {
    if (!g_sdMounted) {
        drawErrorScreen();
        return;
    }

    size_t totalPages = (g_entryCount == 0)
                            ? 1
                            : ((g_entryCount + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE);
    if (g_page >= totalPages) g_page = totalPages - 1;

    // Header
    tft.fillRect(0, 0, ST7793_WIDTH, HEADER_H, ST7793_NAVY);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(2);
    tft.setCursor(8, 6);
    tft.print("microSD");

    tft.setTextSize(1);
    tft.setTextColor(ST7793_CYAN);
    tft.setCursor(116, 10);
    tft.print(g_sdSummary);

    // Percorso corrente + pagina
    tft.setTextColor(ST7793_YELLOW);
    tft.setCursor(8, 30);
    char pathDisp[30];
    if (strlen(g_cwd) > 26) {
        snprintf(pathDisp, sizeof(pathDisp), "...%s", g_cwd + strlen(g_cwd) - 23);
    } else {
        strncpy(pathDisp, g_cwd, sizeof(pathDisp) - 1);
        pathDisp[sizeof(pathDisp) - 1] = '\0';
    }
    tft.print(pathDisp);

    char pageStr[12];
    snprintf(pageStr, sizeof(pageStr), "%u/%u",
             static_cast<unsigned>(g_page + 1), static_cast<unsigned>(totalPages));
    tft.setTextColor(ST7793_LIGHTGREY);
    tft.setCursor(ST7793_WIDTH - static_cast<int16_t>(strlen(pageStr)) * 6 - 8, 30);
    tft.print(pageStr);
    tft.drawFastHLine(0, HEADER_H - 1, ST7793_WIDTH, ST7793_CYAN);

    // Area lista file
    tft.fillRect(0, HEADER_H, ST7793_WIDTH, ST7793_HEIGHT - HEADER_H - FOOTER_H, ST7793_BLACK);

    if (g_entryCount == 0) {
        tft.setTextColor(ST7793_LIGHTGREY);
        tft.setTextSize(2);
        tft.setCursor(28, HEADER_H + 60);
        tft.print("(Cartella vuota)");
    } else {
        size_t startIdx = g_page * ROWS_PER_PAGE;
        for (int16_t row = 0; row < ROWS_PER_PAGE; ++row) {
            size_t idx = startIdx + row;
            if (idx >= g_entryCount) break;

            int16_t y = HEADER_H + row * ROW_H;
            uint16_t rowBg = (row & 1) ? ST7793_BLACK : rowBgAltColor();
            tft.fillRect(0, y, ST7793_WIDTH, ROW_H, rowBg);
            tft.drawFastHLine(0, y + ROW_H - 1, ST7793_WIDTH, ST7793_DARKGREY);

            const FileEntry &e = g_entries[idx];
            tft.setTextSize(1);

            if (e.isDir) {
                tft.fillRect(6, y + 7, 12, 10, ST7793_YELLOW);
                tft.setTextColor(ST7793_YELLOW);
                tft.setCursor(24, y + 9);
                char disp[28];
                snprintf(disp, sizeof(disp), "%.26s/", e.name);
                tft.print(disp);

                tft.setTextColor(ST7793_ORANGE);
                tft.setCursor(ST7793_WIDTH - 34, y + 9);
                tft.print("[DIR]");
            } else {
                bool txt = isPreviewableTextFile(e.name);
                tft.drawRect(7, y + 6, 10, 12, txt ? ST7793_CYAN : ST7793_LIGHTGREY);
                tft.setTextColor(txt ? ST7793_WHITE : ST7793_LIGHTGREY);
                tft.setCursor(24, y + 9);

                char disp[25];
                if (strlen(e.name) > 22) {
                    snprintf(disp, sizeof(disp), "%.19s...", e.name);
                } else {
                    strncpy(disp, e.name, sizeof(disp) - 1);
                    disp[sizeof(disp) - 1] = '\0';
                }
                tft.print(disp);

                char sz[14];
                formatSize(e.size, sz, sizeof(sz));
                tft.setTextColor(ST7793_CYAN);
                tft.setCursor(ST7793_WIDTH - static_cast<int16_t>(strlen(sz)) * 6 - 6, y + 9);
                tft.print(sz);
            }
        }
    }

    // Barra pulsanti inferiore (4 pulsanti da 60px)
    tft.fillRect(0, ST7793_HEIGHT - FOOTER_H, ST7793_WIDTH, FOOTER_H, ST7793_BLACK);
    tft.drawFastHLine(0, ST7793_HEIGHT - FOOTER_H, ST7793_WIDTH, ST7793_CYAN);
    drawFooterButton(0,   60, "< PREC", ST7793_NAVY,      g_page > 0);
    drawFooterButton(60,  60, "SUCC >", ST7793_NAVY,      (g_page + 1) < totalPages);
    drawFooterButton(120, 60, "SU ..",  ST7793_PURPLE,    strcmp(g_cwd, "/") != 0);
    drawFooterButton(180, 60, "AGGIOR.", ST7793_DARKGREEN, true);
}

static void waitTouchRelease(uint32_t maxMs = 1500) {
    uint32_t t0 = millis();
    while (touch.isTouched() && (millis() - t0) < maxMs) {
        delay(20);
    }
}

// -----------------------------------------------------------------------------
// Anteprima rapida di file di testo sullo schermo
// -----------------------------------------------------------------------------
static void showTextFilePreview(const char *fullPath, const char *baseName) {
    File f = SD.open(fullPath);
    if (!f) return;

    tft.fillScreen(ST7793_BLACK);
    tft.fillRect(0, 0, ST7793_WIDTH, 32, ST7793_DARKCYAN);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(1);
    tft.setCursor(8, 12);
    char hdr[34];
    snprintf(hdr, sizeof(hdr), "File: %.27s", baseName);
    tft.print(hdr);

    // Legge i primi byte del file e li stampa a video (max ~38 righe x 38 colonne)
    tft.setTextColor(ST7793_WHITE);
    int16_t x = 6;
    int16_t y = 40;
    const int16_t maxY = ST7793_HEIGHT - FOOTER_H - 12;

    while (f.available() && y <= maxY) {
        int c = f.read();
        if (c == '\r') continue;
        if (c == '\n') {
            x = 6;
            y += 10;
            continue;
        }
        if (c == '\t') c = ' ';
        if (c < 32 || c > 126) c = '.';

        tft.setCursor(x, y);
        tft.print(static_cast<char>(c));
        x += 6;
        if (x > ST7793_WIDTH - 10) {
            x = 6;
            y += 10;
        }
    }
    f.close();

    drawFooterButton(0, ST7793_WIDTH, "TOCCA PER TORNARE ALLA LISTA", ST7793_NAVY, true);

    // Attendi rilascio e successivo tocco per chiudere l'anteprima
    waitTouchRelease();
    delay(120);
    while (!touch.isTouched()) delay(20);
    waitTouchRelease();
    delay(120);
}

// -----------------------------------------------------------------------------
// Setup & Loop
// -----------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== ST7793_ESP32 microSD File Browser ===");

    if (!tft.begin()) {
        Serial.printf("ERRORE pin display! Pin rifiutato: GPIO %d\n", tft.lastInvalidPin());
        while (true) delay(1000);
    }

    touch.begin();
    touch.setCalibration(myCal);
    const ST7793_Pins &lp = tft.pins();
    Serial.printf("Touch pin attivi -> YP(CS)=%d XM(RS)=%d YM(D1)=%d XP(D0)=%d\n",
                  lp.cs, lp.rs, lp.d[1], lp.d[0]);
    tft.setRotation(0); // Portrait 240x400

    tft.fillScreen(ST7793_BLACK);
    tft.setTextColor(ST7793_CYAN);
    tft.setTextSize(2);
    tft.setCursor(20, 180);
    tft.print("Lettura microSD...");

    if (mountSD()) {
        loadDirectory(g_cwd);
    }
    drawFileList();
}

void loop() {
    ST7793_TouchPoint pt = touch.getPoint();
    if (!pt.touched) {
        delay(15);
        return;
    }

    Serial.printf("TOUCH -> x=%3d y=%3d (rawX=%4d rawY=%4d z=%4d)\n",
                  pt.x, pt.y, pt.rawX, pt.rawY, pt.z);

    // Breve feedback visivo del punto toccato
    tft.fillCircle(pt.x, pt.y, 3, ST7793_MAGENTA);
    delay(40);

    // Se la SD non e' montata, tocca in basso per riprovare
    if (!g_sdMounted) {
        if (pt.y >= ST7793_HEIGHT - FOOTER_H) {
            strcpy(g_cwd, "/");
            if (mountSD()) {
                loadDirectory(g_cwd);
            }
            drawFileList();
        }
        waitTouchRelease();
        return;
    }

    // Barra inferiore
    if (pt.y >= ST7793_HEIGHT - FOOTER_H) {
        size_t totalPages = (g_entryCount == 0)
                                ? 1
                                : ((g_entryCount + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE);
        if (pt.x < 60) {
            if (g_page > 0) {
                --g_page;
                drawFileList();
            }
        } else if (pt.x < 120) {
            if (g_page + 1 < totalPages) {
                ++g_page;
                drawFileList();
            }
        } else if (pt.x < 180) {
            if (strcmp(g_cwd, "/") != 0) {
                goParentDir();
                loadDirectory(g_cwd);
                drawFileList();
            }
        } else {
            // AGGIORNA (rimonta SD in caso di cambio scheda a caldo)
            if (mountSD()) {
                loadDirectory(g_cwd);
            }
            drawFileList();
        }
        waitTouchRelease();
        return;
    }

    // Tocchi sulla lista file
    if (pt.y >= HEADER_H && pt.y < ST7793_HEIGHT - FOOTER_H) {
        int16_t row = (pt.y - HEADER_H) / ROW_H;
        size_t idx  = g_page * ROWS_PER_PAGE + static_cast<size_t>(row);
        if (idx < g_entryCount) {
            const FileEntry &e = g_entries[idx];
            char target[PATH_LEN];
            buildChildPath(target, sizeof(target), g_cwd, e.name);

            if (e.isDir) {
                strncpy(g_cwd, target, PATH_LEN - 1);
                g_cwd[PATH_LEN - 1] = '\0';
                loadDirectory(g_cwd);
                drawFileList();
            } else if (isPreviewableTextFile(e.name)) {
                showTextFilePreview(target, e.name);
                drawFileList();
            } else {
                Serial.printf("Selezionato file binario: %s (%lu B)\n", target, static_cast<unsigned long>(e.size));
                int16_t rowY = HEADER_H + row * ROW_H;
                tft.drawRect(1, rowY + 1, ST7793_WIDTH - 2, ROW_H - 2, ST7793_YELLOW);
            }
        }
        waitTouchRelease();
    }
}
