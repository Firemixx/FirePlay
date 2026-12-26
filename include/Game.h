#pragma once
#include <Arduino.h>
#include <Adafruit_SSD1306.h>
#include <U8g2_for_Adafruit_GFX.h>

struct InputState {
    int joyX = 2048;
    int joyY = 2048;
    bool usePressed = false;
    bool interactPressed = false;
    bool interactLongHold = false; 
    bool prevPressed = false;
    bool nextPressed = false;
};

struct HardwareContext {
    Adafruit_SSD1306& infoDisplay;
    Adafruit_SSD1306& playDisplay;
    U8G2_FOR_ADAFRUIT_GFX& fonts;
    InputState& input;
};

class IGame {
public:
    virtual ~IGame() = default;
    virtual const char* title() const = 0;
    virtual void onEnter(HardwareContext& ctx) = 0;
    virtual void update(HardwareContext& ctx, uint32_t nowMs) = 0;
    virtual void render(HardwareContext& ctx, uint32_t nowMs) = 0;
    virtual void onExit(HardwareContext& ctx) = 0;
};