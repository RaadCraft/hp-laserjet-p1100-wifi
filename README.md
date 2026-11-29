<h1 align="center">🖨️ Wi-Fi Print Server for the HP LaserJet Pro P1102 / P1100 Series</h1>

<p align="center">
  Turn a USB-only <strong>HP LaserJet Pro P1102</strong> into a <strong>wireless network printer</strong>
  with a low-cost ESP32-S3 board on its USB port. An always-on CUPS server, on Home Assistant
  or any Linux machine, prepares each job. Other P1100 series models may work too
  (see <a href="#supported-printers">Supported printers</a>).
</p>

<p align="center">
  <img src="https://img.shields.io/badge/HP-LaserJet_Pro_P1100_series-0096D6?style=flat-square&amp;logo=hp&amp;logoColor=white" alt="HP LaserJet Pro P1100 series" />
  <img src="https://img.shields.io/badge/ESP32--S3-USB_Host-E7352C?style=flat-square&amp;logo=espressif&amp;logoColor=white" alt="ESP32-S3 USB host" />
  <img src="https://img.shields.io/badge/Arduino-esp32_core_4.0-00878F?style=flat-square&amp;logo=arduino&amp;logoColor=white" alt="Arduino esp32 core 4.0" />
  <img src="https://img.shields.io/badge/CUPS-foo2zjs-3D8FD1?style=flat-square&amp;logo=linux&amp;logoColor=white" alt="CUPS with foo2zjs" />
  <img src="https://img.shields.io/badge/AirPrint-via_CUPS-000000?style=flat-square&amp;logo=apple&amp;logoColor=white" alt="AirPrint via CUPS" />
  <img src="https://img.shields.io/badge/Home_Assistant-CUPS_app-18BCF2?style=flat-square&amp;logo=homeassistant&amp;logoColor=white" alt="Home Assistant CUPS app" />
  <img src="https://img.shields.io/badge/Version-1.0.0-42B8E3?style=flat-square" alt="Version 1.0.0" />
  <img src="https://img.shields.io/badge/License-MIT-34A853?style=flat-square" alt="MIT license" />
</p>

<p align="center">
  🍏 iPhone, iPad &amp; Mac (AirPrint) · 🤖 Android · 🪟 Windows · 🐧 Linux · 🏠 Home Assistant
</p>

> 🧪 **Project status:** the firmware builds cleanly. Hardware testing is in progress (see [Testing](#testing)).

> Not affiliated with or endorsed by HP Inc. "HP" and "LaserJet" are trademarks of HP Inc.

## Contents

- [How it works](#how-it-works)
- [Highlights](#highlights)
- [Supported printers](#supported-printers)
- [What you need](#what-you-need)
- [Setup](#setup)
- [Daily use](#daily-use)
- [Troubleshooting](#troubleshooting)
- [Good to know](#good-to-know)
- [For developers](#for-developers)
- [Credits](#credits)
- [License](#license)

## How it works

```
iPhone / Mac / Android / Windows / Linux ──IPP──▶ CUPS + foo2zjs ──socket://…:9100──▶ ESP32-S3 ──USB──▶ HP LaserJet P1100 series
```

1. Your phone or computer sends the document to a shared printer queue on the CUPS server, over AirPrint or IPP.
2. CUPS converts each page into the printer's own format with the **foo2zjs** driver.
3. CUPS sends the converted job over Wi-Fi to the ESP32-S3 on port 9100, the same way it talks to an HP JetDirect print server.
4. The ESP32-S3 passes the bytes to the printer through its USB port.

**Why you need a CUPS server:** P1100 series printers are host-based (GDI / ZjStream). They can't read PDF, PostScript or PCL, so a computer has to render every page for them. The ESP32-S3 is far too small for that job and only forwards bytes. The CUPS server has to be on whenever you want to print.

## Highlights

- 📡 **Network printing for a USB-only printer:** the board works like an HP JetDirect print server (raw socket on port 9100).
- 🍏 **Every device can print:** iPhone, iPad, Mac, Android, Windows and Linux use the shared CUPS queue over AirPrint / IPP.
- 📄 **Paper out or jammed?** The job waits as long as the printer needs and carries on once you fix it.
- 🛑 **Printer switched off?** The board stops accepting jobs, and CUPS keeps retrying until the printer is back.
- 🔌 **Cable pulled mid-job?** The rest of that job is thrown away instead of printing as garbage. CUPS prints the job again if it was still sending it (see [Good to know](#good-to-know)).
- 🌐 **Status page** at `http://printserver.local` with printer state, live job progress and job counters.
- 🔁 **Recovers on its own** after a power cut, even when the router starts up slower than the board.
- 🔐 **Password-protected** setup network and firmware updates over Wi-Fi.
- 💡 **RGB status LED** for ready, printing, paused and no printer.

## Supported printers

**Tested** means a page has printed through this board. No model has reached that yet.

| Model | Status with this board | Notes |
|---|---|---|
| 🖨️ HP LaserJet Pro P1102 (also sold as LaserJet Professional P1102) | 🧪 Untested: main target, first print pending | The development printer. It needs no firmware upload at power-on: HPLIP's model database sets `fw-download=False` for it. See [Testing](#testing). |
| 🖨️ HP LaserJet Pro P1102s, P1106, P1107, P1108, P1109 | ⚠️ Untested | HPLIP lists the P1102s under the P1102's own entry and puts the others in the same printer class (`LJZjsMono`). None of them needs a firmware upload at power-on. If CUPS has no driver for your model, try the P1102 one. |
| 🖨️ HP LaserJet Pro P1102w, P1106w, P1107w, P1108w, P1109w | ⚠️ Untested | These have built-in Wi-Fi, so most owners don't need this board. |
| 🖨️ HP LaserJet 1022 | ⚠️ Untested | Not in the P1100 series. Neither foo2zjs nor HPLIP lists a firmware upload at power-on for it. Choose the 1022's own CUPS driver, not the P1102 one. |
| 🖨️ HP LaserJet 1000, 1005, 1018, 1020, P1005, P1006, P1007, P1008, P1505, Pro P1566 | ❌ Won't work from a cold start with the current firmware | They need a firmware upload every time they power on, and the board has no uploader. Sources: the [foo2zjs install notes](https://github.com/OpenPrinting/foo2zjs/blob/main-fixes/INSTALL.in), and HPLIP for the P1566. |
| 🖨️ Other USB printers that understand PCL or PostScript | ⚠️ Untested | Should work as a plain raw-socket bridge, because the firmware accepts any USB printer interface. |

The P1102 also wakes from Auto-Off by itself when a job arrives.

## What you need

| Item | Notes |
|---|---|
| 🧩 ESP32-S3 board with PSRAM | Developed on an **ESP32-S3-WROOM-1 N16R8** board with two USB-C ports, a common clone of Espressif's [ESP32-S3-DevKitC-1](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html). For other boards, see [Other ESP32-S3 boards](#other-esp32-s3-boards). |
| 🔗 USB cable | **USB-C (male) to USB-B (male)**, sold as a "USB-C printer cable". It must be a data cable; charge-only cables don't work. A USB-C OTG adapter plus the printer's normal USB cable works too. |
| 🔋 USB charger | Any 5 V phone charger to power the board. Plug it into the same power strip as the printer. |
| 💻 A computer | Windows, macOS or Linux, to flash the firmware the first time. |
| 🪟 Maybe a Windows PC, once | Only if the printer still has HP Smart Install switched on, as HP ships it. [Step 3](#step-3-connect-the-printer) shows how to tell. |
| 🏠 An always-on CUPS server | Home Assistant, or any Linux machine such as a Raspberry Pi. |
| 📶 2.4 GHz Wi-Fi | The ESP32-S3 has no 5 GHz radio. |

> 🚫 **Don't power the board from inside the printer.** Its low-voltage supply switches off in Auto-Off, and the area around the fuser gets far hotter than the module's 65 °C limit.

### Other ESP32-S3 boards

- 📘 **N16R8** means 16 MB flash and 8 MB Octal SPI PSRAM. Espressif's [ESP32-S3-WROOM-1 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf) lists every module variant. The build settings in this README assume exactly this module.
- 🧠 The board needs PSRAM for the 512 KB print buffer. Without PSRAM the firmware still runs, with a 16 KB buffer.
- ⚙️ Modules with Quad SPI PSRAM, such as N8R2 or N16R2, need `PSRAM=enabled` (**QSPI PSRAM** in the Arduino IDE). A module with less flash also needs a matching `FlashSize` and `PartitionScheme`.
- 🔌 Only the ESP32-S2, ESP32-S3 and ESP32-P4 have a USB host controller, and this firmware is written for the dual-core ESP32-S3. Its USB port is full-speed only (12 Mbit/s), which is plenty for a printer.
- 💡 The RGB LED sits on different pins on different boards; see [Status LED](#status-led).

## Setup

Do these steps in order.

1. [Flash the firmware](#step-1-flash-the-firmware)
2. [Connect the board to Wi-Fi](#step-2-connect-the-board-to-wi-fi)
3. [Connect the printer](#step-3-connect-the-printer)
4. [Add the printer to CUPS](#step-4-add-the-printer-to-cups)
5. [Print from your devices](#step-5-print-from-your-devices)

### Step 1: Flash the firmware

**Get the code.** Download this repository as a ZIP (green **Code** button → **Download ZIP**) and unpack it, or clone it with git. Run every command in this guide from that folder.

**The board's two USB-C ports.** Hold the board with the chip facing you and the ports at the bottom:

```
        chip side facing you
  ┌──────────────────────────────┐
  │         ESP32-S3 board       │
  │                              │
  └─────[USB]────────────[COM]───┘
          │                │
       printer    computer / charger
```

- ⬅️ **USB** (left) is the ESP32-S3's own USB port (GPIO19/20). The printer goes here.
- ➡️ **COM** (right) goes through a USB-to-serial chip. Use it to flash the firmware, read the serial log and power the board.

Most boards print these names next to the ports; trust those labels over this drawing. Espressif's [board guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html) calls them "ESP32-S3 USB Port" and "USB-to-UART Port" and has the full pinout. Header pins 19 and 20 carry the same USB data lines, so leave them unconnected.

**Set your passwords.** Copy `PrintServer/secrets.h.example` to `PrintServer/secrets.h` and change both values:

| Setting | Used for |
|---|---|
| `AP_PASSWORD` | The **PrintServer-Setup** Wi-Fi network you join in step 2. Use at least 8 characters, or that network won't start. |
| `OTA_PASSWORD` | Firmware updates over Wi-Fi. |

Git ignores `secrets.h`, so your passwords stay out of the repository.

#### Option A: arduino-cli

Install [arduino-cli](https://arduino.github.io/arduino-cli/) and the Espressif core (4.0.0 is the tested version):

```sh
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@4.0.0
```

Connect the board's **COM** port to your computer and find its port name, then build and flash:

```sh
arduino-cli board list   # Linux: /dev/ttyUSB0 or /dev/ttyACM0, macOS: /dev/cu.usbserial-…, Windows: COM3

FQBN="esp32:esp32:esp32s3:USBMode=default,CDCOnBoot=default,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,UploadMode=default"
arduino-cli compile --fqbn "$FQBN" -e PrintServer
arduino-cli upload  --fqbn "$FQBN" -p /dev/ttyACM0 PrintServer
arduino-cli monitor -p /dev/ttyACM0 -c baudrate=115200
```

Replace `/dev/ttyACM0` with your port. On Windows (PowerShell), write the FQBN line as `$FQBN = "esp32:esp32:esp32s3:…"`. The `-e` option also saves the `.bin` files in `PrintServer/build/`.

#### Option B: Arduino IDE

1. Add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` under **File → Preferences → Additional boards manager URLs**. Then install **esp32 by Espressif Systems**, version 4.0.0, from the Boards Manager.
2. Open `PrintServer/PrintServer.ino`.
3. Set the **Tools** menu as in the table below, pick the board's **COM** port under **Tools → Port**, and click **Upload**.
4. Open **Tools → Serial Monitor** at 115200 baud.

| Tools menu | Setting |
|---|---|
| Board | ESP32S3 Dev Module |
| USB Mode | **USB-OTG (TinyUSB)** |
| USB CDC On Boot | Disabled |
| PSRAM | OPI PSRAM |
| Flash Size | 16MB (128Mb) |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| Upload Mode | UART0 / Hardware CDC |

> ⚠️ **USB Mode must be USB-OTG (TinyUSB)**, not the IDE's default **Hardware CDC and JTAG**. The upstream project reports that USB host doesn't work in the default mode. The firmware never starts the TinyUSB device stack, so the printer port stays free for USB host. Keep **USB CDC On Boot** disabled for the same reason: it would start that stack.

✅ The LED turns blue, and the serial log shows lines like these:

```
=== P1100 Wi-Fi Print Server 1.0.0 ===
[Print] 512 KB stream buffer ready
[USB] Host ready, waiting for a printer
[WiFi] Setup AP 'PrintServer-Setup' started (password in secrets.h)
```

If the log says `PSRAM not available, using a 16 KB internal buffer` instead, the PSRAM setting doesn't match your board (see [Other ESP32-S3 boards](#other-esp32-s3-boards)). If the LED stays dark while the log looks right, your board probably drives its LED from another pin (see [Status LED](#status-led)); everything else still works. For upload problems, see [Troubleshooting](#troubleshooting).

### Step 2: Connect the board to Wi-Fi

1. Power the board through its **COM** port, from your computer or a charger.
2. On your phone or laptop, join the Wi-Fi network **PrintServer-Setup** with your `AP_PASSWORD`.
3. Open `http://192.168.4.1`.
4. Tap **Scan**, pick your **2.4 GHz** network, enter its password and tap **Connect**.
5. The page shows the board's new IP address. Write it down. About 10 seconds later the setup network closes, and your phone goes back to your normal Wi-Fi.
6. In your router, reserve that IP address for the board so it never changes. CUPS will use it.

✅ The LED turns amber (Wi-Fi connected, no printer yet). The status page opens at `http://printserver.local`, or at the board's IP address on devices that can't open `.local` names.

If the connection fails, the page says so, nothing is saved and the setup network stays up. Check the password and try again. Hidden networks don't appear in the scan, so the board can't join them.

### Step 3: Connect the printer

1. Connect the printer cable to the board's **USB** port and to the printer.
2. Switch the printer on.

✅ Within a few seconds the LED turns green. The status page shows **Ready**, the printer model and "Port 9100: accepting jobs". The serial log shows `New device detected`, then `Printer ready`.

If that doesn't happen, the serial log tells you why:

- 🔴 `Only a mass-storage interface found`: the printer is in HP Smart Install mode, as HP ships it. [Turn Smart Install off](#turn-off-hp-smart-install) once.
- 🔴 `Interface claim failed`: unplug the printer cable and plug it in again.
- 🟠 No `New device detected` at all (LED stays amber): check that the printer is on and that a data cable sits in the **USB** port, not **COM**. If it still isn't found, the printer is probably waiting for 5 V from the board (see [below](#printer-not-detected-supply-5-v-on-the-usb-port)).

#### Turn off HP Smart Install

With Smart Install on, the P1102 shows up over USB as a CD-ROM drive instead of a printer, and the board can't print to that. You need a Windows PC once; the printer remembers the setting.

1. On the Windows PC, download HP's full driver package for the **HP LaserJet Pro P1100 / P1560 / P1600** series.
2. Connect the printer to the PC with its normal USB cable.
3. Run `SIUtility.exe` from the package's `UTIL` folder.
4. Disable Smart Install for the PC first, then for the printer.
5. Connect the printer to the board again.

#### Printer not detected? Supply 5 V on the USB port

A USB host has to supply 5 V on the cable's VBUS line, and many printers wait for it before they connect. On many dual USB-C boards, a diode stops 5 V from leaving the **USB** port.

1. Check whether your board has a way around that diode. Many dual USB-C clones have a solder pad labelled **USB-OTG** on the back, just above the USB connectors; bridging it feeds 5 V out of the **USB** port. If your board has no such pad, check its schematic before changing anything. These steps only cover boards with the pad.
2. Read this warning before you solder:

   > ⚠️ **Warning:** once the pad is bridged, never plug the board's **USB** port into a computer, because both sides would drive 5 V. Remove the bridge to use the port that way again. Flashing and updates through **COM** are not affected.

3. Unplug both USB cables from the board.
4. Bridge the **USB-OTG** pad with a blob of solder.
5. Reconnect power to **COM** and the printer to **USB**.

✅ The serial log shows `New device detected` when the printer is switched on.

### Step 4: Add the printer to CUPS

#### Get a CUPS server

**🏠 Option A: Home Assistant.** The [CUPS Print Server](https://github.com/niallr/ha-cups-addon) app runs CUPS with foo2zjs on Home Assistant OS. (Home Assistant calls add-ons "apps" since release 2026.2.)

1. Add the repository and install the app.
2. **Change the default admin login (`print` / `print`) before starting it.**
3. Open the CUPS admin page at `http://<home-assistant-ip>:631`. The sidebar entry is only a landing page.
4. Exclude the app from automatic backups. Home Assistant builds the image locally, so every backup would otherwise grow by about 200 MB.

The app rewrites `cupsd.conf` from a template on every start, so manual edits to it are lost. Printers you add persist.

> 🔐 **Security:** the template sets `DefaultEncryption Never` and `Allow all`, so the admin password crosses the network unencrypted. Keep port 631 on the LAN only; do not forward it on your router.

**🐧 Option B: any Linux machine.** Install CUPS and foo2zjs, for example `dnf install cups foo2zjs` or `apt install cups printer-driver-foo2zjs`. A fresh CUPS only accepts connections from the machine itself, so:

1. Open the CUPS admin page at `http://localhost:631` on that machine. To manage CUPS from another computer instead, run `sudo cupsctl --remote-admin`.
2. Turn on sharing: tick **Share printers connected to this system** under **Administration**, or run `sudo cupsctl --share-printers`.
3. Keep `avahi-daemon` running. iPhones, Macs and Android phones find shared printers through it.

#### Add the printer

In the CUPS admin page, go to **Administration → Add Printer** and use these settings:

| Setting | Value | Why |
|---|---|---|
| Connection | **AppSocket / HP JetDirect**: `socket://<board-ip>:9100` | The IP address you reserved in step 2 |
| Driver | **HP LaserJet Pro P1102 Foomatic/foo2zjs-z2** | Renders pages in the P1102's own format. For another model, see [Supported printers](#supported-printers) |
| Share this printer | ✅ | Lets phones and other computers use the queue |
| Error Policy | `retry-job` (under **Set Default Options → Policies**) | Prints a job again if sending it failed |

📌 Use the IP address rather than `printserver.local`, because some CUPS containers can't resolve `.local` names.

✅ Open the new printer in CUPS and choose **Maintenance → Print Test Page**. The LED blinks cyan while the job runs, a page comes out, and the serial log ends with `Job done`.

### Step 5: Print from your devices

Every device prints to the CUPS queue, never straight to the board: the board passes bytes through unchanged, and the printer only understands what foo2zjs produces. The board doesn't announce port 9100 on the network, so devices only find the CUPS queue.

- 🍏 **iPhone / iPad:** the shared queue appears in the AirPrint printer list when the CUPS server advertises it over mDNS (Bonjour).
- 🍏 **Mac:** System Settings → Printers & Scanners → Add Printer. The queue shows up under the default tab; choose **AirPrint** as the driver. Don't add the board's port 9100 directly, because macOS has no P1100 series driver that works over a raw socket.
- 🤖 **Android:** the default print service finds the same queue over IPP / Mopria.
- 🪟 **Windows:** Add a printer → "The printer that I want isn't listed" → **Select a shared printer by name** → `http://<cups-host>:631/printers/<queue-name>`. Choose the "Microsoft IPP Class Driver" or a generic PostScript driver.
- 🐧 **Linux:** the queue usually appears on its own. If not, add `ipp://<cups-host>:631/printers/<queue-name>` with the IPP Everywhere driver.

## Daily use

### Status LED

The LED is a WS2812 RGB LED. The firmware drives GPIO48 (`STATUS_RGB_PIN` in `config.h`), as on many clone boards and the first version of Espressif's DevKitC-1. The DevKitC-1 v1.1 uses GPIO38 instead, so set `STATUS_RGB_PIN` to `38` for that board. Some clones only connect the LED after the `RGB` solder pad is bridged. The LED only mirrors what the status page and serial log already show.

| LED | Meaning |
|---|---|
| ![](https://img.shields.io/badge/-%20%20-0000FF?style=flat-square) Blue | Setup network active, or no Wi-Fi |
| ![](https://img.shields.io/badge/-%20%20-FF6000?style=flat-square) Amber | Wi-Fi connected, no printer |
| ![](https://img.shields.io/badge/-%20%20-FF0000?style=flat-square) Red | USB device attached but unusable (HP Smart Install still on?) |
| ![](https://img.shields.io/badge/-%20%20-00FF00?style=flat-square) Green | Ready to print |
| ![](https://img.shields.io/badge/-%20%20-00FFFF?style=flat-square) Cyan, blinking | Printing |
| ![](https://img.shields.io/badge/-%20%20-A000FF?style=flat-square) Purple, blinking | Printer paused (paper out, jam, door open) |

### Status page

Open `http://printserver.local`, or the board's IP address. The page refreshes every 2 seconds:

- 🖨️ **Printer:** status (Ready, Paused, No printer), model, whether port 9100 accepts jobs, and the progress of the current job (KB received and KB sent to the printer).
- 📶 **Wi-Fi:** network name, IP address and signal strength. In setup mode, this is also where you pick a network.
- ⚙️ **System:** uptime, free memory, **Jobs completed**, **Jobs incomplete** and a **Restart** button.
- 🧾 **CUPS setup:** the device URI and driver to enter in CUPS.

The same data is available as JSON at `http://printserver.local/api/status`, for example for a Home Assistant REST sensor.

### Firmware updates over Wi-Fi

After the first flash over USB, you can update the board over Wi-Fi with the `OTA_PASSWORD` from `secrets.h`. The board restarts at the end, so update while nothing is printing.

- **Arduino IDE:** under **Tools → Port**, pick the network port that shows the board's IP address, click **Upload** and enter the password.
- **arduino-cli:** `arduino-cli board list` shows the board as a network port with its IP address. With `FQBN` set as in step 1, run:

  ```sh
  arduino-cli compile --fqbn "$FQBN" -e PrintServer
  arduino-cli upload  --fqbn "$FQBN" -p <board-ip> PrintServer
  ```

  It asks for the password.

If the board doesn't show up as a network port (some networks block mDNS), send the file with Espressif's `espota.py`. It also asks for the password:

```sh
python3 ~/.arduino15/packages/esp32/hardware/esp32/4.0.0/tools/espota.py \
  -i <board-ip> -f PrintServer/build/esp32.esp32.esp32s3/PrintServer.ino.bin
```

On macOS the folder starts at `~/Library/Arduino15` instead of `~/.arduino15`.

### Changing Wi-Fi networks

Wi-Fi settings only work from the setup network, never from your home network. The board opens **PrintServer-Setup** at power-on whenever it can't join its saved network.

- 🔁 **New router or new Wi-Fi password:** power-cycle the board. It can't join the old network, so it opens the setup network. Then follow [step 2](#step-2-connect-the-board-to-wi-fi).
- 🔀 **Moving to another network while the old one still works:**
  1. Switch the old network off.
  2. Power-cycle the board.
  3. Join the new network from the setup page, as in [step 2](#step-2-connect-the-board-to-wi-fi).
  4. Switch the old network back on.
- 🧹 **Can't switch the old network off:** flash the firmware again with the flash erased first. Add `,EraseFlash=all` to `FQBN`, or set **Tools → Erase All Flash Before Sketch Upload** to **Enabled** in the Arduino IDE. This deletes the saved network.

## Troubleshooting

| Problem | What to do |
|---|---|
| Upload fails, or "permission denied" on the port | Use the **COM** port and a data cable, and close any open serial monitor. On Linux, add yourself to the `dialout` group (`sudo usermod -aG dialout $USER`) and log in again. If it still fails, hold **BOOT**, tap **RST**, release **BOOT** and upload again. |
| No COM port appears on Windows | Install the driver for the board's USB-to-serial chip (often a WCH CH343 or CH340). |
| Log says `PSRAM not available, using a 16 KB internal buffer` | The PSRAM setting doesn't match your board. See [Other ESP32-S3 boards](#other-esp32-s3-boards). |
| No **PrintServer-Setup** network | `AP_PASSWORD` needs at least 8 characters. The board only opens the setup network when it has no saved network or can't reach it at power-on. |
| The board won't join your Wi-Fi | Use a 2.4 GHz network and check its password. Hidden networks aren't supported. |
| `http://printserver.local` doesn't open | Some devices can't open `.local` names. Use the board's IP address. |
| LED stays dark | Your board probably uses another LED pin. See [Status LED](#status-led); everything else works without the LED. |
| LED stays amber with the printer connected | See [step 3](#step-3-connect-the-printer): check the cable and port, then the 5 V supply on the USB port. |
| LED is red | Read the serial log. `Only a mass-storage interface found` means HP Smart Install is on: [turn it off](#turn-off-hp-smart-install). After `Interface claim failed`, unplug the printer cable and plug it in again. |
| LED blinks purple, status says "Paused" | The printer isn't taking data. Add paper, clear the jam or close the door; the job then continues by itself. |
| Phones and computers don't see the printer | On the CUPS server, check that printer sharing is on (Linux: `sudo cupsctl --share-printers`), that the queue itself is shared, and that `avahi-daemon` runs. Its firewall must allow IPP (631/tcp) and mDNS (5353/udp). |
| CUPS can't connect to the printer | Port 9100 only accepts jobs while the printer is ready (LED green). Check that the printer is on and that the CUPS device URI has the board's current IP address. CUPS keeps retrying in the meantime. |
| CUPS shows "Waiting for printer to finish" for a long time | That's normal while the printer works through the end of the job: the board closes the connection once the printer has taken every byte. To let CUPS move on right after sending, add `?waiteof=false` to the device URI. |
| The first page after a while is slow | The printer was in Auto-Off and is warming up. You can lengthen or turn off Auto-Off on the **Device Settings** tab of the HP driver on Windows. |
| Restart says "Open this page by IP address or as printserver.local" | You opened the page under another name, such as one from your router. Use the IP address or `printserver.local`. |
| **Jobs incomplete** went up | A job was cut short: the printer was unplugged or switched off, the connection failed, or the sender went silent for 5 minutes. Check the CUPS queue first. If CUPS is retrying the job, let it finish. If CUPS shows it as completed and pages are missing, print the missing pages or the whole job again. |

## Good to know

- ⏱️ **CUPS can show Completed even when pages are missing.** Once CUPS has sent the last byte, it waits until the board closes the connection or a timeout passes, and reports success whatever happens during that wait. At that point the board can still hold the end of the job, up to its 512 KB buffer, whatever the job's size. If the printer is unplugged or switched off before it takes those bytes, they are lost. If the queue is retrying, let it finish. If it shows **Completed**, print the missing pages again. The status page counts such jobs under **Jobs incomplete**.
- 📚 **One job at a time.** Jobs from several devices print one after the other.
- 🔐 **Security.** Anyone on your home network can send jobs to port 9100 and press **Restart** on the status page, as with most network printers. Wi-Fi settings only work from the password-protected setup network. The board also refuses Restart and Wi-Fi requests that other websites try to send through your browser. Don't forward ports 80, 9100 or 631 on your router.

## For developers

### How it works inside

- 🧵 **Four tasks:** `loopTask` runs Wi-Fi upkeep, the web UI, OTA and the LED. `print_net` runs the port 9100 server and fills a 512 KB stream buffer in PSRAM. `usb_client` drains that buffer to the printer and makes every USB client call, because ESP-IDF requires all calls for one USB client to come from one task. `usb_daemon` handles USB host library events.
- 🛑 **Listening:** port 9100 is open only while the printer is ready, so CUPS gets "connection refused" and retries.
- ⚙️ **USB transfers:** bulk OUT data goes out in single 64-byte packets to avoid an ESP32-S3 DWC2 erratum. After a stall, the endpoint is cleared and the same bytes are sent again, so nothing is dropped.
- 📄 **Paper out or jam:** the transfer stays pending while the printer refuses data, and the 30 s task watchdog keeps being fed.
- ✅ **End of a job:** the job is done when the printer has accepted every received byte. Only then does the server close the socket.
- 🔌 **Unplugging:** buffered data is discarded, and a reconnected printer only becomes ready after the old job has ended, so leftover data never reaches it.
- 🔎 **Printer detection:** the board reads the IEEE 1284 Device ID to name the printer, and recognizes HP Smart Install's mass-storage interface.
- 🌐 **Web requests:** Restart and Wi-Fi requests need an `X-PrintServer: 1` header and a known `Host` (the board's IP address or `printserver.local`). Wi-Fi changes must also arrive through the setup network.
- 🧩 **Build settings:** USB Mode is USB-OTG (TinyUSB) with CDC On Boot disabled, and the firmware never calls `USB.begin()`. The TinyUSB device stack would otherwise take the OTG controller that the USB host driver needs.

### Project structure

```
PrintServer/
├── PrintServer.ino      setup, loop, OTA, watchdog, status LED
├── config.h             all settings
├── secrets.h.example    copy to secrets.h (git-ignored)
├── usb_printer.*        USB host: printer detection, bulk transfers
├── print_server.*       port 9100 server and PSRAM stream buffer
├── wifi_manager.*       station mode, setup AP, reconnects
└── web_ui.*             status page and Wi-Fi setup
```

### Testing

✅ The firmware compiles cleanly. Hardware testing is in progress.

<details>
<summary>🧪 <strong>Acceptance checklist</strong></summary>

<br>

Run these with the serial monitor open (`arduino-cli monitor -p <port> -c baudrate=115200`).

| # | Test | Expected |
|---|---|---|
| 1 | Print one page | Prints; log ends with `Job done` |
| 2 | Print a 30+ page document | Prints completely; no reboot |
| 3 | Pull the paper tray mid-job, wait over a minute, reload it | Log shows `Printer not accepting data…`, then `accepting data again`; output is not corrupted; no crash |
| 4 | Switch the printer off, send a job, switch it on | CUPS keeps retrying while port 9100 is closed; the job prints after power-on |
| 5 | Leave the printer idle over 5 minutes (Auto-Off), then print | Printer wakes and prints |
| 6 | Send jobs from two clients at once | Both print, one after the other |
| 7 | Unplug USB early in a 30+ page job, plug it back in | Log shows `job aborted`; CUPS retries the job; no leftover garbage is printed |
| 8 | Power-cycle the router (or start the ESP32 before it) | Board returns to the home network within about 30 s of the router being back |
| 9 | Keep the default device URI (no `waiteof=false`). Empty the paper tray and print a short document. Wait until CUPS shows **Waiting for printer to finish** and the status page shows more KB in than sent to the printer, then unplug USB. Plug it back in and reload paper. (The page rounds to 0.1 KB. If the values look equal, compare `bytesReceived` and `bytesSent` at `http://printserver.local/api/status`; if those match too, the printer took the whole job: use a longer document.) | Log shows `job aborted`; **Jobs incomplete** goes up; CUPS shows the job as completed (see [Good to know](#good-to-know)); nothing garbled prints |
| 10 | Switch the router off and restart the board, so it opens the setup AP. From the setup page, connect with a wrong password. Switch the router back on | Page reports the failure; the board rejoins the saved network on its own within about 30 s |

If test 5 fails, lengthen or disable Auto-Off from the printer's **Device Settings** tab in the HP driver on Windows.

</details>

## Credits

🙏 The original Arduino structure (Wi-Fi setup, web page, OTA, raw socket idea) comes from [MAXXTANG/ESP32S3_PrintServer](https://github.com/MAXXTANG/ESP32S3_PrintServer) (MIT). The USB host and print data path were rewritten for this project.

🙏 Printer driver: foo2zjs by Rick Richardson, packaged by most Linux distributions.

## License

📄 MIT. See [LICENSE](LICENSE).
