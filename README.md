# OXOTP+

![OXOTP+](https://i.imgur.com/PBGZbtp.png)

**OTP Authenticator based on M5StickC / M5StickC Plus 2 for 2FA codes**

This README combines [README-orig.md](README-orig.md) and [README-changes.md](README-changes.md). Where the two documents conflict, [README-changes.md](README-changes.md) takes priority. The web-interface header workflow from [README-orig.md](README-orig.md) is retained because the web headers are still used.

-------

## Project lineage

- Reimplementation of the original **OXOTP** work of [@IMSHOX](https://github.com/IMSHOX), with added compatibility for *M5StickCPlus* and *M5StickCPlus 2*, and a new web application by [xick](https://github.com/xick).
- Forked from [@xick's repo](https://github.com/xick/OXOTP-plus).
- Based on work of [@KonradIT](https://github.com/KonradIT), which added:
  - ability to input an `otpauth://` URI in the web app: https://github.com/KonradIT/OXOTP-plus/pull/1
  - PlatformIO compatibility for building the project
  - Captive portal support, so that when a device connects to the AP, it will automatically redirect to the web app: https://github.com/KonradIT/OXOTP-plus/pull/2
  - M5StickC Plus 2 LED + tone: https://github.com/KonradIT/OXOTP-plus/pull/3
  - Support for original M5StickC
  - Support for Time Drift Correction, including alerting when the time is significantly out of sync
  - Support for 8 digit OTP codes alongside the usual 6 digit ones
  - Bluetooth LE keyboard, later removed in the current branch; see [README-changes.md](README-changes.md)
- The current branch adds the changes listed in [README-changes.md](README-changes.md), summarized below.

![otps section](./img/screenshot_otps.png)

## Current changes from [README-changes.md](README-changes.md)

These items override the original README where they differ:

- **PIN on boot** — added PIN on boot. The PIN and ESP32 HwId are used to "encrypt" the HMAC from the Web interface before storing it to NVS and to "decrypt" it after reading from NVS. An incorrect PIN allows login, but then a wrong TOTP is returned; this also makes it possible to have different PINs for different records.
- **NTP time sync** — press `BtnA` while on the `TIME` screen; a WiFi connection is required.
- **Serial configuration** — added configuration via serial port. See `tools/serial-config.c` for an example, but any terminal app can be used.
  - Time sync from serial: hold `BtnA` while on the `TIME` screen; `Sync time` is sent to serial, after which the device expects a Unix epoch from serial for 25 s.
  - WiFi config from serial: hold `BtnA` while on the `WiFi` screen; `WiFi` is sent to serial, after which the device expects `SSID\nPASS\n` from serial for 25 s.
- **Timezone removed** — timezone support was removed; all time is displayed in UTC.
- **Button navigation** — `BtnC` may now be used to go to the previous screen, and `BtnB` goes to the next screen. This was not documented before.
- **Time API** — use `time(0)` instead of `now()` internally, because `now()` added delays.
- **Sound removed** — removed sound on screen change.
- **Single main source file** — auxiliary header files were removed and the main firmware is a single source file. The web interface still uses generated C headers, so regenerate them after modifying `web/index.html`.
- **BLE keyboard removed** — removed Bluetooth LE keyboard support; entering 6- or 8-digit codes manually is still straightforward.
- **Debug output** — added `#ifdef DEBUG` / `#endif` around a lot of debugging serial output.
- **Cleanup** — removed unused code, for example the previously unused `Unlock_PIN`.
- **Temporary WiFi AP mode** — press `BtnA` on the `WiFi` screen; changes are not saved.

![configuration section](./img/screenshot_config.png)

## How to enter PIN

- A shuffled string of `0123456789ABCDEF` is shown.
- In the loop, digits from the string are shown.
- Press `BtnA` once to select a digit.
- Double-click `BtnA` to end entering the PIN.
- Press `BtnB` to toggle the entered PIN display and to reshuffle the hint string.
- Press `BtnC` to increase the digit loop speed.

## Button usage

General navigation:

- `BtnB` — next screen.
- `BtnC` — previous screen.
- `BtnA` — context-sensitive action:
  - On `TIME`: press for NTP time sync, WiFi required; hold for serial time sync.
  - On `WiFi`: press for temporary AP mode, changes are not saved; hold for serial WiFi configuration.
  - On PIN entry: select a digit; double-click to finish.

## HOW TO USE

**1.** Clone locally, using PlatformIO, and build the project for your specific board.

**2.** For first use, go to the WiFi settings. The **SSID** and **password** of the access point to connect for configuration will be printed on screen. A popup will appear on your phone, similar to a captive-portal airport Wi-Fi login. Click it and the web app will load.

**3.** If a boot PIN is configured, enter it using the PIN entry flow above. An incorrect PIN allows login but generates wrong TOTP values.

**4.** In the **configuration** section of the web app you can also specify your router SSID and password by changing the wireless mode to host. The device will automatically fall back to AP mode if connection fails.

**5.** Click **Sync Time** to set the RTC timer of the device. Make sure your system/browser time is also correct. You can also sync time using the button or serial methods above.

**6.** Add OTPs using one of two methods:

### Option A: Paste `otpauth://` URI

- Extract URIs from your existing authenticator app using [**extract_otp_secrets**](https://github.com/scito/extract_otp_secrets).
- Paste the `otpauth://totp/...` URI directly into the parser field.
- The form is auto-populated with the service name, account, and secret.

### Option B: Manual entry

- Enter the Base32 secret key manually, for example `OXXA6YXXVTTP4U25`.
- Fill in the service label and username.
- Pick the code length: **6 digits** (default) or **8 digits**, depending on what the service issues. When a URI is pasted, its `digits=` parameter selects this automatically. OTPs added before this option existed keep generating 6-digit codes.

![add section](./img/screenshot_add.png)

## Time handling

- All displayed time is UTC; timezone support was removed.
- The web UI can synchronize the RTC from the browser/system time.
- Press `BtnA` on the `TIME` screen for NTP synchronization; WiFi is required.
- Hold `BtnA` on the `TIME` screen for serial synchronization: the device sends `Sync time` and expects a Unix epoch for 25 s.
- Internally the project uses `time(0)` instead of `now()` to avoid added delays.
- Time drift correction remains available where present, and alerts are shown when the time is significantly out of sync.

## WiFi handling

- The web interface supports configuring the device as a WiFi client or access point.
- Captive portal support redirects connecting phones to the web app.
- Press `BtnA` on the `WiFi` screen to enter temporary AP mode; changes are not saved.
- Hold `BtnA` on the `WiFi` screen for serial configuration: the device sends `WiFi` and expects `SSID\nPASS\n` for 25 s.

## HOW TO BUILD

### PlatformIO

- Clone the repo.
- Install [PlatformIO](https://platformio.org/) (VS Code extension or CLI).
- Open the project folder in VS Code with the PlatformIO extension.
- Select the target environment:
  - `m5stick-c` for M5StickC
  - `m5stick-c-plus-2` for M5StickC Plus 2
- Build: `pio run -e m5stick-c-plus-2`
- Upload: `pio run -e m5stick-c-plus-2 --target upload`

All dependencies are automatically managed by PlatformIO.

### Modifying the Web Interface

If you modify `web/index.html`, regenerate the C headers:

```bash
go run tools/generate_headers.go
```

Then rebuild and upload the project using PlatformIO.

### Debugging

Much of the debugging serial output is wrapped in `#ifdef DEBUG` / `#endif`.

## DEVELOPED FOR DAILY USE

OXOTP+ is intended to be used as an alternative or backup for your current 2FA authentication app. Using a dedicated device is helpful because your phone can be easily lost, stolen, hacked, etc. Always keep a backup, even on paper, of your secrets if you intend to use this as your main 2FA system.

### MILESTONES

Original milestones:

- ~~Add a battery indicator~~ DONE
- ~~OTA updates~~ DONE
- ~~Beautify the UI, add an alternative Light UI~~ DONE
- ~~Make poweroff timer and screen brightness tweakable~~ DONE
- ~~Support `otpauth://` URI parsing~~ DONE

Current-branch additions:

- Boot PIN with per-record HMAC protection
- NTP time sync from the TIME screen
- Serial-based time and WiFi configuration
- UTC-only time display
- Temporary unsaved WiFi AP mode
- Debug output guarded by `DEBUG`

### COMPATIBILITY

- M5StickC Plus 2
- M5StickC

## License

This software is licensed under the MIT License. To read the full license, see [LICENSE](LICENSE).

## Credits

- Based on [https://github.com/IMSHOX](https://github.com/IMSHOX)
- Web app and prior OXOTP+ work by [xick](https://github.com/xick)
- Additional OXOTP+ work by [@KonradIT](https://github.com/KonradIT)
- Current changes described in [README-changes.md](README-changes.md)
- Pico CSS, a splendid and lightweight CSS framework: [https://github.com/picocss/pico](https://github.com/picocss/pico)
- truetype2gfx: [https://rop.nl/truetype2gfx/](https://rop.nl/truetype2gfx/)
- And the creators of all the libraries used.
