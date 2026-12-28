# ST7793_ESP32

<p align="center">
  <strong>High-Speed 8-bit Parallel Driver + Shared Resistive Touchscreen + microSD Support for Arduino UNO ST7793 (240×400) TFT Shields on ESP32 &amp; ESP32-S3</strong>
</p>

<p align="center">
  <img alt="Platform" src="https://img.shields.io/badge/Platform-ESP32%20%7C%20ESP32--S3-blue?style=flat-square" />
  <img alt="Framework" src="https://img.shields.io/badge/Framework-Arduino%20%7C%20PlatformIO-00979D?style=flat-square" />
  <img alt="ESP32 Core" src="https://img.shields.io/badge/Arduino--ESP32-Core%202.x%20%26%203.x-green?style=flat-square" />
  <img alt="Display" src="https://img.shields.io/badge/Display-ST7793%20%2F%20R61509V%20240x400-orange?style=flat-square" />
  <img alt="License" src="https://img.shields.io/badge/License-MIT-lightgrey?style=flat-square" />
</p>

<p align="center">
  <a href="#english">🇬🇧 English Documentation</a> &nbsp;•&nbsp; <a href="#italiano">🇮🇹 Documentazione in Italiano</a>
</p>

---

<a id="english"></a>
## 🇬🇧 English

### Why This Library?

Many makers own inexpensive **240×400 ST7793 / R61509V** 8-bit parallel TFT LCD shields designed for **Arduino UNO** (MCUFriend-style red/blue PCBs) with an integrated **4-wire resistive touchscreen** and **microSD slot**. Moving these shields to an **ESP32** or **ESP32-S3** is notoriously painful:
- Popular libraries like `TFT_eSPI` don't support ST7793 out of the box.
- Legacy `MCUFRIEND_kbv` breaks on **Arduino-ESP32 Core 3.x** and struggles with ESP32-S3 GPIO/PSRAM layouts.
- Resistive touch shares pins with the LCD parallel bus — reading touch without properly restoring bus states corrupts the screen.
- Classic ST7793 drivers suffer from a **32-pixel offset bug** (`432 − 400`) in 180°/270° rotations.

**`ST7793_ESP32`** solves all of these cleanly in one lightweight, modern library compatible with **`Adafruit_GFX`**.

### Key Features

- **Blazing-Fast 8-bit 8080 Parallel Bus:** Uses a 256-entry Look-Up Table (LUT) with direct atomic GPIO register writes (`REG_WRITE(GPIO_OUT_W1TS_REG / W1TC_REG)`), compatible with both **Arduino-ESP32 Core 2.x and 3.x**.
- **Native ESP32 & ESP32-S3 Support:** Auto-detects the target chip (`defaultPins()` selects conflict-free pinouts for both classic WROOM-32 and ESP32-S3 N8R8/N16R8 with Octal PSRAM).
- **Full `Adafruit_GFX` + `MCUFRIEND_kbv`-style API:** Accelerated `fillRect`, `drawFastHLine/VLine`, `drawRGBBitmap`, plus `setAddrWindow`, `pushColors`, `readID`, `readRegister`, `readPixel`, and `readGRAM`.
- **Pixel-Perfect 4-Way Rotation (`0..3`):** Uses Entry Mode (`0x0003`: `ID1/ID0/AM`) + GRAM window mapping while keeping `NL = 400` (`0x6200`) — **zero 32-line offset glitches**.
- **Full ST7793 Hardware Feature Set:** `vertScroll()`, `invertDisplay()`, `displayOn()`, `sleep()`, `setPanelMirror()`, `setBGR()`, and runtime-tunable `setWriteStrobeDelay()` for long jumper wires.
- **Shared-Pin Resistive Touch (`ST7793_Touch`):**
  - Median-of-N oversampling + capacitive pre-charge to eliminate ESP32 12-bit ADC noise and ghost touches.
  - **Automatic LCD bus restoration** after every touch sample (zero visual glitches).
  - Mapped to **ADC1** on both ESP32 and ESP32-S3 so touch keeps working **even with Wi-Fi enabled**.
  - Automatic coordinate rotation across all 4 screen orientations + interactive 4-corner calibration sketch.
- **Simultaneous microSD Slot Support:** Default pinouts keep hardware SPI (`FSPI` on S3, `VSPI` on ESP32) completely free for `SD.h`.

---

### ⚠️ 3.3V Logic & Power Safety Check (Read Before Wiring!)

ESP32 / ESP32-S3 GPIOs are **NOT 5V-tolerant** (3.6V max). Good news:
- The **ST7793 silicon is natively 3.3V**, and the **resistive touch glass is purely passive**.
- Most UNO shields include an onboard **`AMS1117-3.3`** LDO powered from the shield's **`5V`** pin that feeds the LCD and `74HC245` / `74LVC245` buffers at **3.3V** — making them **100% safe** to wire directly to an ESP32.

**Quick 30-second multimeter check before connecting your ESP32:**
1. Power the shield **alone** with `5V` + `GND` and verify that pin 20 (`VCC`) of the `74HC245` buffers and data pins measure **≤ 3.3V**.
2. Start by connecting **only `5V` and `GND`** (leave `3V3` disconnected so the shield's `AMS1117-3.3` and the ESP32's regulator don't fight each other). Only connect `3V3 → 3V3` if you verify the shield's `3V3` pin is isolated from the onboard LDO (some shield revisions power the microSD slot or backlight directly from `3V3`).

---

### Wiring Diagrams

#### Architecture Overview

```mermaid
flowchart LR
  subgraph MCU["ESP32 / ESP32-S3 DevKit"]
    PWR["5V / GND"]
    CTRL["LCD Control (5 pins)\nRS & CS on ADC1"]
    DATA["8-bit Parallel Bus\nD0..D7 (all GPIO < 32)"]
    SPI["Hardware SPI\nFSPI (S3) / VSPI (ESP32)"]
  end

  subgraph SHIELD["Arduino UNO ST7793 TFT Shield"]
    LDO["AMS1117-3.3\nLogic + Backlight"]
    LCD["ST7793 240x400\n8080 Parallel"]
    TOUCH["4-Wire Resistive Touch\n(Shared with RS, CS, D0, D1)"]
    SD["microSD Slot\n(D10..D13)"]
  end

  PWR --> LDO
  CTRL --> LCD
  CTRL <--> TOUCH
  DATA <--> LCD
  DATA <--> TOUCH
  SPI <--> SD
```

#### Option A: ESP32-S3 DevKitC (`defaultPinsS3()` — Auto-selected on S3)

> Safe for **N8R8 / N16R8 Octal PSRAM** boards: avoids Flash (`26–32`), Octal PSRAM (`33–37`), native USB (`19–20`), UART0 (`43–44`), and strapping pins (`0, 3, 45, 46`).

| Group | UNO Shield Pin | Shield Label | ESP32-S3 GPIO | Notes |
|---|---|---|---|---|
| **Power** | `5V` / `GND` | `5V` / `GND` | `5V` / `GND` | Powers onboard `AMS1117-3.3` + backlight |
| **Control** | `A0` | `LCD_RD` | **GPIO 1** | Optional (`3.3V` & `rd = -1` if readback unused) |
| **Control** | `A1` | `LCD_WR` | **GPIO 2** | 8080 Write Strobe (ADC1_CH1) |
| **Control** | `A2` | `LCD_RS` (CD) | **GPIO 4** | ADC1_CH3 · **Touch `XM`** (Wi-Fi safe) |
| **Control** | `A3` | `LCD_CS` | **GPIO 5** | ADC1_CH4 · **Touch `YP`** (Wi-Fi safe) |
| **Control** | `A4` | `LCD_RST` | **GPIO 6** | Optional (`RST/EN` & `rst = -1`) |
| **Data Bus** | `D8` | `LCD_D0` | **GPIO 7** | Bit 0 · **Touch `XP`** |
| **Data Bus** | `D9` | `LCD_D1` | **GPIO 8** | Bit 1 · **Touch `YM`** |
| **Data Bus** | `D2` | `LCD_D2` | **GPIO 9** | Bit 2 |
| **Data Bus** | `D3` | `LCD_D3` | **GPIO 15** | Bit 3 |
| **Data Bus** | `D4` | `LCD_D4` | **GPIO 16** | Bit 4 |
| **Data Bus** | `D5` | `LCD_D5` | **GPIO 17** | Bit 5 |
| **Data Bus** | `D6` | `LCD_D6` | **GPIO 18** | Bit 6 |
| **Data Bus** | `D7` | `LCD_D7` | **GPIO 21** | Bit 7 |
| **microSD** | `D10` | `SD_SS` (CS) | **GPIO 10** | FSPI CS0 |
| **microSD** | `D11` | `SD_DI` (MOSI) | **GPIO 11** | FSPI MOSI |
| **microSD** | `D12` | `SD_DO` (MISO) | **GPIO 13** | FSPI MISO *(note: D12 → GPIO 13!)* |
| **microSD** | `D13` | `SD_SCK` | **GPIO 12** | FSPI SCK *(note: D13 → GPIO 12!)* |

#### Option B: Classic ESP32 DevKit 30-pin / 38-pin (`defaultPinsESP32()`)

> Keeps UART0 (`1, 3`) and VSPI (`5, 18, 19, 23`) free; avoids Flash (`6–11`), input-only (`34–39`), and strapping pins (`0, 2, 12`).

| Group | UNO Shield Pin | Shield Label | ESP32 GPIO | Notes |
|---|---|---|---|---|
| **Power** | `5V` / `GND` | `5V` / `GND` | `VIN (5V)` / `GND` | Powers onboard `AMS1117-3.3` + backlight |
| **Control** | `A0` | `LCD_RD` | **GPIO 21** | Optional (`3.3V` & `rd = -1`) |
| **Control** | `A1` | `LCD_WR` | **GPIO 4** | 8080 Write Strobe |
| **Control** | `A2` | `LCD_RS` (CD) | **GPIO 33** | ADC1_CH5 · **Touch `XM`** (Wi-Fi safe) |
| **Control** | `A3` | `LCD_CS` | **GPIO 32** | ADC1_CH4 · **Touch `YP`** (Wi-Fi safe) |
| **Control** | `A4` | `LCD_RST` | **GPIO 15** | Optional (`EN` & `rst = -1`) |
| **Data Bus** | `D8` / `D9` | `LCD_D0` / `LCD_D1` | **GPIO 13** / **GPIO 14** | Bits 0–1 · **Touch `XP` / `YM`** |
| **Data Bus** | `D2` / `D3` / `D4` | `LCD_D2` / `D3` / `D4` | **GPIO 26** / **25** / **17** | Bits 2–4 (all GPIO < 32) |
| **Data Bus** | `D5` / `D6` / `D7` | `LCD_D5` / `D6` / `D7` | **GPIO 16** / **27** / **22** | Bits 5–7 (all GPIO < 32) |
| **microSD** | `D10` / `D11` / `D12` / `D13` | `CS` / `MOSI` / `MISO` / `SCK` | **GPIO 5** / **23** / **19** / **18** | Hardware VSPI |

---

### Installation

#### Arduino IDE
1. Install **Adafruit GFX Library** from the Library Manager.
2. Download the latest release `.zip` and import via **Sketch → Include Library → Add .ZIP Library...** (or clone this repo into `Arduino/libraries/ST7793_ESP32`).
3. Open an example from **File → Examples → ST7793_ESP32**.

#### PlatformIO
```ini
[env:esp32s3]
platform = espressif32
board = esp32-s3-devkitc-1
framework = arduino
monitor_speed = 115200
lib_deps =
    adafruit/Adafruit GFX Library
    https://github.com/<your-username>/ST7793_ESP32.git
```

### Quick Start

```cpp
#include <ST7793_ESP32.h>
#include <ST7793_Touch.h>

// Automatically picks defaultPinsS3() on ESP32-S3 or defaultPinsESP32() on ESP32
ST7793_ESP32 tft(ST7793_Pins::defaultPins());
ST7793_Touch touch(tft, ST7793_TouchPins::defaultPins(tft.pins()));

void setup() {
    Serial.begin(115200);
    if (!tft.begin()) {
        Serial.printf("Invalid pin: GPIO %d\n", tft.lastInvalidPin());
        while (true) delay(1000);
    }

    touch.begin();
    Serial.printf("Controller ID: 0x%04X\n", tft.readID()); // Expected: 0x7793

    tft.setRotation(1); // Landscape 400x240
    tft.fillScreen(ST7793_NAVY);
    tft.setTextColor(ST7793_WHITE);
    tft.setTextSize(3);
    tft.setCursor(20, 100);
    tft.println("Hello ST7793!");
}

void loop() {
    ST7793_TouchPoint p = touch.getPoint();
    if (p.touched) {
        tft.fillCircle(p.x, p.y, 4, ST7793_YELLOW);
    }
    delay(10);
}
```

### Included Examples

| Example | Description |
|---|---|
| `BasicTest` | Prints target/pins, reads controller ID (`0x7793`), benchmarks fill FPS, tests `readPixel()`, all 4 rotations, `invertDisplay()`, and hardware `vertScroll()`. |
| `TouchCalibration` | Guided 4-corner crosshair calibration that auto-detects axis inversion / `swapXY` and prints a ready-to-paste `ST7793_TouchCalibration` struct. |
| `TouchPaint` | Interactive drawing app with color palette, clear button, and live 0°/90°/180°/270° rotation toggle. |
| `SDFileBrowser` | Interactive touch file explorer for the shield's microSD slot with directory navigation, text file viewer, multi-speed SPI fallback, and raw `CMD0` hardware diagnostics. |

### Troubleshooting

- **Glitches / dropped pixels on long jumper wires:** Call `tft.setWriteStrobeDelay(14);` after `tft.begin()` (default is `8`).
- **Touch Y (or X) axis inverted:** Swap `yMin`/`yMax` (or `xMin`/`xMax`) in `ST7793_TouchCalibration` — or run `TouchCalibration.ino`.
- **Red & Blue swapped / inverted / mirrored image:** Use `tft.setBGR(false)`, `tft.invertDisplay(true)`, or `tft.setPanelMirror(flipX, flipY)`.
- **microSD won't mount:** Run `SDFileBrowser.ino` and check the `CMD0` diagnostic byte on Serial (`0xFF` = no response/missing 3.3V on SD slot, `0x00` = MISO low or D12/D13 swapped, `0x01` = wiring OK, reformat card to **FAT32**).

---

<a id="italiano"></a>
## 🇮🇹 Italiano

### Perché questa libreria?

Moltissimi maker hanno nel cassetto uno shield TFT **240×400 ST7793 / R61509V** parallelo a 8-bit formato **Arduino UNO** (con **touch screen resistivo a 4 fili** e **slot microSD**), ma portarlo su **ESP32** o **ESP32-S3** è spesso frustrante:
- Librerie diffuse come `TFT_eSPI` non supportano nativamente l'ST7793.
- `MCUFRIEND_kbv` ha problemi su **Arduino-ESP32 Core 3.x** e non gestisce in modo pulito i pin e la PSRAM dell'ESP32-S3.
- Il touch resistivo condivide 4 pin con il bus LCD: senza ripristinare correttamente lo stato del bus dopo ogni lettura, lo schermo si corrompe.
- Molti driver ST7793 soffrono del noto **bug di offset di 32 pixel** (`432 − 400`) nelle rotazioni a 180°/270°.

**`ST7793_ESP32`** risolve tutto in una libreria moderna, veloce e completamente compatibile con **`Adafruit_GFX`**.

### Caratteristiche principali

- **Bus parallelo 8-bit 8080 ad alta velocità:** Look-Up Table (LUT) a 256 voci con scrittura atomica diretta sui registri GPIO (`REG_WRITE(GPIO_OUT_W1TS_REG / W1TC_REG)`), compatibile sia con **Arduino-ESP32 Core 2.x** sia con **Core 3.x**.
- **Supporto nativo ESP32 ed ESP32-S3:** rileva automaticamente il target (`defaultPins()` sceglie la mappatura senza conflitti sia per WROOM-32 sia per ESP32-S3 N8R8/N16R8 con Octal PSRAM).
- **Compatibile `Adafruit_GFX` + API `MCUFRIEND_kbv`:** `fillRect`, `drawFastHLine/VLine` e `drawRGBBitmap` accelerate, più `setAddrWindow`, `pushColors`, `readID`, `readRegister`, `readPixel` e `readGRAM`.
- **4 rotazioni hardware senza offset (`0..3`):** gestite tramite registro `0x0003` (`ID1/ID0/AM`) + finestra GRAM mantenendo `NL = 400` (`0x6200`) — **zero righe di scarto**.
- **Tutte le funzioni hardware ST7793:** `vertScroll()`, `invertDisplay()`, `displayOn()`, `sleep()`, `setPanelMirror()`, `setBGR()` e ritardo strobe regolabile (`setWriteStrobeDelay()`) per cavi jumper lunghi.
- **Touch screen resistivo condiviso (`ST7793_Touch`):**
  - Campionamento mediano + pre-carica capacitiva anti-rumore e anti-falsi tocchi sull'ADC 12-bit dell'ESP32.
  - **Ripristino automatico del bus display** dopo ogni lettura touch (zero glitch grafici).
  - Mappato su **ADC1** sia su ESP32 sia su ESP32-S3 → **funziona anche con Wi-Fi acceso**.
  - Mappatura automatica su tutte e 4 le rotazioni + sketch di calibrazione guidata ai 4 angoli.
- **Slot microSD utilizzabile in contemporanea:** le mappature di default lasciano completamente libero il bus SPI hardware (`FSPI` su S3, `VSPI` su ESP32) per `SD.h`.

---

### ⚠️ Compatibilità livelli logici 3.3V e alimentazione (leggi prima di collegare!)

I GPIO di ESP32 / ESP32-S3 **NON sono 5V-tolerant** (massimo 3.6V). Buone notizie:
- Il controller **ST7793 lavora nativamente a 3.3V** e il **touch resistivo è puramente passivo**.
- Quasi tutti gli shield UNO montano un regolatore **`AMS1117-3.3`** sul retro alimentato dal pin **`5V`** che alimenta logica display e buffer `74HC245` / `74LVC245` a **3.3V**, rendendo sicuro il collegamento diretto all'ESP32.

**Controllo rapido col multimetro (30 secondi prima di collegare l'ESP32):**
1. Alimenta lo shield **da solo** con `5V` e `GND` e verifica che il pin 20 (`VCC`) dei buffer `74HC245` e i pin dati misurino **≤ 3.3V**.
2. Inizia collegando **solo `5V` e `GND`** (lascia scollegato `3V3` per non mettere in conflitto i due regolatori 3.3V). Collega `3V3 → 3V3` solo se verifichi che il pin `3V3` dello shield è isolato dall'LDO di bordo (su alcuni lotti alimenta lo slot microSD o la retroilluminazione).

---

### Schemi di collegamento

#### Opzione A: ESP32-S3 DevKitC (`defaultPinsS3()` — selezionata in automatico su S3)

> Sicura anche per moduli **N8R8 / N16R8 con Octal PSRAM**: evita Flash (`26–32`), Octal PSRAM (`33–37`), USB nativo (`19–20`), UART0 (`43–44`) e pin di strapping (`0, 3, 45, 46`).

| Gruppo | Pin Shield UNO | Etichetta Shield | GPIO ESP32-S3 | Note |
|---|---|---|---|---|
| **Power** | `5V` / `GND` | `5V` / `GND` | `5V` / `GND` | Alimenta `AMS1117-3.3` di bordo + backlight |
| **Controllo** | `A0` | `LCD_RD` | **GPIO 1** | Opzionale (`3.3V` e `rd = -1` se non usi letture) |
| **Controllo** | `A1` | `LCD_WR` | **GPIO 2** | Write Strobe 8080 (ADC1_CH1) |
| **Controllo** | `A2` | `LCD_RS` (CD) | **GPIO 4** | ADC1_CH3 · **Touch `XM`** (Wi-Fi safe) |
| **Controllo** | `A3` | `LCD_CS` | **GPIO 5** | ADC1_CH4 · **Touch `YP`** (Wi-Fi safe) |
| **Controllo** | `A4` | `LCD_RST` | **GPIO 6** | Opzionale (`RST/EN` e `rst = -1`) |
| **Bus Dati** | `D8` | `LCD_D0` | **GPIO 7** | Bit 0 · **Touch `XP`** |
| **Bus Dati** | `D9` | `LCD_D1` | **GPIO 8** | Bit 1 · **Touch `YM`** |
| **Bus Dati** | `D2` | `LCD_D2` | **GPIO 9** | Bit 2 |
| **Bus Dati** | `D3` | `LCD_D3` | **GPIO 15** | Bit 3 |
| **Bus Dati** | `D4` | `LCD_D4` | **GPIO 16** | Bit 4 |
| **Bus Dati** | `D5` | `LCD_D5` | **GPIO 17** | Bit 5 |
| **Bus Dati** | `D6` | `LCD_D6` | **GPIO 18** | Bit 6 |
| **Bus Dati** | `D7` | `LCD_D7` | **GPIO 21** | Bit 7 |
| **microSD** | `D10` | `SD_SS` (CS) | **GPIO 10** | FSPI CS0 |
| **microSD** | `D11` | `SD_DI` (MOSI) | **GPIO 11** | FSPI MOSI |
| **microSD** | `D12` | `SD_DO` (MISO) | **GPIO 13** | FSPI MISO *(attenzione: D12 → GPIO 13!)* |
| **microSD** | `D13` | `SD_SCK` | **GPIO 12** | FSPI SCK *(attenzione: D13 → GPIO 12!)* |

#### Opzione B: ESP32 classico DevKit 30-pin / 38-pin (`defaultPinsESP32()`)

> Lascia liberi UART0 (`1, 3`) e VSPI (`5, 18, 19, 23`); evita Flash (`6–11`), pin solo-ingresso (`34–39`) e strapping (`0, 2, 12`).

| Gruppo | Pin Shield UNO | Etichetta Shield | GPIO ESP32 | Note |
|---|---|---|---|---|
| **Power** | `5V` / `GND` | `5V` / `GND` | `VIN (5V)` / `GND` | Alimenta `AMS1117-3.3` di bordo + backlight |
| **Controllo** | `A0` | `LCD_RD` | **GPIO 21** | Opzionale (`3.3V` e `rd = -1`) |
| **Controllo** | `A1` | `LCD_WR` | **GPIO 4** | Write Strobe 8080 |
| **Controllo** | `A2` | `LCD_RS` (CD) | **GPIO 33** | ADC1_CH5 · **Touch `XM`** (Wi-Fi safe) |
| **Controllo** | `A3` | `LCD_CS` | **GPIO 32** | ADC1_CH4 · **Touch `YP`** (Wi-Fi safe) |
| **Controllo** | `A4` | `LCD_RST` | **GPIO 15** | Opzionale (`EN` e `rst = -1`) |
| **Bus Dati** | `D8` / `D9` | `LCD_D0` / `LCD_D1` | **GPIO 13** / **GPIO 14** | Bit 0–1 · **Touch `XP` / `YM`** |
| **Bus Dati** | `D2` / `D3` / `D4` | `LCD_D2` / `D3` / `D4` | **GPIO 26** / **25** / **17** | Bit 2–4 (tutti GPIO < 32) |
| **Bus Dati** | `D5` / `D6` / `D7` | `LCD_D5` / `D6` / `D7` | **GPIO 16** / **27** / **22** | Bit 5–7 (tutti GPIO < 32) |
| **microSD** | `D10` / `D11` / `D12` / `D13` | `CS` / `MOSI` / `MISO` / `SCK` | **GPIO 5** / **23** / **19** / **18** | VSPI hardware |

---

### Installazione

1. Installa **Adafruit GFX Library** dal Gestore Librerie di Arduino IDE.
2. Scarica il file `.zip` e importalo da **Sketch → #include libreria → Aggiungi libreria da file .ZIP...** (oppure clona il repository in `Arduino/libraries/ST7793_ESP32`).
3. Apri gli esempi pronti in **File → Esempi → ST7793_ESP32**:
   - **`BasicTest`** — lettura ID (`0x7793`), benchmark FPS, `readPixel()`, 4 rotazioni, inversione e scroll hardware.
   - **`TouchCalibration`** — calibrazione guidata ai 4 angoli con stampa su Serial dei valori pronti da incollare.
   - **`TouchPaint`** — app interattiva di disegno con tavolozza colori, pulizia e rotazione live.
   - **`SDFileBrowser`** — esplora risorse touch per microSD con navigazione cartelle, anteprima file di testo e diagnostica SPI `CMD0`.

### Risoluzione problemi comuni

- **Pixel corrotti su cavi jumper lunghi:** aumenta il ritardo `WR` con `tft.setWriteStrobeDelay(14);` subito dopo `tft.begin()` (default `8`).
- **Asse Y (o X) del touch invertito:** scambia `yMin` e `yMax` (o `xMin` e `xMax`) nella struct `ST7793_TouchCalibration`, oppure esegui `TouchCalibration.ino`.
- **Colori scambiati / invertiti / schermo specchiato:** usa `tft.setBGR(false)`, `tft.invertDisplay(true)` o `tft.setPanelMirror(flipX, flipY)`.
- **La microSD non viene rilevata:** lancia `SDFileBrowser.ino` e leggi il byte `CMD0` su Serial Monitor (`0xFF` = nessuna risposta / controlla 3.3V sullo slot, `0x00` = MISO basso o `D12/D13` invertiti, `0x01` = cablaggio OK ma serve formattazione **FAT32**).

---

## License

Released under the **MIT License** — see [LICENSE](LICENSE) for details.
