#include "ST7793_Touch.h"

ST7793_Touch::ST7793_Touch(ST7793_ESP32 &tft, const ST7793_TouchPins &pins)
    : _tft(&tft), _pins(pins) {}

ST7793_Touch::ST7793_Touch(const ST7793_TouchPins &pins)
    : _tft(nullptr), _pins(pins) {}

void ST7793_Touch::begin() {
    analogReadResolution(12);
    analogSetPinAttenuation(_pins.yp, ADC_11db);
    analogSetPinAttenuation(_pins.xm, ADC_11db);
    restoreDisplayPins();
}

void ST7793_Touch::setSampling(uint8_t samples, uint16_t settlingUs, uint16_t maxSpread) {
    if (samples < 3)  samples = 3;
    if (samples > 15) samples = 15;
    if ((samples & 1) == 0) ++samples; // Keep odd for clean median
    _samples    = samples;
    _settlingUs = settlingUs;
    _maxSpread  = maxSpread;
}

void ST7793_Touch::restoreDisplayPins() {
    if (_tft) {
        _tft->restoreBus();
    } else {
        pinMode(_pins.yp, OUTPUT);
        pinMode(_pins.xm, OUTPUT);
        pinMode(_pins.ym, OUTPUT);
        pinMode(_pins.xp, OUTPUT);
        digitalWrite(_pins.yp, HIGH);
        digitalWrite(_pins.xm, HIGH);
        digitalWrite(_pins.ym, HIGH);
        digitalWrite(_pins.xp, HIGH);
    }
}

int16_t ST7793_Touch::readMedianADC(int8_t adcPin, bool &stable) {
    int16_t buf[15];
    const uint8_t n = _samples;

    // Discard first reading after mux switch to reduce sample-and-hold crosstalk
    (void)analogRead(adcPin);

    for (uint8_t i = 0; i < n; ++i) {
        buf[i] = static_cast<int16_t>(analogRead(adcPin));
    }

    // Insertion sort (tiny array, zero dynamic allocation)
    for (uint8_t i = 1; i < n; ++i) {
        int16_t key = buf[i];
        int8_t j = static_cast<int8_t>(i) - 1;
        while (j >= 0 && buf[j] > key) {
            buf[j + 1] = buf[j];
            --j;
        }
        buf[j + 1] = key;
    }

    // Check spread of the inner samples (ignoring 1 outlier on each side)
    int16_t spread = buf[n - 2] - buf[1];
    stable = (spread <= static_cast<int16_t>(_maxSpread));

    // Average of middle 3 samples for smoother 12-bit readings
    uint8_t mid = n / 2;
    return static_cast<int16_t>((static_cast<int32_t>(buf[mid - 1]) +
                                 static_cast<int32_t>(buf[mid]) +
                                 static_cast<int32_t>(buf[mid + 1])) / 3);
}

int16_t ST7793_Touch::readPressure() {
    // Pre-charge stray capacitance to the "untouched" rails (XM=LOW, YP=HIGH)
    // to prevent ghost touches from floating ESP32 ADC inputs.
    pinMode(_pins.xp, OUTPUT);
    pinMode(_pins.ym, OUTPUT);
    pinMode(_pins.xm, OUTPUT);
    pinMode(_pins.yp, OUTPUT);

    digitalWrite(_pins.xp, LOW);
    digitalWrite(_pins.ym, HIGH);
    digitalWrite(_pins.xm, LOW);
    digitalWrite(_pins.yp, HIGH);
    delayMicroseconds(5);

    // Release XM and YP to measure voltage across the contact resistance
    pinMode(_pins.xm, INPUT);
    pinMode(_pins.yp, INPUT);
    delayMicroseconds(_settlingUs);

    (void)analogRead(_pins.xm);
    int16_t z1 = static_cast<int16_t>(analogRead(_pins.xm));
    (void)analogRead(_pins.yp);
    int16_t z2 = static_cast<int16_t>(analogRead(_pins.yp));

    int16_t diff = z2 - z1;
    if (diff < 0) diff = 0;
    if (diff > 4095) diff = 4095;
    return static_cast<int16_t>(4095 - diff);
}

ST7793_TouchPoint ST7793_Touch::getRawPoint() {
    ST7793_TouchPoint pt;

    // 1. Check pressure first (fast exit when screen is untouched)
    int16_t zA = readPressure();
    if (zA < _zMin || zA > _zMax) {
        pt.z       = zA;
        pt.touched = false;
        restoreDisplayPins();
        return pt;
    }

    // 2. Read raw X: drive XP=HIGH, XM=LOW, measure YP (YM high-Z)
    pinMode(_pins.yp, INPUT);
    pinMode(_pins.ym, INPUT);
    pinMode(_pins.xp, OUTPUT);
    pinMode(_pins.xm, OUTPUT);
    digitalWrite(_pins.xp, HIGH);
    digitalWrite(_pins.xm, LOW);
    delayMicroseconds(_settlingUs);

    bool xStable = false;
    int16_t rawX = readMedianADC(_pins.yp, xStable);

    // 3. Read raw Y: drive YP=HIGH, YM=LOW, measure XM (XP high-Z)
    pinMode(_pins.xp, INPUT);
    pinMode(_pins.xm, INPUT);
    pinMode(_pins.yp, OUTPUT);
    pinMode(_pins.ym, OUTPUT);
    digitalWrite(_pins.yp, HIGH);
    digitalWrite(_pins.ym, LOW);
    delayMicroseconds(_settlingUs);

    bool yStable = false;
    int16_t rawY = readMedianADC(_pins.xm, yStable);

    // 4. Confirm pressure is still valid after XY read (reject finger-lift spikes)
    int16_t zB = readPressure();

    // 5. ALWAYS restore shared LCD bus before returning!
    restoreDisplayPins();

    pt.rawX    = rawX;
    pt.rawY    = rawY;
    pt.z       = static_cast<int16_t>((zA + zB) / 2);
    pt.touched = xStable && yStable && (zB >= _zMin) && (zB <= _zMax);
    return pt;
}

int32_t ST7793_Touch::mapLinear(int32_t x, int32_t inMin, int32_t inMax, int32_t outMin, int32_t outMax) {
    if (inMax == inMin) return outMin;
    return (x - inMin) * (outMax - outMin) / (inMax - inMin) + outMin;
}

ST7793_TouchPoint ST7793_Touch::getPoint(int8_t rotationOverride) {
    ST7793_TouchPoint pt = getRawPoint();
    if (!pt.touched) return pt;

    int16_t rx = _cal.swapXY ? pt.rawY : pt.rawX;
    int16_t ry = _cal.swapXY ? pt.rawX : pt.rawY;

    // Map raw ADC to portrait coordinates (0..239 x 0..399)
    int32_t px = mapLinear(rx, _cal.xMin, _cal.xMax, 0, ST7793_WIDTH - 1);
    int32_t py = mapLinear(ry, _cal.yMin, _cal.yMax, 0, ST7793_HEIGHT - 1);

    if (px < 0) px = 0;
    if (px >= ST7793_WIDTH)  px = ST7793_WIDTH - 1;
    if (py < 0) py = 0;
    if (py >= ST7793_HEIGHT) py = ST7793_HEIGHT - 1;

    uint8_t rot = (rotationOverride >= 0)
                      ? static_cast<uint8_t>(rotationOverride & 3)
                      : (_tft ? (_tft->getRotation() & 3) : 0);

    // Exact inverse of ST7793_ESP32::setAddrWindowLocked() coordinate mapping
    switch (rot) {
        case 0: // Portrait (240x400)
            pt.x = static_cast<int16_t>(px);
            pt.y = static_cast<int16_t>(py);
            break;
        case 1: // Landscape 90 CW (400x240)
            pt.x = static_cast<int16_t>(py);
            pt.y = static_cast<int16_t>((ST7793_WIDTH - 1) - px);
            break;
        case 2: // Portrait Inverted 180 (240x400)
            pt.x = static_cast<int16_t>((ST7793_WIDTH - 1) - px);
            pt.y = static_cast<int16_t>((ST7793_HEIGHT - 1) - py);
            break;
        case 3: // Landscape Inverted 270 CW (400x240)
            pt.x = static_cast<int16_t>((ST7793_HEIGHT - 1) - py);
            pt.y = static_cast<int16_t>(px);
            break;
    }

    return pt;
}

bool ST7793_Touch::isTouched() {
    int16_t z = readPressure();
    restoreDisplayPins();
    return (z >= _zMin && z <= _zMax);
}
