#pragma once

#include <Arduino.h>
#include <Adafruit_GFX.h>

#if defined(ESP32)
  #include <sdkconfig.h>
  #include <soc/soc.h>
  #include <soc/gpio_reg.h>
#else
  #error "ST7793_ESP32 requires an ESP32 target."
#endif

// Native panel dimensions (Portrait)
static constexpr int16_t ST7793_WIDTH  = 240;
static constexpr int16_t ST7793_HEIGHT = 400;

// Common RGB565 colors
static constexpr uint16_t ST7793_BLACK      = 0x0000;
static constexpr uint16_t ST7793_NAVY       = 0x000F;
static constexpr uint16_t ST7793_DARKGREEN  = 0x03E0;
static constexpr uint16_t ST7793_DARKCYAN   = 0x03EF;
static constexpr uint16_t ST7793_MAROON     = 0x7800;
static constexpr uint16_t ST7793_PURPLE     = 0x780F;
static constexpr uint16_t ST7793_OLIVE      = 0x7BE0;
static constexpr uint16_t ST7793_LIGHTGREY  = 0xC618;
static constexpr uint16_t ST7793_DARKGREY   = 0x7BEF;
static constexpr uint16_t ST7793_BLUE       = 0x001F;
static constexpr uint16_t ST7793_GREEN      = 0x07E0;
static constexpr uint16_t ST7793_CYAN       = 0x07FF;
static constexpr uint16_t ST7793_RED        = 0xF800;
static constexpr uint16_t ST7793_MAGENTA    = 0xF81F;
static constexpr uint16_t ST7793_YELLOW     = 0xFFE0;
static constexpr uint16_t ST7793_WHITE      = 0xFFFF;
static constexpr uint16_t ST7793_ORANGE     = 0xFD20;
static constexpr uint16_t ST7793_GREENYELLOW= 0xAFE5;
static constexpr uint16_t ST7793_PINK       = 0xF81F;

/**
 * Pin configuration for an 8-bit parallel 8080 ST7793 Arduino UNO TFT shield
 * wired to a classic ESP32 DevKit (WROOM-32).
 *
 * Notes:
 * - Never use input-only GPIOs (34..39) or SPI flash GPIOs (6..11).
 * - Keeping D0..D7 on GPIOs 0..31 enables single-register LUT writes (fastest).
 * - rd and rst can be set to -1 if physically tied to 3.3V / EN.
 * - Putting LCD_RS (A2) and LCD_CS (A3) on GPIOs 33 and 32 keeps shared
 *   resistive touchscreen analog channels on ADC1 (compatible with Wi-Fi!).
 */
struct ST7793_Pins {
    int8_t rd;      // Shield LCD_RD  (UNO A0), or -1 if tied to 3.3V
    int8_t wr;      // Shield LCD_WR  (UNO A1)
    int8_t rs;      // Shield LCD_RS/CD (UNO A2)
    int8_t cs;      // Shield LCD_CS  (UNO A3)
    int8_t rst;     // Shield LCD_RST (UNO A4), or -1 if tied to EN
    int8_t d[8];    // Shield LCD_D0..LCD_D7 (UNO D8, D9, D2, D3, D4, D5, D6, D7)

    /**
     * Conflict-free default mapping for classic ESP32 DevKit (30-pin / 38-pin):
     * - Keeps UART0 (GPIO 1, 3) free for Serial Monitor
     * - Keeps VSPI (GPIO 5, 18, 19, 23) free for shield microSD slot
     * - Avoids strapping pitfalls (GPIO 0, 2, 12) and input-only pins (34..39)
     * - Places LCD_RS (33) and LCD_CS (32) on bidirectional ADC1 pins for touch
     * - Places all 8 data lines D0..D7 in GPIO 0..31 for 1-register LUT writes
     */
    static ST7793_Pins defaultPinsESP32() {
        return ST7793_Pins{
            /* rd  */ 21,
            /* wr  */ 4,
            /* rs  */ 33,
            /* cs  */ 32,
            /* rst */ 15,
            /* d0..d7 */ { 13, 14, 26, 25, 17, 16, 27, 22 }
        };
    }

    /**
     * Conflict-free default mapping for ESP32-S3 DevKitC (WROOM-1, incl. N8R8/N16R8):
     * - Keeps native USB (GPIO 19, 20) and UART0 (43, 44) free
     * - Keeps FSPI (GPIO 10, 11, 12, 13) free for shield microSD slot
     * - Avoids Flash (26..32), Octal PSRAM (33..37), and strapping (0, 3, 45, 46)
     * - Places LCD_RS (4) and LCD_CS (5) on ADC1 pins (Wi-Fi safe touch!)
     * - Places all 8 data lines D0..D7 in GPIO 0..21 for 1-register LUT writes
     */
    static ST7793_Pins defaultPinsS3() {
        return ST7793_Pins{
            /* rd  */ 1,
            /* wr  */ 2,
            /* rs  */ 4,
            /* cs  */ 5,
            /* rst */ 6,
            /* d0..d7 */ { 7, 8, 9, 15, 16, 17, 18, 21 }
        };
    }

    /** Auto-selects defaultPinsS3() on ESP32-S3 and defaultPinsESP32() on classic ESP32. */
    static ST7793_Pins defaultPins() {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
        return defaultPinsS3();
#else
        return defaultPinsESP32();
#endif
    }
};

class ST7793_ESP32 : public Adafruit_GFX {
public:
    explicit ST7793_ESP32(const ST7793_Pins &pins = ST7793_Pins::defaultPins());

    /**
     * Initialize GPIOs, precompute fast parallel LUT, reset and configure ST7793.
     * Returns false if any configured pin is invalid (e.g. GPIO 34..39 or 6..11).
     */
    bool begin();

    /** Perform hardware reset (if rst >= 0) or software reset sequence. */
    void reset();

    /**
     * Restore all display GPIO directions and idle states (CS/RS/WR/RD HIGH, D0..D7 OUTPUT).
     * Called automatically by ST7793_Touch after reading shared pins.
     */
    void restoreBus();

    /** Return current pin configuration. */
    const ST7793_Pins &pins() const { return _pins; }

    /** If begin() returned false, returns the first invalid pin number (-2 if none). */
    int8_t lastInvalidPin() const { return _lastInvalidPin; }

    /** Returns compiled target name ("ESP32-S3" or "ESP32"). */
    static const char *targetName() {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
        return "ESP32-S3";
#else
        return "ESP32";
#endif
    }

    /**
     * Read controller device code from register 0x0000.
     * Expected: 0x7793 (ST7793) or 0xB509 (compatible R61509V).
     * Requires pin rd >= 0 (returns 0x0000 otherwise).
     */
    uint16_t readID();

    /** Read a 16-bit register (requires rd >= 0). */
    uint16_t readRegister(uint16_t reg);

    /** Write a 16-bit value to a 16-bit ST7793 register. */
    void writeRegister(uint16_t reg, uint16_t val);

    /**
     * Tune WR strobe delay (number of NOP loops while WR is LOW).
     * Default is 8 (~50-60 ns LOW pulse at 240 MHz, safe for jumper wires).
     * Increase (e.g. 12..16) if using very long jumper wires and seeing glitches;
     * decrease (e.g. 4..6) for maximum speed on short wiring / PCB.
     */
    void setWriteStrobeDelay(uint8_t nops) { _wrDelayNops = nops; }
    uint8_t getWriteStrobeDelay() const { return _wrDelayNops; }

    // -------------------------------------------------------------------------
    // Adafruit_GFX Overrides & Accelerated Drawing Primitives
    // -------------------------------------------------------------------------
    void startWrite(void) override;
    void endWrite(void) override;
    void writePixel(int16_t x, int16_t y, uint16_t color) override;
    void writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override;
    void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override;
    void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override;

    void drawPixel(int16_t x, int16_t y, uint16_t color) override;
    void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override;
    void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override;
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override;
    void fillScreen(uint16_t color) override;

    void setRotation(uint8_t r) override;
    void invertDisplay(bool i) override;

    /** Fast RGB565 bitmap drawing using a single address window + streaming writes. */
    using Adafruit_GFX::drawRGBBitmap;
    void drawRGBBitmap(int16_t x, int16_t y, const uint16_t *bitmap, int16_t w, int16_t h);
    void drawRGBBitmap(int16_t x, int16_t y, uint16_t *bitmap, int16_t w, int16_t h);

    // -------------------------------------------------------------------------
    // MCUFRIEND_kbv-style Window, Streaming & GRAM Readback API
    // -------------------------------------------------------------------------
    void setAddrWindow(int16_t x0, int16_t y0, int16_t x1, int16_t y1);
    void pushColor(uint16_t color);
    void pushColors(const uint16_t *data, uint32_t len, bool first = true);

    /** Read a single RGB565 pixel from GRAM (requires rd >= 0). */
    uint16_t readPixel(int16_t x, int16_t y);

    /** Read a rectangular region of RGB565 pixels from GRAM (requires rd >= 0). */
    int32_t readGRAM(int16_t x, int16_t y, uint16_t *buf, int16_t w, int16_t h);

    // -------------------------------------------------------------------------
    // ST7793 Hardware Features: Vertical Scroll, Display Power, Panel Options
    // -------------------------------------------------------------------------
    /**
     * Hardware vertical scroll across the full 400-line base image (registers 0x0401 / 0x0404).
     * vsp is wrapped modulo 400 (can be positive or negative).
     */
    void vertScroll(int16_t vsp);

    /** Enable or disable vertical scrolling (VLE bit in register 0x0401). */
    void setScrollEnabled(bool enable);

    /** Turn panel output ON or OFF without losing GRAM contents. */
    void displayOn(bool on);

    /** Enter or exit ST7793 low-power sleep mode. */
    void sleep(bool enter);

    /**
     * Adjust physical panel mirror (SS in 0x0001, GS in 0x0400) if a shield batch
     * has flipped glass orientation. Default: flipX = false (SS=1), flipY = false (GS=0).
     */
    void setPanelMirror(bool flipX, bool flipY);

    /** Configure RGB/BGR subpixel order in Entry Mode (0x0003). Default: true (BGR). */
    void setBGR(bool bgr);

    /** Convert 8-bit R, G, B to 16-bit RGB565. */
    static inline uint16_t color565(uint8_t r, uint8_t g, uint8_t b) {
        return ((uint16_t)(r & 0xF8) << 8) |
               ((uint16_t)(g & 0xFC) << 3) |
               ((uint16_t)(b >> 3));
    }

private:
    ST7793_Pins _pins;
    bool        _initialized    = false;
    bool        _dataAllLow     = true;
    uint8_t     _wrDelayNops    = 8;
    int8_t      _lastInvalidPin = -2;

    // Precomputed register masks
    uint32_t _dataMaskLo = 0;
    uint32_t _dataMaskHi = 0;
    uint32_t _lutLo[256] = {};
    uint32_t _lutHi[256] = {};

    // Control pin masks & bank flags (true => GPIO 32..39 via OUT1)
    uint32_t _csMask = 0, _rsMask = 0, _wrMask = 0, _rdMask = 0;
    bool     _csHi   = false, _rsHi = false, _wrHi = false, _rdHi = false;

    // Cached ST7793 register state
    bool     _bgr      = true;
    bool     _baseRev  = true;   // ST7793 normal image uses REV=1 in 0x0401
    bool     _inverted = false;
    bool     _vle      = false;  // Vertical scroll enable in 0x0401
    bool     _flipX    = false;
    bool     _flipY    = false;
    bool     _sleeping = false;

    static bool isValidOutputPin(int8_t pin);
    void buildLookupTables();
    void setBusOutput();
    void setBusInput();
    void runInitSequence();
    void updateReg0401();

    // Fast inline control pin helpers (works on ESP32 Arduino Core 2.x & 3.x)
    static inline void pinSet(uint32_t mask, bool highBank) __attribute__((always_inline)) {
        if (highBank) REG_WRITE(GPIO_OUT1_W1TS_REG, mask);
        else          REG_WRITE(GPIO_OUT_W1TS_REG, mask);
    }
    static inline void pinClr(uint32_t mask, bool highBank) __attribute__((always_inline)) {
        if (highBank) REG_WRITE(GPIO_OUT1_W1TC_REG, mask);
        else          REG_WRITE(GPIO_OUT_W1TC_REG, mask);
    }

    inline void csActive()  __attribute__((always_inline)) { pinClr(_csMask, _csHi); }
    inline void csIdle()    __attribute__((always_inline)) { pinSet(_csMask, _csHi); }
    inline void rsCommand() __attribute__((always_inline)) { pinClr(_rsMask, _rsHi); }
    inline void rsData()    __attribute__((always_inline)) { pinSet(_rsMask, _rsHi); }
    inline void wrActive()  __attribute__((always_inline)) { pinClr(_wrMask, _wrHi); }
    inline void wrIdle()    __attribute__((always_inline)) { pinSet(_wrMask, _wrHi); }
    inline void rdActive()  __attribute__((always_inline)) { if (_pins.rd >= 0) pinClr(_rdMask, _rdHi); }
    inline void rdIdle()    __attribute__((always_inline)) { if (_pins.rd >= 0) pinSet(_rdMask, _rdHi); }

    inline void wrWaitLow() const __attribute__((always_inline)) {
        for (volatile uint8_t i = 0; i < _wrDelayNops; ++i) {
            __asm__ __volatile__("nop");
        }
    }
    inline void wrWaitHigh() const __attribute__((always_inline)) {
        uint8_t n = _wrDelayNops >> 1;
        for (volatile uint8_t i = 0; i < n; ++i) {
            __asm__ __volatile__("nop");
        }
    }

    inline void write8(uint8_t v) __attribute__((always_inline)) {
        if (_dataAllLow) {
            if (!_wrHi) {
                REG_WRITE(GPIO_OUT_W1TC_REG, _dataMaskLo | _wrMask);
                REG_WRITE(GPIO_OUT_W1TS_REG, _lutLo[v]);
                wrWaitLow();
                REG_WRITE(GPIO_OUT_W1TS_REG, _wrMask);
                wrWaitHigh();
            } else {
                REG_WRITE(GPIO_OUT1_W1TC_REG, _wrMask);
                REG_WRITE(GPIO_OUT_W1TC_REG, _dataMaskLo);
                REG_WRITE(GPIO_OUT_W1TS_REG, _lutLo[v]);
                wrWaitLow();
                REG_WRITE(GPIO_OUT1_W1TS_REG, _wrMask);
                wrWaitHigh();
            }
        } else {
            wrActive();
            if (_dataMaskLo) {
                REG_WRITE(GPIO_OUT_W1TC_REG, _dataMaskLo);
                REG_WRITE(GPIO_OUT_W1TS_REG, _lutLo[v]);
            }
            if (_dataMaskHi) {
                REG_WRITE(GPIO_OUT1_W1TC_REG, _dataMaskHi);
                REG_WRITE(GPIO_OUT1_W1TS_REG, _lutHi[v]);
            }
            wrWaitLow();
            wrIdle();
            wrWaitHigh();
        }
    }

    inline void write16(uint16_t v) __attribute__((always_inline)) {
        write8(static_cast<uint8_t>(v >> 8));
        write8(static_cast<uint8_t>(v & 0xFF));
    }

    inline void writeCmd16(uint16_t cmd) __attribute__((always_inline)) {
        rsCommand();
        write16(cmd);
        rsData();
    }

    inline void writeRegLocked(uint16_t reg, uint16_t val) __attribute__((always_inline)) {
        rsCommand();
        write16(reg);
        rsData();
        write16(val);
    }

    uint8_t  read8();
    uint16_t read16();

    void setAddrWindowLocked(int16_t x0, int16_t y0, int16_t x1, int16_t y1, bool startGramWrite);
    void fillColorLocked(uint16_t color, uint32_t count);
};
