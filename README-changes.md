# OXOTP+

**OTP Authenticator based on M5StickC / M5StickC Plus 2 for 2FA codes**

Based on work of [@KonradIT](https://github.com/KonradIT)

-------

My improvements for **OXOTP+**

- added PIN on boot, PIN and ESP32 HwId are used to "encrypt" HMAC from Web interface before storing to NVS and to "decrypt" it after reading from NVS, 
  incorrect PIN allows to "login", but then wrong TOTP is returned; this also makes possible to have different PINs for different records
- added NTP time sync: press BtnA while on TIME screen, WiFi connection is required
- added configuration via serial port, see example in tools/serial-config.c, but any terminal app could be used
    - time sync from serial port: hold BtnA while on TIME screen, `Sync time` will be sent to serial, after that expects Unix epoch from serial for 25 s
    - WiFi config from serial port: hold BtnA while on WiFi screen, `WiFi` will be sent to serial, after that expects `SSID\nPASS\n` from serial for 25 s
- removed Timezone support, now all time is displayed in UTC
- BtnC may now be used to go to previous screen, BtnB - goes to next screen, wasn't documented before
- use `time(0)` instead of `now()` internally, because `now()` added delays
- removed sound on screen change
- removed header files, now this is a single source file
- removed BLE keyboard, entering 6-8 digits is not hard
- added `#ifdef DEBUG`/`#endif` around a lot of debugging serial output
- removed some unused code, for example there was Unlock_PIN which wasn't used
- added temporary WiFi AP mode: press BtnA on WiFi screen, changes are not saved

How to enter PIN:

- shuffled string of 0123456789ABCDEF is shown
- in the loop digits from string are shown
- press once BtnA to select digit
- double click BtnA to end entering PIN
- press BtnB to toggle entered PIN display and to reshuffle hint string
- press BtnC to increase digits loop speed
