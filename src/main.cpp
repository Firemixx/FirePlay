#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <memory>

#include "Game.h"
#include "games/FireRogueLike.h"

namespace {
constexpr uint8_t SLC_INFO = 22;
constexpr uint8_t SDA_INFO = 21;
constexpr uint8_t SLC_PLAY = 19;
constexpr uint8_t SDA_PLAY = 18;

constexpr uint8_t JOYSTICK_X = 34;
constexpr uint8_t JOYSTICK_Y = 35;
constexpr uint8_t USE_ITEM_BUTTON = 33;
constexpr uint8_t INTERACT_BUTTON = 32;
constexpr uint8_t INV_PREV_BUTTON = 26;
constexpr uint8_t INV_NEXT_BUTTON = 27;

constexpr uint8_t SCREEN_WIDTH = 128;
constexpr uint8_t SCREEN_HEIGHT = 64;
constexpr int8_t OLED_RESET = -1;
constexpr uint32_t EXIT_HOLD_MS = 1200;

TwoWire I2C_INFOScreen(0);
TwoWire I2C_PLAYScreen(1);
Adafruit_SSD1306 INFOdisplay(SCREEN_WIDTH, SCREEN_HEIGHT, &I2C_INFOScreen, OLED_RESET);
Adafruit_SSD1306 PLAYdisplay(SCREEN_WIDTH, SCREEN_HEIGHT, &I2C_PLAYScreen, OLED_RESET);
U8G2_FOR_ADAFRUIT_GFX u8g2Fonts;

InputState inputState;
HardwareContext hwCtx{INFOdisplay, PLAYdisplay, u8g2Fonts, inputState};

using GameFactory = std::unique_ptr<IGame> (*)();
struct GameEntry {
    const char* title;
    GameFactory create;
};

constexpr GameEntry kGames[] = {
    {"FireRogueLike", &makeRogueLike},
};
constexpr int kGameCount = sizeof(kGames) / sizeof(kGames[0]);

std::unique_ptr<IGame> activeGame;
int menuIndex = 0;
uint32_t lastMenuNavMs = 0;
uint32_t interactHeldSinceMs = 0;
bool interactWasHeld = false;

void pollInput(uint32_t nowMs) {
    inputState.joyX = analogRead(JOYSTICK_X);
    inputState.joyY = analogRead(JOYSTICK_Y);
    inputState.usePressed = digitalRead(USE_ITEM_BUTTON) != 0;
    inputState.prevPressed = digitalRead(INV_PREV_BUTTON) != 0;
    inputState.nextPressed = digitalRead(INV_NEXT_BUTTON) != 0;

    const bool interactNow = digitalRead(INTERACT_BUTTON) != 0;
    inputState.interactLongHold = false;

    if (interactNow) {
        if (!interactWasHeld) {
            interactWasHeld = true;
            interactHeldSinceMs = nowMs;
        } else if (activeGame && (nowMs - interactHeldSinceMs >= EXIT_HOLD_MS)) {
            inputState.interactLongHold = true;
            interactWasHeld = false; 
        }
        inputState.interactPressed = false;
    } else {
        if (interactWasHeld && (nowMs - interactHeldSinceMs < EXIT_HOLD_MS)) {
            inputState.interactPressed = true;
        } else {
            inputState.interactPressed = false;
        }
        interactWasHeld = false;
    }
}

void startGame(int idx) {
    if (idx < 0 || idx >= kGameCount) return;
    if (activeGame) {
        activeGame->onExit(hwCtx);
        activeGame.reset();
    }
    activeGame = kGames[idx].create();
    if (activeGame) {
        activeGame->onEnter(hwCtx);
    }
}

void returnToMenu() {
    if (!activeGame) return;
    activeGame->onExit(hwCtx);
    activeGame.reset();
    lastMenuNavMs = millis();
}

void renderMenu() {
    PLAYdisplay.clearDisplay();
    u8g2Fonts.begin(PLAYdisplay);
    u8g2Fonts.setFont(u8g2_font_6x10_tf);
    u8g2Fonts.setForegroundColor(SSD1306_WHITE);

    u8g2Fonts.setCursor(4, 12);
    u8g2Fonts.print("SELECT GAME");

    for (int i = 0; i < kGameCount; i++) {
        int y = 26 + i * 12;
        u8g2Fonts.setCursor(6, y);
        u8g2Fonts.print(i == menuIndex ? "> " : "  ");
        u8g2Fonts.print(kGames[i].title);
    }
    PLAYdisplay.display();

    INFOdisplay.clearDisplay();
    u8g2Fonts.begin(INFOdisplay);
    u8g2Fonts.setFont(u8g2_font_6x10_tf);
    u8g2Fonts.setForegroundColor(SSD1306_WHITE);

    u8g2Fonts.setCursor(4, 14);
    u8g2Fonts.print(kGames[menuIndex].title);
    u8g2Fonts.setCursor(4, 30);
    u8g2Fonts.print("USE: Start");
    u8g2Fonts.setCursor(4, 44);
    u8g2Fonts.print("Hold INT: Menu");
    u8g2Fonts.setCursor(4, 58);
    u8g2Fonts.print("Heap: ");
    u8g2Fonts.print(static_cast<unsigned long>(ESP.getFreeHeap() / 1024));
    u8g2Fonts.print("KB");
    INFOdisplay.display();
}
}

void setup() {
    Serial.begin(115200);
    delay(300);

    I2C_INFOScreen.begin(SDA_INFO, SLC_INFO);
    I2C_PLAYScreen.begin(SDA_PLAY, SLC_PLAY);

    if (!INFOdisplay.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
        Serial.println("INFO display error");
    }
    if (!PLAYdisplay.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
        Serial.println("PLAY display error");
    }

    u8g2Fonts.begin(PLAYdisplay);
    u8g2Fonts.setFont(u8g2_font_tom_thumb_4x6_tf);
    u8g2Fonts.setForegroundColor(SSD1306_WHITE);
    pinMode(USE_ITEM_BUTTON, INPUT_PULLDOWN);
    pinMode(INTERACT_BUTTON, INPUT_PULLDOWN);
    pinMode(INV_PREV_BUTTON, INPUT_PULLDOWN);
    pinMode(INV_NEXT_BUTTON, INPUT_PULLDOWN);

    renderMenu();
}

void loop() {
    const uint32_t nowMs = millis();
    pollInput(nowMs);

    if (!activeGame) {
        if (nowMs - lastMenuNavMs >= 180) {
            if (inputState.prevPressed) {
                menuIndex = (menuIndex - 1 + kGameCount) % kGameCount;
                lastMenuNavMs = nowMs;
            } else if (inputState.nextPressed) {
                menuIndex = (menuIndex + 1) % kGameCount;
                lastMenuNavMs = nowMs;
            }
        }
        if (inputState.usePressed && (nowMs - lastMenuNavMs >= 250)) {
            lastMenuNavMs = nowMs;
            startGame(menuIndex);
            return;
        }
        renderMenu();
        return;
    }

    if (inputState.interactLongHold) {
        returnToMenu();
        return;
    }

    activeGame->update(hwCtx, nowMs);
    activeGame->render(hwCtx, nowMs);
}