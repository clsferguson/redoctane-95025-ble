#include <Arduino.h>
#include <BleGamepad.h>
#include <NimBLEDevice.h>
#include <esp_system.h>

#include "ControllerSettings.h"
#include "WifiUpdate.h"

namespace {
constexpr uint8_t startPin = 21;
constexpr uint8_t selectPin = 22;
constexpr uint8_t greenPin = 25;
constexpr uint8_t bootPin = 0;
constexpr uint32_t debounceMs = 5;
constexpr uint32_t factoryResetHoldMs = 5000;
constexpr uint32_t calibrationHoldMs = 1000;
constexpr uint32_t updateTapMaximumMs = 350;
constexpr uint32_t updateTapWindowMs = 1500;
constexpr int axisReportThreshold = 128;

struct ButtonInput {
  uint8_t pin;
  uint8_t hidButton;
  bool sampled = false;
  bool pressed = false;
  uint32_t lastTransition = 0;

  void begin() {
    pinMode(pin, INPUT_PULLUP);
  }

  void update(uint32_t now) {
    const bool active = digitalRead(pin) == LOW;
    if (active != sampled) {
      sampled = active;
      lastTransition = now;
    }
    if (now - lastTransition >= debounceMs) {
      pressed = sampled;
    }
  }
};

ButtonInput buttons[] = {
    {greenPin, BUTTON_1},
    {26, BUTTON_2},  // Red
    {27, BUTTON_3},  // Yellow
    {32, BUTTON_4},  // Blue
    {33, BUTTON_5},  // Orange
    {18, BUTTON_6},  // Strum up
    {19, BUTTON_7},  // Strum down
    {startPin, BUTTON_8},
    {selectPin, BUTTON_9},
};
constexpr uint8_t buttonCount = sizeof(buttons) / sizeof(buttons[0]);
ButtonInput bootButton{bootPin, 0};

BleGamepad gamepad("RedOctane 95025 BLE", "DIY Guitar");
BleGamepadConfiguration configuration;
ControllerSettings settings;

int lowSample = 0;
int highSample = 0;
int filteredAdc = 0;
uint32_t bootPressedAt = 0;
bool calibrating = false;
bool wasConnected = false;
int lastAxisReport = 0;

void factoryResetIfRequested() {
  if (esp_reset_reason() != ESP_RST_POWERON) {
    return;
  }

  const uint32_t startedAt = millis();
  while (digitalRead(startPin) == LOW && digitalRead(selectPin) == LOW && digitalRead(greenPin) == LOW) {
    if (millis() - startedAt >= factoryResetHoldMs) {
      const bool wifiCleared = clearHomeWifiSettings();
      const bool controlsCleared = clearControllerSettings();
      const bool bondsCleared = NimBLEDevice::init("") && NimBLEDevice::deleteAllBonds();
      if (!wifiCleared || !controlsCleared || !bondsCleared) {
        Serial.println("Factory reset incomplete. Try again from power-off.");
      }
      restartInWifiUpdateMode();
      return;
    }
    delay(debounceMs);
  }
}

void updateBootGesture(bool pressed, uint32_t now) {
  static bool wasPressed = false;
  static uint32_t pressedAt = 0;
  static uint32_t firstTapAt = 0;
  static uint8_t taps = 0;

  if (pressed == wasPressed) {
    return;
  }
  wasPressed = pressed;
  if (pressed) {
    pressedAt = now;
    return;
  }
  if (now - pressedAt > updateTapMaximumMs) {
    taps = 0;
    return;
  }
  if (taps == 0 || now - firstTapAt > updateTapWindowMs) {
    firstTapAt = now;
    taps = 0;
  }
  if (++taps == 3) {
    restartInWifiUpdateMode();
  }
}

void updateCalibration(bool bootPressed, uint32_t now) {
  if (bootPressed) {
    if (!calibrating) {
      bootPressedAt = now;
      lowSample = filteredAdc;
      highSample = filteredAdc;
      calibrating = true;
    }
    lowSample = min(lowSample, filteredAdc);
    highSample = max(highSample, filteredAdc);
    return;
  }

  if (!calibrating) {
    return;
  }
  calibrating = false;
  if (now - bootPressedAt < calibrationHoldMs) {
    return;
  }
  if (highSample - lowSample < minimumCalibrationSpan) {
    Serial.println("Whammy calibration skipped. Move the bar through its full travel.");
    return;
  }

  // The user returns the bar to rest before releasing BOOT.
  const bool restsAtLow = abs(filteredAdc - lowSample) <= abs(filteredAdc - highSample);
  settings.releasedAdc = restsAtLow ? lowSample : highSample;
  settings.pressedAdc = restsAtLow ? highSample : lowSample;
  if (saveControllerSettings(settings)) {
    Serial.printf("Whammy calibration saved (%u to %u).\n", settings.releasedAdc, settings.pressedAdc);
  } else {
    Serial.println("Whammy calibration is active until the next restart.");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  for (auto& button : buttons) {
    button.begin();
  }
  factoryResetIfRequested();
  bootButton.begin();
  analogReadResolution(12);
  analogSetPinAttenuation(whammyPin, ADC_11db);
  settings = loadControllerSettings();
  startWifiUpdateIfRequested(startPin, selectPin, settings);
  filteredAdc = analogRead(whammyPin);
  if (settings.reverseStrum) {
    for (auto& button : buttons) {
      if (button.pin == 18) {
        button.hidButton = BUTTON_7;
      } else if (button.pin == 19) {
        button.hidButton = BUTTON_6;
      }
    }
  }

  configuration.setButtonCount(buttonCount);
  configuration.setHatSwitchCount(0);
  configuration.setWhichAxes(false, false, true, false, false, false, false, false);
  configuration.setWhichSpecialButtons(false, false, false, false, false, false, false, false);
  configuration.setAxesMin(0);
  configuration.setAxesMax(whammyAxisMaximum);
  configuration.setAutoReport(false);
  gamepad.begin(&configuration);
  startHomeWifi();
}

void loop() {
  const uint32_t now = millis();
  for (auto& button : buttons) {
    button.update(now);
  }
  bootButton.update(now);
  filteredAdc = (3 * filteredAdc + analogRead(whammyPin) + 2) / 4;
  publishWifiWhammyReading(filteredAdc);
  updateBootGesture(bootButton.pressed, now);
  updateCalibration(bootButton.pressed, now);

  const bool connected = gamepad.isConnected();
  if (connected) {
    bool changed = !wasConnected;
    for (const auto& button : buttons) {
      if (button.pressed != gamepad.isPressed(button.hidButton)) {
        if (button.pressed) {
          gamepad.press(button.hidButton);
        } else {
          gamepad.release(button.hidButton);
        }
        changed = true;
      }
    }

    const int axis = settings.whammyAxis(filteredAdc);
    const bool atEndpoint = axis == 0 || axis == whammyAxisMaximum;
    if (!wasConnected || abs(axis - lastAxisReport) >= axisReportThreshold ||
        (atEndpoint && axis != lastAxisReport)) {
      gamepad.setZ(axis);
      lastAxisReport = axis;
      changed = true;
    }
    if (changed) {
      gamepad.sendReport();
    }
  }
  wasConnected = connected;
  delay(2);
}
