# RedOctane 95025 Bluetooth guitar

This mod turns a RedOctane 95025 wireless PlayStation 2 guitar into a Bluetooth LE gamepad. The ESP32 reads the original switches and the analog whammy bar.

## Hardware used

The wiring below is for the RedOctane guitar marked **Part No. 95025** and the pictured **38-pin ESP-WROOM-32 development board with Micro-USB**. Use the GPIO numbers in the wiring table when locating pins on the board. Other boards may lay out their headers differently.

<img src="docs/photos/redoctane-95025-label.jpg" width="390" alt="Guitar label showing RedOctane part number 95025">
<img src="docs/photos/esp-wroom-32-dev-board.jpg" width="390" alt="38-pin ESP-WROOM-32 development board showing the GPIO labels and Micro-USB port">

## Flash and test the bare ESP32

1. Download `redoctane-95025-usb.bin` from the [latest firmware release](../../releases/latest). The release also includes the Wi-Fi update image and checksums.
2. Close other programs using the serial port. In Chrome or Edge, open [ESPHome Web](https://web.esphome.io/), choose **Connect**, select the board's serial port, and then choose **Install** and the USB file. With an address-aware flasher, write the whole file at **`0x0000`**. The merged image installs the bootloader, partition table, and application. Flashing it can overwrite existing firmware and saved settings.
3. Connect the board to a PC with Micro-USB and pair **RedOctane 95025 BLE** in Windows Bluetooth settings.
4. Run `joy.cpl`, select the gamepad and open **Properties**. Briefly short **GPIO25** to **GND** on the bare board to test **Button 1**. Holding BOOT during reset puts the chip in flashing mode. If Windows still shows Button 10 after an update, remove the guitar from Bluetooth settings and pair it again.

## Wi-Fi settings and updates

1. Turn the guitar **off**. Hold **Start and Select** together, turn the guitar on, and keep holding for about one second. Both buttons must be wired to the ESP32 as listed below. For a bench test with the case open, tapping **BOOT three times quickly** while the ESP32 is running enters the same mode.
2. Join the **RedOctane-95025-Update** Wi-Fi network with password **`RedOctane`**. If you built with a custom password, use that password instead.
3. Open **http://192.168.4.1/**. Configure the controller there, or install **`redoctane-95025-ota.bin`** to update the firmware. Leave the guitar powered during the upload. After a successful upload the guitar starts in normal mode.

The setup hotspot times out after ten minutes. If you're upgrading from a build with a different hotspot password, use that build's password for the upload.

### Home Wi-Fi and Bluetooth

1. Open the setup hotspot page and enter your **2.4 GHz** Wi-Fi network name and password under **Home Wi-Fi**. Select **Save Wi-Fi**. The page generates a separate settings password if you leave that field blank the first time.
2. Note the settings password and select **Restart guitar**. The guitar starts Bluetooth and attempts to join the saved Wi-Fi network while it is powered. It retries if the network is unavailable.
3. On your home network, open [redoctane-95025.local](http://redoctane-95025.local/), or look up the IP address for `redoctane-95025` in your router's device list. Sign in as **`guitar`** with the settings password. Calibration, controller settings, and firmware uploads are available there.

Wi-Fi credentials are saved on the ESP32. To change them, re-enter the setup hotspot with **Start + Select** at power-on. Browser updates preserve saved settings.

### Factory reset

With the guitar powered off, hold **Start + Select + Green (Button 1)**, apply power, and keep all three held for at least **five seconds**. The guitar clears its saved home Wi-Fi credentials, settings password, whammy calibration, dead zone, strum direction setting, and Bluetooth pairings. It then restarts in the setup hotspot.

Join **RedOctane-95025-Update** to set up Wi-Fi and recalibrate the whammy. If Windows still lists the old Bluetooth pairing, remove it and pair the guitar again.

## Wire the guitar

We kept the stock main board in place because it holds the two strum switches. The new leads are soldered to the control connections on the stock board and routed to the ESP32. We soldered all the control grounds together and connected them to an ESP32 `GND` pin. Each button or strum switch pulls its assigned GPIO to that common ground when pressed. Verify the pads and switch directions with a multimeter before soldering.

<img src="docs/photos/stock-board-strum-side.jpg" width="300" alt="Front of the stock board showing both strum switches and the blue radio module">
<img src="docs/photos/stock-board-solder-side.jpg" width="300" alt="Solder side of the stock board showing the ribbon connection points and Start, Select, and ground labels">

| Guitar control | ESP32 pin | Bluetooth report |
| --- | --- | --- |
| Green | GPIO25 | Button 1 |
| Red | GPIO26 | Button 2 |
| Yellow | GPIO27 | Button 3 |
| Blue | GPIO32 | Button 4 |
| Orange | GPIO33 | Button 5 |
| Strum up | GPIO18 | Button 6 |
| Strum down | GPIO19 | Button 7 |
| Start | GPIO21 | Button 8 |
| Select | GPIO22 | Button 9 |
| Whammy wiper (`LY`) | GPIO34 | Z axis |
| Whammy supply (`VDD L`) | `3V3` | |
| Whammy and switch returns | `GND` | |

The ESP32's **3.3 V** rail powers the whammy potentiometer. Its `LY` wiper goes to `GPIO34`, and its ground joins the switch grounds. The original radio module is still physically attached. With the control grounds rewired and the original battery wiring removed, the stock PS2 dongle is unlikely to work.

<img src="docs/photos/esp32-wiring.jpg" width="340" alt="New wires soldered to the stock board and routed to the ESP32 in the guitar body">

## Fit the case and power the guitar

We hot-glued some of the soldered wires to the stock board for strain relief. We trimmed two plastic posts inside the back shell so it could close with the glue and wires in place.

<img src="docs/photos/hot-glue-strain-relief.jpg" width="310" alt="Open guitar showing hot glue securing the added wiring and the mounted ESP32">
<img src="docs/photos/trimmed-case-posts.jpg" width="310" alt="Two trimmed plastic posts inside the rear shell">

We removed the stock AAA battery box wiring. The pictured build is powered through the ESP32's Micro-USB port. A rechargeable lithium battery setup is still being evaluated.

## Calibrate and play

Calibrate the whammy from the Wi-Fi page with the case closed.

1. Leave the bar at rest and select **Capture released**.
2. Hold the bar fully pressed and select **Capture fully pressed**. The live ADC reading should move between the two positions.
3. Set the **whammy dead zone** and select **Save settings**. The default is **3%** of calibrated travel at the released end, adjustable from **0–30%**. Movement past that point is scaled so full travel still reaches 100%.
4. Select **Restart guitar** to apply the saved settings. The page also has a **Swap strum up and down** setting.

The Z axis stays at zero until a calibration is saved.

In Clone Hero, map all five frets, both strum directions, Start, Select, and the Z axis. Select can also be used for Star Power.

## Firmware builds and releases

GitHub Actions builds both images on pushes to `main` and on manual runs. Successful builds of `main` publish the USB and Wi-Fi images and `SHA256SUMS` directly to [Releases](../../releases). The workflow also keeps a downloadable build artifact.

Release tags use `YYYY.MM.NN` based on the date the build was triggered in the Edmonton time zone. Each month starts at `.00` and counts up for new releases, for example `2026.12.00` and `2026.12.01`. Rerunning a build that already has a release reuses its version.

## Build locally

With Arduino CLI 1.6.0 installed, run `bash build.sh --install` under Linux. The build writes both images and their SHA-256 checksums to `dist/`. Later builds can use `bash build.sh` with the dependencies already installed.

To build with a custom hotspot password, set `GUITAR_UPDATE_PASSWORD` in the build environment to 8–63 letters or digits. The running firmware determines the password.
