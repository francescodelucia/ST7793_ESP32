#include "ST7793_ESP32.h"

namespace {
constexpr uint16_t REG_DELAY_MARKER = 0xFFFF;

// Proven ST7793 / R61509V 240x400 initialization register sequence
static const uint16_t ST7793_INIT_TABLE[] PROGMEM = {
    0x0000, 0x0000,
    0x0000, 0x0000,
    0x0000, 0x0000,
    0x0000, 0x0000,
    REG_DELAY_MARKER, 15,

    0x0400, 0x6200, // Base Image NL = 0x31 -> (49 + 1) * 8 = 400 gate lines, GS = 0
    0x0008, 0x0808, // Display Control 2: Front/Back Porch

    // Gamma Control
    0x0300, 0x0C00,
    0x0301, 0x5A0B,
    0x0302, 0x0906,
    0x0303, 0x1017,
    0x0304, 0x2300,
    0x0305, 0x1700,
    0x0306, 0x6309,
    0x0307, 0x0C09,
    0x0308, 0x100C,
    0x0309, 0x2232,

    // Panel Interface Control (~69.5 Hz)
    0x0010, 0x0016,
    0x0011, 0x0101,
    0x0012, 0x0000,
    0x0013, 0x0001,

    // Power Control sequence
    0x0100, 0x0330, // Power Control 1 (BT, AP)
    0x0101, 0x0237, // Power Control 2 (DC0, DC1, VC)
    0x0103, 0x0D00, // Power Control 4 (VDV)
    0x0280, 0x6100, // NVM Read / VCOMH
    0x0102, 0xC1B0, // Power Control 3 (VRH, VCMR, PSON, PON)
    REG_DELAY_MARKER, 50,

    // Driver Output, Driving Wave & Entry Mode
    0x0001, 0x0100, // SS = 1
    0x0002, 0x0100, // Line inversion
    0x0003, 0x1030, // BGR = 1, ID1 = 1, ID0 = 1, AM = 0 (Portrait)
    0x0009, 0x0001, // Display Control 3
    0x000C, 0x0000, // External Display Interface 1 (internal clock, 16-bit)
    0x0090, 0x8000, // Frame Marker Position
    0x000F, 0x0000, // External Display Interface 2

    // Full 240x400 Window
    0x0210, 0x0000, // HSA = 0
    0x0211, 0x00EF, // HEA = 239
    0x0212, 0x0000, // VSA = 0
    0x0213, 0x018F, // VEA = 399

    // Partial Display Defaults
    0x0500, 0x0000,
    0x0501, 0x0000,
    0x0502, 0x005F,

    // Base Image Control & Vertical Scroll
    0x0401, 0x0001, // REV = 1 (normal polarity), VLE = 0
    0x0404, 0x0000, // Scroll pointer = 0
    REG_DELAY_MARKER, 50,

    // Display ON
    0x0007, 0x0100, // BASEE = 1
    REG_DELAY_MARKER, 50,

    // Initial GRAM cursor (0, 0)
    0x0200, 0x0000,
    0x0201, 0x0000
};
} // namespace

ST7793_ESP32::ST7793_ESP32(const ST7793_Pins &pins)
    : Adafruit_GFX(ST7793_WIDTH, ST7793_HEIGHT), _pins(pins) {}

bool ST7793_ESP32::isValidOutputPin(int8_t pin) {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    if (pin < 0 || pin > 48) return false;
    if (pin >= 26 && pin <= 32) return false;    // Internal SPI flash pins on ESP32-S3
    if (pin >= 22 && pin <= 25) return false;    // Unbonded GPIOs on ESP32-S3
    return true;
#else
    if (pin < 0 || pin > 33) return false;       // GPIO 34..39 are input-only on classic ESP32
    if (pin >= 6 && pin <= 11) return false;     // Internal SPI flash pins
    if (pin == 20 || pin == 24 || pin == 28 || pin == 29 || pin == 30 || pin == 31) {
        return false;                            // Unbonded / reserved GPIOs on WROOM-32
    }
    return true;
#endif
}

void ST7793_ESP32::buildLookupTables() {
    auto calcMask = [](int8_t pin, uint32_t &mask, bool &hiBank) {
        if (pin < 0) {
            mask = 0;
            hiBank = false;
        } else if (pin < 32) {
            mask = (1UL << pin);
            hiBank = false;
        } else {
            mask = (1UL << (pin - 32));
            hiBank = true;
        }
    };

    calcMask(_pins.cs, _csMask, _csHi);
    calcMask(_pins.rs, _rsMask, _rsHi);
    calcMask(_pins.wr, _wrMask, _wrHi);
    calcMask(_pins.rd, _rdMask, _rdHi);

    _dataMaskLo = 0;
    _dataMaskHi = 0;
    _dataAllLow = true;

    for (uint8_t bit = 0; bit < 8; ++bit) {
        int8_t p = _pins.d[bit];
        if (p < 32) {
            _dataMaskLo |= (1UL << p);
        } else {
            _dataMaskHi |= (1UL << (p - 32));
            _dataAllLow = false;
        }
    }

    for (uint16_t val = 0; val < 256; ++val) {
        uint32_t mLo = 0;
        uint32_t mHi = 0;
        for (uint8_t bit = 0; bit < 8; ++bit) {
            if (val & (1U << bit)) {
                int8_t p = _pins.d[bit];
                if (p < 32) mLo |= (1UL << p);
                else        mHi |= (1UL << (p - 32));
            }
        }
        _lutLo[val] = mLo;
        _lutHi[val] = mHi;
    }
}

void ST7793_ESP32::setBusOutput() {
    for (uint8_t i = 0; i < 8; ++i) {
        pinMode(_pins.d[i], OUTPUT);
    }
}

void ST7793_ESP32::setBusInput() {
    for (uint8_t i = 0; i < 8; ++i) {
        pinMode(_pins.d[i], INPUT);
    }
}

void ST7793_ESP32::restoreBus() {
    pinMode(_pins.cs, OUTPUT);
    pinMode(_pins.rs, OUTPUT);
    pinMode(_pins.wr, OUTPUT);
    if (_pins.rd >= 0)  pinMode(_pins.rd, OUTPUT);
    if (_pins.rst >= 0) pinMode(_pins.rst, OUTPUT);

    csIdle();
    rsData();
    wrIdle();
    rdIdle();
    if (_pins.rst >= 0) digitalWrite(_pins.rst, HIGH);

    setBusOutput();
}

bool ST7793_ESP32::begin() {
    _lastInvalidPin = -2;

    // Validate required control pins and 8-bit data bus
    if (!isValidOutputPin(_pins.wr)) { _lastInvalidPin = _pins.wr; return false; }
    if (!isValidOutputPin(_pins.rs)) { _lastInvalidPin = _pins.rs; return false; }
    if (!isValidOutputPin(_pins.cs)) { _lastInvalidPin = _pins.cs; return false; }
    if (_pins.rd >= 0 && !isValidOutputPin(_pins.rd))   { _lastInvalidPin = _pins.rd;  return false; }
    if (_pins.rst >= 0 && !isValidOutputPin(_pins.rst)) { _lastInvalidPin = _pins.rst; return false; }
    for (uint8_t i = 0; i < 8; ++i) {
        if (!isValidOutputPin(_pins.d[i])) {
            _lastInvalidPin = _pins.d[i];
            return false;
        }
    }

    buildLookupTables();
    restoreBus();
    reset();
    runInitSequence();

    _initialized = true;
    _bgr         = true;
    _baseRev     = true;
    _inverted    = false;
    _vle         = false;
    _flipX       = false;
    _flipY       = false;
    _sleeping    = false;

    setRotation(0);
    return true;
}

void ST7793_ESP32::reset() {
    csIdle();
    rsData();
    wrIdle();
    rdIdle();

    if (_pins.rst >= 0) {
        digitalWrite(_pins.rst, HIGH);
        delay(10);
        digitalWrite(_pins.rst, LOW);
        delay(20);
        digitalWrite(_pins.rst, HIGH);
        delay(120);
    } else {
        delay(50);
    }

    // Bus synchronization: clock 4 NOP commands (0x0000) to ensure 8-bit hi/lo alignment
    csActive();
    rsCommand();
    for (uint8_t i = 0; i < 4; ++i) {
        write8(0x00);
        write8(0x00);
    }
    rsData();
    csIdle();
    delay(10);
}

void ST7793_ESP32::runInitSequence() {
    const size_t pairs = sizeof(ST7793_INIT_TABLE) / (2 * sizeof(uint16_t));
    csActive();
    for (size_t i = 0; i < pairs; ++i) {
        uint16_t reg = pgm_read_word(&ST7793_INIT_TABLE[i * 2]);
        uint16_t val = pgm_read_word(&ST7793_INIT_TABLE[i * 2 + 1]);
        if (reg == REG_DELAY_MARKER) {
            csIdle();
            delay(val);
            csActive();
        } else {
            writeRegLocked(reg, val);
        }
    }
    csIdle();
}

void ST7793_ESP32::writeRegister(uint16_t reg, uint16_t val) {
    csActive();
    writeRegLocked(reg, val);
    csIdle();
}

uint8_t ST7793_ESP32::read8() {
    rdActive();
    // ST7793 tRDL (read data delay time) is up to ~250-300 ns
    delayMicroseconds(1);

    uint32_t inLo = REG_READ(GPIO_IN_REG);
    uint32_t inHi = _dataAllLow ? 0 : REG_READ(GPIO_IN1_REG);

    uint8_t result = 0;
    for (uint8_t bit = 0; bit < 8; ++bit) {
        int8_t p = _pins.d[bit];
        bool level = (p < 32) ? ((inLo >> p) & 1U) : ((inHi >> (p - 32)) & 1U);
        if (level) result |= (1U << bit);
    }

    rdIdle();
    delayMicroseconds(1);
    return result;
}

uint16_t ST7793_ESP32::read16() {
    uint16_t hi = read8();
    uint16_t lo = read8();
    return (hi << 8) | lo;
}

uint16_t ST7793_ESP32::readRegister(uint16_t reg) {
    if (_pins.rd < 0) return 0;

    csActive();
    writeCmd16(reg);
    setBusInput();
    uint16_t val = read16();
    setBusOutput();
    csIdle();
    return val;
}

uint16_t ST7793_ESP32::readID() {
    return readRegister(0x0000);
}

void ST7793_ESP32::updateReg0401() {
    uint16_t revBit = (_inverted ? !_baseRev : _baseRev) ? 0x0001 : 0x0000;
    uint16_t vleBit = _vle ? 0x0002 : 0x0000;
    writeRegister(0x0401, vleBit | revBit);
}

void ST7793_ESP32::setRotation(uint8_t r) {
    rotation = r & 3;
    uint16_t entryMode = _bgr ? 0x1000 : 0x0000;

    // Rotation handled cleanly via Entry Mode (0x0003: ID1, ID0, AM) + window/cursor
    // mapping while keeping GS=0 (400-line scan) intact -> zero 32-line offset glitch!
    switch (rotation) {
        case 0: // Portrait (240x400): ID1=1, ID0=1, AM=0
            _width  = ST7793_WIDTH;
            _height = ST7793_HEIGHT;
            entryMode |= 0x0030;
            break;
        case 1: // Landscape 90 CW (400x240): ID1=1, ID0=0, AM=1
            _width  = ST7793_HEIGHT;
            _height = ST7793_WIDTH;
            entryMode |= 0x0028;
            break;
        case 2: // Portrait Inverted 180 (240x400): ID1=0, ID0=0, AM=0
            _width  = ST7793_WIDTH;
            _height = ST7793_HEIGHT;
            entryMode |= 0x0000;
            break;
        case 3: // Landscape Inverted 270 CW (400x240): ID1=0, ID0=1, AM=1
            _width  = ST7793_HEIGHT;
            _height = ST7793_WIDTH;
            entryMode |= 0x0018;
            break;
    }

    writeRegister(0x0003, entryMode);
    setAddrWindow(0, 0, _width - 1, _height - 1);
}

void ST7793_ESP32::setBGR(bool bgr) {
    _bgr = bgr;
    setRotation(rotation);
}

void ST7793_ESP32::setPanelMirror(bool flipX, bool flipY) {
    _flipX = flipX;
    _flipY = flipY;
    // Register 0x0001 bit 8 = SS (default 1 => 0x0100)
    writeRegister(0x0001, _flipX ? 0x0000 : 0x0100);
    // Register 0x0400 bit 15 = GS, bits 14..9 = NL (0x31 << 9 = 0x6200 for 400 lines)
    writeRegister(0x0400, _flipY ? 0xE200 : 0x6200);
}

void ST7793_ESP32::invertDisplay(bool i) {
    _inverted = i;
    updateReg0401();
}

void ST7793_ESP32::setScrollEnabled(bool enable) {
    _vle = enable;
    updateReg0401();
    if (!enable) {
        writeRegister(0x0404, 0x0000);
    }
}

void ST7793_ESP32::vertScroll(int16_t vsp) {
    if (!_vle) {
        _vle = true;
        updateReg0401();
    }
    int16_t offset = vsp % ST7793_HEIGHT;
    if (offset < 0) offset += ST7793_HEIGHT;
    writeRegister(0x0404, static_cast<uint16_t>(offset));
}

void ST7793_ESP32::displayOn(bool on) {
    writeRegister(0x0007, on ? 0x0100 : 0x0000);
}

void ST7793_ESP32::sleep(bool enter) {
    if (enter && !_sleeping) {
        writeRegister(0x0007, 0x0000); // Display OFF
        delay(50);
        writeRegister(0x0100, 0x0002); // SLP = 1
        _sleeping = true;
    } else if (!enter && _sleeping) {
        writeRegister(0x0100, 0x0330); // Exit SLP, restore BT/AP
        delay(50);
        writeRegister(0x0102, 0xC1B0); // Restore PON/PSON/VCMR
        delay(50);
        writeRegister(0x0007, 0x0100); // Display ON
        delay(50);
        _sleeping = false;
    }
}

void ST7793_ESP32::setAddrWindowLocked(int16_t x0, int16_t y0, int16_t x1, int16_t y1, bool startGramWrite) {
    uint16_t hsa, hea, vsa, vea, cx, cy;

    switch (rotation & 3) {
        case 0:
            hsa = x0; hea = x1;
            vsa = y0; vea = y1;
            cx  = x0; cy  = y0;
            break;
        case 1:
            hsa = (ST7793_WIDTH - 1) - y1;
            hea = (ST7793_WIDTH - 1) - y0;
            vsa = x0;
            vea = x1;
            cx  = hea;
            cy  = vsa;
            break;
        case 2:
            hsa = (ST7793_WIDTH - 1) - x1;
            hea = (ST7793_WIDTH - 1) - x0;
            vsa = (ST7793_HEIGHT - 1) - y1;
            vea = (ST7793_HEIGHT - 1) - y0;
            cx  = hea;
            cy  = vea;
            break;
        case 3:
        default:
            hsa = y0;
            hea = y1;
            vsa = (ST7793_HEIGHT - 1) - x1;
            vea = (ST7793_HEIGHT - 1) - x0;
            cx  = hsa;
            cy  = vea;
            break;
    }

    writeRegLocked(0x0210, hsa);
    writeRegLocked(0x0211, hea);
    writeRegLocked(0x0212, vsa);
    writeRegLocked(0x0213, vea);
    writeRegLocked(0x0200, cx);
    writeRegLocked(0x0201, cy);

    if (startGramWrite) {
        writeCmd16(0x0202);
    }
}

void ST7793_ESP32::setAddrWindow(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    if (x0 > x1) { int16_t t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; }
    if (x1 < 0 || y1 < 0 || x0 >= _width || y0 >= _height) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= _width)  x1 = _width - 1;
    if (y1 >= _height) y1 = _height - 1;

    csActive();
    setAddrWindowLocked(x0, y0, x1, y1, false);
    csIdle();
}

void ST7793_ESP32::fillColorLocked(uint16_t color, uint32_t count) {
    if (count == 0) return;

    const uint8_t hi = static_cast<uint8_t>(color >> 8);
    const uint8_t lo = static_cast<uint8_t>(color & 0xFF);

    if (_dataAllLow && !_wrHi) {
        if (hi == lo) {
            // Identical high/low bytes (e.g. BLACK 0x0000, WHITE 0xFFFF):
            // latch byte onto bus once and just strobe WR twice per pixel!
            REG_WRITE(GPIO_OUT_W1TC_REG, _dataMaskLo);
            REG_WRITE(GPIO_OUT_W1TS_REG, _lutLo[hi]);
            const uint32_t wrMask = _wrMask;
            while (count--) {
                REG_WRITE(GPIO_OUT_W1TC_REG, wrMask);
                wrWaitLow();
                REG_WRITE(GPIO_OUT_W1TS_REG, wrMask);
                wrWaitHigh();

                REG_WRITE(GPIO_OUT_W1TC_REG, wrMask);
                wrWaitLow();
                REG_WRITE(GPIO_OUT_W1TS_REG, wrMask);
                wrWaitHigh();
            }
        } else {
            const uint32_t clrMask = _dataMaskLo | _wrMask;
            const uint32_t wrMask  = _wrMask;
            const uint32_t setHi   = _lutLo[hi];
            const uint32_t setLo   = _lutLo[lo];
            while (count--) {
                REG_WRITE(GPIO_OUT_W1TC_REG, clrMask);
                REG_WRITE(GPIO_OUT_W1TS_REG, setHi);
                wrWaitLow();
                REG_WRITE(GPIO_OUT_W1TS_REG, wrMask);
                wrWaitHigh();

                REG_WRITE(GPIO_OUT_W1TC_REG, clrMask);
                REG_WRITE(GPIO_OUT_W1TS_REG, setLo);
                wrWaitLow();
                REG_WRITE(GPIO_OUT_W1TS_REG, wrMask);
                wrWaitHigh();
            }
        }
    } else {
        while (count--) {
            write8(hi);
            write8(lo);
        }
    }
}

void ST7793_ESP32::startWrite(void) {
    csActive();
}

void ST7793_ESP32::endWrite(void) {
    csIdle();
}

void ST7793_ESP32::writePixel(int16_t x, int16_t y, uint16_t color) {
    if (x < 0 || y < 0 || x >= _width || y >= _height) return;
    setAddrWindowLocked(x, y, x, y, true);
    write16(color);
}

void ST7793_ESP32::writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    if (x >= _width || y >= _height) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w <= 0 || h <= 0) return;
    if (x + w > _width)  w = _width - x;
    if (y + h > _height) h = _height - y;

    setAddrWindowLocked(x, y, x + w - 1, y + h - 1, true);
    fillColorLocked(color, static_cast<uint32_t>(w) * static_cast<uint32_t>(h));
}

void ST7793_ESP32::writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
    writeFillRect(x, y, 1, h, color);
}

void ST7793_ESP32::writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
    writeFillRect(x, y, w, 1, color);
}

void ST7793_ESP32::drawPixel(int16_t x, int16_t y, uint16_t color) {
    if (x < 0 || y < 0 || x >= _width || y >= _height) return;
    csActive();
    setAddrWindowLocked(x, y, x, y, true);
    write16(color);
    csIdle();
}

void ST7793_ESP32::drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
    csActive();
    writeFillRect(x, y, 1, h, color);
    csIdle();
}

void ST7793_ESP32::drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
    csActive();
    writeFillRect(x, y, w, 1, color);
    csIdle();
}

void ST7793_ESP32::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    csActive();
    writeFillRect(x, y, w, h, color);
    csIdle();
}

void ST7793_ESP32::fillScreen(uint16_t color) {
    fillRect(0, 0, _width, _height, color);
}

void ST7793_ESP32::pushColor(uint16_t color) {
    csActive();
    writeCmd16(0x0202);
    write16(color);
    csIdle();
}

void ST7793_ESP32::pushColors(const uint16_t *data, uint32_t len, bool first) {
    if (!data || len == 0) return;

    csActive();
    if (first) {
        writeCmd16(0x0202);
    } else {
        rsData();
    }

    if (_dataAllLow && !_wrHi) {
        const uint32_t clrMask = _dataMaskLo | _wrMask;
        const uint32_t wrMask  = _wrMask;
        while (len--) {
            uint16_t c = *data++;
            REG_WRITE(GPIO_OUT_W1TC_REG, clrMask);
            REG_WRITE(GPIO_OUT_W1TS_REG, _lutLo[c >> 8]);
            wrWaitLow();
            REG_WRITE(GPIO_OUT_W1TS_REG, wrMask);
            wrWaitHigh();

            REG_WRITE(GPIO_OUT_W1TC_REG, clrMask);
            REG_WRITE(GPIO_OUT_W1TS_REG, _lutLo[c & 0xFF]);
            wrWaitLow();
            REG_WRITE(GPIO_OUT_W1TS_REG, wrMask);
            wrWaitHigh();
        }
    } else {
        while (len--) {
            write16(*data++);
        }
    }
    csIdle();
}

void ST7793_ESP32::drawRGBBitmap(int16_t x, int16_t y, const uint16_t *bitmap, int16_t w, int16_t h) {
    if (!bitmap || w <= 0 || h <= 0) return;
    if (x >= _width || y >= _height || x + w <= 0 || y + h <= 0) return;

    // Fast unclipped path
    if (x >= 0 && y >= 0 && x + w <= _width && y + h <= _height) {
        csActive();
        setAddrWindowLocked(x, y, x + w - 1, y + h - 1, true);
        uint32_t total = static_cast<uint32_t>(w) * static_cast<uint32_t>(h);
        for (uint32_t i = 0; i < total; ++i) {
            write16(pgm_read_word(&bitmap[i]));
        }
        csIdle();
        return;
    }

    // Clipped path (row by row)
    int16_t xStart = (x < 0) ? -x : 0;
    int16_t yStart = (y < 0) ? -y : 0;
    int16_t xEnd   = (x + w > _width)  ? (_width - x)  : w;
    int16_t yEnd   = (y + h > _height) ? (_height - y) : h;
    int16_t drawW  = xEnd - xStart;

    csActive();
    for (int16_t row = yStart; row < yEnd; ++row) {
        setAddrWindowLocked(x + xStart, y + row, x + xEnd - 1, y + row, true);
        const uint16_t *rowPtr = bitmap + static_cast<uint32_t>(row) * w + xStart;
        for (int16_t col = 0; col < drawW; ++col) {
            write16(pgm_read_word(&rowPtr[col]));
        }
    }
    csIdle();
}

void ST7793_ESP32::drawRGBBitmap(int16_t x, int16_t y, uint16_t *bitmap, int16_t w, int16_t h) {
    drawRGBBitmap(x, y, static_cast<const uint16_t *>(bitmap), w, h);
}

int32_t ST7793_ESP32::readGRAM(int16_t x, int16_t y, uint16_t *buf, int16_t w, int16_t h) {
    if (_pins.rd < 0 || !buf || w <= 0 || h <= 0) return 0;
    if (x < 0 || y < 0 || x + w > _width || y + h > _height) return 0;

    csActive();
    setAddrWindowLocked(x, y, x + w - 1, y + h - 1, true);
    setBusInput();

    // ST7793 / R61509V requires one 16-bit dummy read before the first pixel
    (void)read16();

    int32_t count = static_cast<int32_t>(w) * static_cast<int32_t>(h);
    for (int32_t i = 0; i < count; ++i) {
        buf[i] = read16();
    }

    setBusOutput();
    csIdle();
    return count;
}

uint16_t ST7793_ESP32::readPixel(int16_t x, int16_t y) {
    uint16_t pixel = 0;
    if (readGRAM(x, y, &pixel, 1, 1) == 1) {
        return pixel;
    }
    return 0;
}
