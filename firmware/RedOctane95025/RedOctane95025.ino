#include <Arduino.h>
#include <BleGamepad.h>
#include <Preferences.h>

#include "WifiUpdate.h"

namespace {
constexpr uint8_t whammyPin = 34;
constexpr uint8_t startPin = 21;
constexpr uint8_t selectPin = 22;
constexpr uint8_t bootPin = 0;
constexpr uint8_t testButton = BUTTON_10;
constexpr uint32_t debounceMs = 5;
constexpr uint32_t calibrationHoldMs = 1000;
constexpr uint32_t updateTapMaximumMs = 350;
constexpr uint32_t updateTapWindowMs = 1500;
constexpr int minimumCalibrationSpan = 64;
constexpr int axisMaximum = 32767;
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
    {25, BUTTON_1},  // Green
    {26, BUTTON_2},  // Red
    {27, BUTTON_3},  // Yellow
    {32, BUTTON_4},  // Blue
    {33, BUTTON_5},  // Orange
    {18, BUTTON_6},  // Strum up
    {19, BUTTON_7},  // Strum down
    {startPin, BUTTON_8},
    {selectPin, BUTTON_9},
    {bootPin, testButton},
};
ButtonInput& bootButton = buttons[sizeof(buttons) / sizeof(buttons[0]) - 1];

BleGamepad gamepad("RedOctane 95025 BLE", "DIY Guitar");
BleGamepadConfiguration configuration;
Preferences preferences;

bool storageAvailable = false;
int releasedAdc = 0;
int pressedAdc = 0;
int lowSample = 0;
int highSample = 0;
int filteredAdc = 0;
uint32_t bootPressedAt = 0;
bool calibrating = false;
bool wasConnected = false;
int lastAxisReport = 0;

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
  releasedAdc = restsAtLow ? lowSample : highSample;
  pressedAdc = restsAtLow ? highSample : lowSample;
  const uint32_t endpoints = (static_cast<uint32_t>(pressedAdc) << 16) | releasedAdc;
  if (storageAvailable && preferences.putUInt("endpoints", endpoints) == sizeof(endpoints)) {
    Serial.printf("Whammy calibration saved (%d to %d).\n", releasedAdc, pressedAdc);
  } else {
    Serial.println("Whammy calibration is active until the next restart.");
  }
}

int readWhammyAxis() {
  if (abs(pressedAdc - releasedAdc) < minimumCalibrationSpan) {
    return 0;
  }
  const long axis = map(filteredAdc, releasedAdc, pressedAdc, 0, axisMaximum);
  return constrain(axis, 0L, static_cast<long>(axisMaximum));
}
}  // namespace

void setup() {
  Serial.begin(115200);
  for (auto& button : buttons) {
    button.begin();
  }
  startWifiUpdateIfRequested(startPin, selectPin);

  analogReadResolution(12);
  analogSetPinAttenuation(whammyPin, ADC_11db);
  filteredAdc = analogRead(whammyPin);
  storageAvailable = preferences.begin("whammy", false);
  if (storageAvailable) {
    const uint32_t endpoints = preferences.getUInt("endpoints", 0);
    releasedAdc = endpoints & 0xffff;
    pressedAdc = endpoints >> 16;
  }

  configuration.setButtonCount(testButton);
  configuration.setHatSwitchCount(0);
  configuration.setWhichAxes(false, false, true, false, false, false, false, false);
  configuration.setWhichSpecialButtons(false, false, false, false, false, false, false, false);
  configuration.setAxesMin(0);
  configuration.setAxesMax(axisMaximum);
  configuration.setAutoReport(false);
  gamepad.begin(&configuration);
}

void loop() {
  const uint32_t now = millis();
  for (auto& button : buttons) {
    button.update(now);
  }
  filteredAdc = (3 * filteredAdc + analogRead(whammyPin) + 2) / 4;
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

    const int axis = readWhammyAxis();
    const bool atEndpoint = axis == 0 || axis == axisMaximum;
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
