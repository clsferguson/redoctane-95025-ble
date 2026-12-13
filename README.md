# RedOctane 95025 Bluetooth guitar

This firmware turns the original ESP-WROOM-32 dev board into a Bluetooth LE gamepad for a RedOctane 95025 guitar. It uses GPIO inputs for buttons and one analog axis for the whammy.

## Flash and test the bare ESP32

1. In GitHub Actions, open the latest successful **Build ESP32 firmware** run and download its **redoctane-95025-esp32** artifact.
2. Extract `redoctane-95025-usb.bin`. Close other programs using the serial port. In Chrome or Edge, open [ESPHome Web](https://web.esphome.io/), choose **Connect**, select the board's serial port, and then choose **Install** and the USB file. With an address-aware flasher, write the whole file at **`0x0000`**. The merged image installs the bootloader, partition table, and application. Flashing it can overwrite existing firmware and saved settings.
3. Connect the board to a PC with Micro-USB and pair **RedOctane 95025 BLE** in Windows Bluetooth settings.
4. Run `joy.cpl`, select the gamepad and open **Properties**. Tap **BOOT** while the firmware is running and confirm that button **10** lights up. Holding BOOT during reset puts the chip in flashing mode.

The target is **ESP32 Dev Module**, with **4 MB flash** and **DIO** mode.

If the old ESPHome Flasher reports `magic byte=FF, should be E9`, open ESPHome Web instead. The USB image starts with padding so that the bootloader lands at `0x1000`. On Windows, you can also install Espressif esptool and run these commands in the directory containing the file, using the COM port shown for your board.

```powershell
py -m pip install esptool
py -m esptool --chip esp32 --port COM4 write-flash 0x0000 redoctane-95025-usb.bin
```

## Wi-Fi settings and updates

1. Turn the guitar **off**. Hold **Start and Select** together, turn the guitar on, and keep holding for about one second. Both buttons must be wired to the ESP32 as listed below. For a bench test with the case open, tapping **BOOT three times quickly** while the ESP32 is running enters the same mode.
2. Join the **RedOctane-95025-Update** Wi-Fi network with password **`RedOctane`**. If you built with a custom password, use that password instead.
3. Open **http://192.168.4.1/**. Configure the controller there, or install **`redoctane-95025-ota.bin`** to update the firmware. Leave the guitar powered during the upload. After a successful upload the guitar restarts in Bluetooth mode.

Wi-Fi mode times out after ten minutes. Powering on with the buttons released starts Bluetooth mode. Browser updates preserve the saved controller settings. If you're upgrading from a build with a different hotspot password, use the old password for that upload. The new password takes effect the next time you enter Wi-Fi mode.

## Wire the guitar

Keep the strum switches mounted on the stock board and electrically isolate their contacts from the original signal circuitry. Each switch closes its GPIO to ESP32 ground. Isolate the fret ribbon and all three whammy leads from the stock electronics before connecting them. Confirm the wire order and switch directions with a multimeter.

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

Power the ESP32 through Micro-USB or from a regulated 5 V supply on its verified 5 V input. Use the ESP32's **3.3 V** rail for the whammy.

Calibrate the whammy from the Wi-Fi page with the case closed.

1. Leave the bar at rest and select **Capture released**.
2. Hold the bar fully pressed and select **Capture fully pressed**. The live ADC reading should move between the two positions.
3. Set the **whammy dead zone** and select **Save settings**. The default is **3%** of calibrated travel at the released end, adjustable from **0–30%**. Movement past that point is scaled so full travel still reaches 100%.
4. Select **Restart in Bluetooth mode** to use the saved settings. The page also has a **Swap strum up and down** setting.

The Z axis stays at zero until a calibration is saved.

In Clone Hero, map all five frets, both strum directions, Start, Select, and the Z axis. Select can also be used for Star Power.

## Build locally

With Arduino CLI 1.6.0 installed, run `bash build.sh --install` under Linux. The build writes both images and their SHA-256 checksums to `dist/`. Later builds can use `bash build.sh` with the dependencies already installed.

To build with a custom hotspot password, set `GUITAR_UPDATE_PASSWORD` in the build environment to 8–63 letters or digits. The running firmware determines the password.
