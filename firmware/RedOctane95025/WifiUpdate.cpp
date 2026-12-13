#include "WifiUpdate.h"

#include <Arduino.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_attr.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <esp_system.h>

namespace {
constexpr char wifiName[] = "RedOctane-95025-Update";
constexpr uint32_t updateFlag = 0x95025a71;
constexpr uint32_t updateWindowMs = 10 * 60 * 1000;
constexpr uint32_t startupChordDebounceMs = 75;
RTC_NOINIT_ATTR uint32_t rebootMode;

#define GUITAR_STRING_(value) #value
#define GUITAR_STRING(value) GUITAR_STRING_(value)
#ifdef REDOCTANE_UPDATE_PASSWORD
constexpr char wifiPassword[] = GUITAR_STRING(REDOCTANE_UPDATE_PASSWORD);
#else
constexpr char wifiPassword[] = "RedOctane";
#endif
static_assert(sizeof(wifiPassword) >= 9 && sizeof(wifiPassword) <= 64, "Use an 8- to 63-character Wi-Fi password.");

bool startupChordHeld(uint8_t startPin, uint8_t selectPin) {
  const uint32_t startedAt = millis();
  do {
    if (digitalRead(startPin) != LOW || digitalRead(selectPin) != LOW) {
      return false;
    }
    delay(5);
  } while (millis() - startedAt < startupChordDebounceMs);
  return true;
}

String randomHex() {
  uint8_t bytes[8];
  esp_fill_random(bytes, sizeof(bytes));
  constexpr char digits[] = "0123456789abcdef";
  char hex[sizeof(bytes) * 2 + 1];
  for (size_t i = 0; i < sizeof(bytes); ++i) {
    hex[i * 2] = digits[bytes[i] >> 4];
    hex[i * 2 + 1] = digits[bytes[i] & 0xf];
  }
  hex[sizeof(hex) - 1] = '\0';
  return hex;
}

String updatePage(const String& token) {
  String page = R"HTML(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>RedOctane 95025 firmware update</title>
<style>
body{font:1rem system-ui,sans-serif;max-width:32rem;margin:3rem auto;padding:0 1rem}
h1{font-size:1.5rem}button{margin:1rem 0;padding:.5rem 1rem}
</style>
<h1>RedOctane 95025 firmware update</h1>
<form id="update">
  <label for="firmware">Choose the firmware file ending in <code>-ota.bin</code>.</label>
  <p><input id="firmware" type="file" accept=".bin" required></p>
  <button id="upload">Install firmware</button>
</form>
<p id="status" role="status"></p>
<script>
const token = ")HTML";
  page += token;
  page += R"HTML(";
const form = document.querySelector('#update');
const input = document.querySelector('#firmware');
const button = document.querySelector('#upload');
const status = document.querySelector('#status');
form.addEventListener('submit', async (event) => {
  event.preventDefault();
  const file = input.files[0];
  if (!file.name.toLowerCase().endsWith('-ota.bin')) {
    status.textContent = 'Choose the file ending in -ota.bin.';
    return;
  }
  button.disabled = true;
  status.textContent = 'Uploading. Keep the guitar powered.';
  try {
    const response = await fetch('/update', {
      method: 'POST',
      headers: {'Content-Type': 'application/octet-stream', 'X-Update-Token': token},
      body: file
    });
    status.textContent = await response.text();
    button.disabled = response.ok;
  } catch {
    status.textContent = 'Connection lost. Reconnect to the update Wi-Fi and retry if it is still available.';
    button.disabled = false;
  }
});
</script>
</html>)HTML";
  return page;
}

void serveUpdate(const String& token) {
  WebServer server(80);
  const char* headers[] = {"Content-Length", "Content-Type", "X-Update-Token"};
  server.collectHeaders(headers, sizeof(headers) / sizeof(headers[0]));
  int responseCode = 400;
  const char* responseText = "Choose an ESP32 application file ending in -ota.bin.";

  server.on("/", HTTP_GET, [&] {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html", updatePage(token));
  });
  server.on("/update", HTTP_POST, [&] {
    server.send(responseCode, "text/plain", responseText);
    if (responseCode == 200) {
      delay(1000);
      ESP.restart();
    }
  }, [&] {
    if (!server.hasRaw()) {
      responseCode = 400;
      responseText = "Open the update page and choose the OTA application file.";
      return;
    }
    auto& chunk = server.raw();
    switch (chunk.status) {
      case RAW_START: {
        responseCode = 400;
        responseText = "The file does not fit the ESP32 update partition.";
        if (server.header("X-Update-Token") != token) {
          responseCode = 403;
          responseText = "Reload the update page and try again.";
          break;
        }
        const long length = server.header("Content-Length").toInt();
        const auto* partition = esp_ota_get_next_update_partition(nullptr);
        if (!partition || length <= 0 || static_cast<size_t>(length) > partition->size) {
          break;
        }
        if (server.header("Content-Type") != "application/octet-stream") {
          responseText = "Use the firmware upload form.";
          break;
        }
        if (!Update.begin(static_cast<size_t>(length), U_FLASH)) {
          responseCode = 500;
          responseText = "Could not start the update. Restart the controller and retry.";
          break;
        }
        responseCode = 100;
        break;
      }
      case RAW_WRITE:
        if (responseCode != 100) {
          break;
        }
        if (chunk.totalSize == chunk.currentSize && chunk.buf[0] != 0xe9) {
          Update.abort();
          responseCode = 400;
          responseText = "This is not an ESP32 application image. Use the -ota.bin file.";
        } else if (Update.write(chunk.buf, chunk.currentSize) != chunk.currentSize) {
          Update.abort();
          responseCode = 500;
          responseText = "Firmware write failed. The previous firmware is still selected.";
        }
        break;
      case RAW_END:
        if (responseCode == 100) {
          if (Update.end()) {
            responseCode = 200;
            responseText = "Firmware installed. The guitar is restarting in Bluetooth mode.";
          } else {
            responseCode = 400;
            responseText = "Firmware validation failed. The previous firmware is still selected.";
          }
        }
        break;
      case RAW_ABORTED:
        if (Update.isRunning()) {
          Update.abort();
        }
        responseCode = 400;
        responseText = "Upload interrupted. Try again.";
        break;
    }
  });

  server.begin();
  const uint32_t startedAt = millis();
  while (millis() - startedAt < updateWindowMs) {
    server.handleClient();
    delay(2);
  }
  server.stop();
  ESP.restart();
}
}  // namespace

void restartInWifiUpdateMode() {
  rebootMode = updateFlag;
  ESP.restart();
}

void startWifiUpdateIfRequested(uint8_t startPin, uint8_t selectPin) {
  const auto resetReason = esp_reset_reason();
  const bool requestedByRestart = resetReason == ESP_RST_SW && rebootMode == updateFlag;
  rebootMode = 0;
  const bool requestedAtPowerOn = resetReason == ESP_RST_POWERON && startupChordHeld(startPin, selectPin);
  if (!requestedByRestart && !requestedAtPowerOn) {
    return;
  }

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(wifiName, wifiPassword, 1, false, 1)) {
    Serial.println("Could not start Wi-Fi update mode. Returning to Bluetooth.");
    WiFi.mode(WIFI_OFF);
    return;
  }
  Serial.printf("Update Wi-Fi: %s\nPassword: %s\nUpdate page: http://%s/\n",
                wifiName, wifiPassword, WiFi.softAPIP().toString().c_str());
  serveUpdate(randomHex() + randomHex());
}
