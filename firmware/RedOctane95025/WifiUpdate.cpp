#include "WifiUpdate.h"
#include "ControllerSettings.h"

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
<title>RedOctane 95025 settings</title>
<style>
body{font:1rem system-ui,sans-serif;color:#201d1c;max-width:36rem;margin:2rem auto;padding:0 1rem}
h1{font-size:1.6rem}h2{font-size:1.15rem}section{border-top:1px solid #ddd;padding:.5rem 0}
button{margin:.35rem .25rem .35rem 0;padding:.5rem .7rem;cursor:pointer}
button:disabled{cursor:default}input[type=number]{width:4.5rem}output{font-variant-numeric:tabular-nums}
</style>
<h1>RedOctane 95025</h1>
<section>
  <h2>Whammy calibration</h2>
  <p>Release the bar and capture its resting position. Then hold it fully pressed and capture the other end.</p>
  <p>Live reading <output id="raw">—</output> / 4095</p>
  <button id="capture-rest" type="button">Capture released</button> <output id="rest">—</output><br>
  <button id="capture-full" type="button">Capture fully pressed</button> <output id="full">—</output>
</section>
<section>
  <h2>Controller settings</h2>
  <form id="settings">
    <p><label for="dead-zone">Whammy dead zone at rest (%)</label>
    <input id="dead-zone" type="number" min="0" max="30" step="1" required></p>
    <p><label><input id="reverse-strum" type="checkbox"> Swap strum up and down</label></p>
    <button id="save" disabled>Save settings</button>
    <button id="restart" type="button">Restart in Bluetooth mode</button>
  </form>
</section>
<section>
  <h2>Firmware update</h2>
  <form id="update">
    <label for="firmware">Choose the firmware file ending in <code>-ota.bin</code>.</label>
    <p><input id="firmware" type="file" accept=".bin" required></p>
    <button id="upload">Install firmware</button>
  </form>
</section>
<p id="status" role="status"></p>
<script>
const token = ")HTML";
  page += token;
  page += R"HTML(";
const el = id => document.getElementById(id);
const headers = {'X-Update-Token': token};
const message = text => { el('status').textContent = text; };
let released = null;
let pressed = null;
let busy = false;
let polling = false;
let loaded = false;

async function request(path, options = {}) {
  const response = await fetch(path, {...options, headers: {...headers, ...options.headers}});
  if (!response.ok) throw new Error(await response.text());
  return response;
}

async function readWhammy() {
  const {adc} = await (await request('/whammy')).json();
  el('raw').textContent = adc;
  return adc;
}

function displayEndpoints() {
  el('rest').textContent = released ?? '—';
  el('full').textContent = pressed ?? '—';
}

function setBusy(value) {
  busy = value;
  for (const id of ['capture-rest','capture-full','save','restart','upload']) {
    el(id).disabled = value || (!loaded && ['capture-rest','capture-full','save'].includes(id));
  }
}

async function capture(rest) {
  if (busy || !loaded) return;
  setBusy(true);
  try {
    const adc = await readWhammy();
    if (rest) released = adc;
    else pressed = adc;
    displayEndpoints();
    message('Position captured. Save settings to apply it.');
  } catch (error) {
    message(error.message);
  } finally {
    setBusy(false);
  }
}

el('capture-rest').onclick = () => capture(true);
el('capture-full').onclick = () => capture(false);
el('settings').addEventListener('submit', async event => {
  event.preventDefault();
  if (busy || !loaded) return;
  if ((released === null) !== (pressed === null)) {
    message('Capture both whammy positions before saving.');
    return;
  }
  setBusy(true);
  try {
    const body = new URLSearchParams({
      released: released ?? 0, pressed: pressed ?? 0,
      deadZone: el('dead-zone').value, reverseStrum: el('reverse-strum').checked ? '1' : '0'
    });
    const response = await request('/settings', {method:'POST', body});
    message(await response.text());
  } catch (error) {
    message(error.message);
  } finally {
    setBusy(false);
  }
});

el('restart').onclick = async () => {
  if (busy) return;
  setBusy(true);
  try {
    message(await (await request('/restart', {method:'POST'})).text());
  } catch (error) {
    message(error.message);
    setBusy(false);
  }
};

el('update').addEventListener('submit', async event => {
  event.preventDefault();
  if (busy) return;
  const file = el('firmware').files[0];
  if (!file.name.toLowerCase().endsWith('-ota.bin')) {
    message('Choose the file ending in -ota.bin.');
    return;
  }
  setBusy(true);
  message('Uploading. Keep the guitar powered.');
  try {
    const response = await request('/update', {
      method: 'POST',
      headers: {'Content-Type': 'application/octet-stream'},
      body: file
    });
    message(await response.text());
  } catch (error) {
    message(error.message);
    setBusy(false);
  }
});

setBusy(false);
(async () => {
  try {
    const settings = await (await request('/settings')).json();
    if (settings.calibrated) {
      released = settings.released;
      pressed = settings.pressed;
    }
    displayEndpoints();
    el('dead-zone').value = settings.deadZone;
    el('reverse-strum').checked = settings.reverseStrum;
    loaded = true;
    setBusy(busy);
  } catch (error) {
    message(error.message);
  }
})();

setInterval(async () => {
  if (busy || polling || document.hidden) return;
  polling = true;
  try {
    await readWhammy();
  } catch {
    el('raw').textContent = '—';
  } finally {
    polling = false;
  }
}, 300);
</script>
</html>)HTML";
  return page;
}

bool readInteger(const String& value, int limit, int& result) {
  if (value.isEmpty() || value.length() > 4) {
    return false;
  }
  for (char ch : value) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  result = value.toInt();
  return result <= limit;
}

int sampleWhammy() {
  constexpr int samples = 16;
  int sum = 0;
  for (int i = 0; i < samples; ++i) {
    sum += analogRead(whammyPin);
  }
  return (sum + samples / 2) / samples;
}

void serveUpdate(const String& token, ControllerSettings& settings) {
  WebServer server(80);
  const char* headers[] = {"Content-Length", "Content-Type", "X-Update-Token"};
  server.collectHeaders(headers, sizeof(headers) / sizeof(headers[0]));
  int responseCode = 400;
  const char* responseText = "Choose an ESP32 application file ending in -ota.bin.";

  server.on("/", HTTP_GET, [&] {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html", updatePage(token));
  });
  auto authorized = [&] {
    if (server.header("X-Update-Token") == token) {
      return true;
    }
    server.send(403, "text/plain", "Reload the update page and try again.");
    return false;
  };
  auto restartBluetooth = [&] {
    delay(1000);
    ESP.restart();
  };
  server.on("/whammy", HTTP_GET, [&] {
    if (!authorized()) return;
    char json[24];
    snprintf(json, sizeof(json), "{\"adc\":%d}", sampleWhammy());
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
  });
  server.on("/settings", HTTP_GET, [&] {
    if (!authorized()) return;
    char json[120];
    snprintf(json, sizeof(json),
             "{\"released\":%u,\"pressed\":%u,\"calibrated\":%s,\"deadZone\":%u,\"reverseStrum\":%s}",
             settings.releasedAdc, settings.pressedAdc, settings.whammyCalibrated() ? "true" : "false",
             settings.deadZonePercent, settings.reverseStrum ? "true" : "false");
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
  });
  server.on("/settings", HTTP_POST, [&] {
    if (!authorized()) return;
    int released, pressed, deadZone, reverseStrum;
    if (!readInteger(server.arg("released"), whammyAdcMaximum, released) ||
        !readInteger(server.arg("pressed"), whammyAdcMaximum, pressed) ||
        !readInteger(server.arg("deadZone"), maximumDeadZonePercent, deadZone) ||
        !readInteger(server.arg("reverseStrum"), 1, reverseStrum)) {
      server.send(400, "text/plain", "Invalid controller settings.");
      return;
    }
    ControllerSettings next;
    next.releasedAdc = released;
    next.pressedAdc = pressed;
    next.deadZonePercent = deadZone;
    next.reverseStrum = reverseStrum;
    const bool hasEndpoints = released != 0 || pressed != 0;
    if ((hasEndpoints || settings.whammyCalibrated()) && !next.whammyCalibrated()) {
      server.send(400, "text/plain", "Capture the whammy released and fully pressed.");
      return;
    }
    if (!saveControllerSettings(next)) {
      server.send(500, "text/plain", "Settings could not be saved. Try again.");
      return;
    }
    settings = next;
    server.send(200, "text/plain", "Settings saved. Restart in Bluetooth mode to play.");
  });
  server.on("/restart", HTTP_POST, [&] {
    if (!authorized()) return;
    server.send(200, "text/plain", "Restarting in Bluetooth mode.");
    restartBluetooth();
  });
  server.on("/update", HTTP_POST, [&] {
    server.send(responseCode, "text/plain", responseText);
    if (responseCode == 200) {
      restartBluetooth();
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

void startWifiUpdateIfRequested(uint8_t startPin, uint8_t selectPin, ControllerSettings& settings) {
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
  serveUpdate(randomHex() + randomHex(), settings);
}
