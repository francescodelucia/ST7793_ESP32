#pragma once

#include <Arduino.h>
#include "ST7793_ESP32.h"

/**
 * 4-wire resistive touchscreen pin mapping.
 *
 * IMPORTANT:
 * - yp and xm MUST be bidirectional ADC-capable GPIOs on ESP32.
 *   Using GPIO 32 (ADC1_CH4) and GPIO 33 (ADC1_CH5) allows touch sensing
 *   even when Wi-Fi is active (ADC2 cannot be read while Wi-Fi is ON).
 * - xp and ym only need to be standard bidirectional digital GPIOs.
 * - Because Arduino UNO ST7793 shields share touch pins with LCD pins,
 *   ST7793_Touch automatically restores the display bus after every sample.
 */
struct ST7793_TouchPins {
    int8_t yp; // Analog + Digital (typical shield: LCD_CS / A3 -> default GPIO 32)
    int8_t xm; // Analog + Digital (typical shield: LCD_RS / A2 -> default GPIO 33)
    int8_t ym; // Digital          (typical shield: LCD_D1 / D9 -> default GPIO 14)
    int8_t xp; // Digital          (typical shield: LCD_D0 / D8 -> default GPIO 13)

    /**
     * Default touch mapping matching ST7793_Pins::defaultPins() for the most common
     * MCUFriend ST7793 shield wiring (YP=A3/CS, XM=A2/RS, YM=D9/D1, XP=D8/D0).
     * If your shield uses A1(WR)/A2(RS) + D7/D6 instead, override these 4 fields!
     */
    static ST7793_TouchPins defaultPins(const ST7793_Pins &lcd = ST7793_Pins::defaultPins()) {
        return ST7793_TouchPins{
            /* yp */ lcd.cs,
            /* xm */ lcd.rs,
            /* ym */ lcd.d[1],
            /* xp */ lcd.d[0]
        };
    }
};

/**
 * Portrait-orientation (240x400, rotation 0) calibration bounds in 12-bit ADC units (0..4095).
 * xMin/xMax or yMin/yMax may be inverted (min > max) if the glass axis runs opposite.
 */
struct ST7793_TouchCalibration {
    int16_t xMin   = 450;   // Raw X at left edge   (portrait x = 0)
    int16_t xMax   = 3650;  // Raw X at right edge  (portrait x = 239)
    int16_t yMin   = 380;   // Raw Y at top edge    (portrait y = 0)
    int16_t yMax   = 3720;  // Raw Y at bottom edge (portrait y = 399)
    bool    swapXY = false; // Set true if raw X and Y plates are swapped on your shield
};

struct ST7793_TouchPoint {
    int16_t x       = 0;     // Mapped screen X (in current display rotation)
    int16_t y       = 0;     // Mapped screen Y (in current display rotation)
    int16_t rawX    = 0;     // Raw 12-bit ADC X (0..4095)
    int16_t rawY    = 0;     // Raw 12-bit ADC Y (0..4095)
    int16_t z       = 0;     // Pressure estimate (higher = firmer press)
    bool    touched = false; // True if z is within [zMin..zMax] and reading is stable
};

class ST7793_Touch {
public:
    /**
     * Construct touch driver linked to an ST7793_ESP32 instance (recommended when
     * touch shares pins with the LCD bus so bus states are restored automatically).
     */
    ST7793_Touch(ST7793_ESP32 &tft,
                 const ST7793_TouchPins &pins = ST7793_TouchPins::defaultPins());

    /** Standalone constructor (no linked display; only restores the 4 touch pins). */
    explicit ST7793_Touch(const ST7793_TouchPins &pins);

    /** Configure ESP32 12-bit ADC resolution and attenuation for touch pins. */
    void begin();

    /**
     * Sample raw ADC coordinates and pressure (0..4095), then restore LCD bus.
     * Uses median-of-N oversampling with noise rejection.
     */
    ST7793_TouchPoint getRawPoint();

    /**
     * Sample touch and map coordinates to screen pixels according to the current
     * display rotation (or explicit rotation 0..3 if no display is linked).
     */
    ST7793_TouchPoint getPoint(int8_t rotationOverride = -1);

    /** Convenience quick check: returns true if the screen is currently pressed. */
    bool isTouched();

    /** Set or get portrait calibration bounds. */
    void setCalibration(const ST7793_TouchCalibration &cal) { _cal = cal; }
    const ST7793_TouchCalibration &getCalibration() const { return _cal; }

    /** Configure valid pressure window (12-bit scale, default 250..3950). */
    void setPressureThresholds(int16_t zMin, int16_t zMax = 3950) {
        _zMin = zMin;
        _zMax = zMax;
    }

    /** Configure oversampling count (odd number 3..15, default 7) and settling time (us). */
    void setSampling(uint8_t samples, uint16_t settlingUs = 25, uint16_t maxSpread = 160);

    /** Manually restore shared display bus pins back to OUTPUT idle state. */
    void restoreDisplayPins();

private:
    ST7793_ESP32           *_tft        = nullptr;
    ST7793_TouchPins        _pins;
    ST7793_TouchCalibration _cal;
    int16_t                 _zMin       = 250;
    int16_t                 _zMax       = 3950;
    uint8_t                 _samples    = 7;
    uint16_t                _settlingUs = 25;
    uint16_t                _maxSpread  = 160;

    int16_t readMedianADC(int8_t adcPin, bool &stable);
    int16_t readPressure();
    static int32_t mapLinear(int32_t x, int32_t inMin, int32_t inMax, int32_t outMin, int32_t outMax);
};
