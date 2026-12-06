/*
    OXOTP+
   ------------------------------------------
       Copyright (c) 2024 Alex Licata
      Copyright (c) 2020 Mezghache imad
          github.com/xick/OXOTP-plus
  -------------------------------------------
 */

// Go to WIFI settings and connect to the specified Access point.
// Then go to http://192.168.4.1/ to configure

#include "HardwareSerial.h"
#include "esp32-hal.h"
#include "http_parser.h"
#include "mbedtls/aes.h"
#include "mbedtls/md.h"
#include <Arduino.h>

#define maxOTPs 30 // max OTP can hande OXOTP
// #define timeout_ScreenOn 180000            // The time at which the OXOTP
// shutdown after inactivity

#include "ArduinoNvs.h"
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <TOTP.h>
#include <TimeLib.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiAP.h>
#include <WiFiClient.h>

#include "M5Unified.h"

// Run-Time Variables //

WebServer server(80);

#include "Mishmash21pt7b.h"
#include "beta10pt7b.h"
#include "beta15pt7b.h"
#include "beta5pt7b.h"
#include "beta8pt7b.h"

#include "css.h"
#include "favico.h"
#include "index.h"
#include "totp_plus.h"
#include "variable_runtime.h"

#include "math.h"
bool switchscreen();
void PIN_screen();
void OTP_screen();
void Time_screen();
void Wifi_screen();
void Time_drift_screen();
esp_err_t nvram_aes_ctr(const uint8_t *input, uint8_t *output, uint32_t len,
                        const uint8_t key[16], uint32_t index,
                        const char *ascii_text, uint32_t text_len);
// runtime pin
char pin[16];
int pinLen = 0;
char mac_str[17];
uint8_t key[16];

void setup() {
  Serial.begin(115200);
  while (!Serial)
    ;

  uint64_t mac = ESP.getEfuseMac();
  sprintf(mac_str, "%012llX", mac);

  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Rtc.setSystemTimeFromRtc(0);

  srand(time(0) + (uint32_t)mac);

  NVS.begin();

  // OTP entries stored before digit lengths were configurable have no "D" key;
  // pin them to the 6 digit codes they were generated with.
  if (NVS.getInt("digits_migr") != 1) {
    for (int i = 1; i <= maxOTPs; i++) {
      String otpBool = "B" + String(i);
      String otpDigits = "D" + String(i);
      if (NVS.getInt(otpBool) == 1 && NVS.getInt(otpDigits) == 0) {
        NVS.setInt(otpDigits, OTP_DIGITS_DEFAULT);
      }
    }
    NVS.setInt("digits_migr", 1);
  }

#ifdef DEBUG
  Serial.println("===============ESP32-OXOTP+==============");
  Serial.println("================= V 1.2 ================");
  Serial.println("===============ESP32-OXOTP+==============");
  time_t ct = time(0);
  Serial.printf("ct = %ld\r\n", ct);
#endif

  // -- Get Preferences from NVS
  if (NVS.getInt("lcd_brightness") != 0) {
    lcd_brightness = NVS.getInt("lcd_brightness");
  }
  M5.Display.setBrightness(lcd_brightness); // 0 - 255

  // get timeout from NVS
  if (NVS.getInt("timeout_ScreenOn") != 0) {
    timeout_ScreenOn = NVS.getInt("timeout_ScreenOn");
  }

  // get bg and txt color from NVS
  if (NVS.getInt("bg_color") != 0) {
    bg_color = NVS.getInt("bg_color");
  }
  if (NVS.getInt("txt_color") != 0) {
    txt_color = NVS.getInt("txt_color");
  }

  M5.Lcd.setRotation(1);
  screen_x = M5.Lcd.width();
  screen_y = M5.Lcd.height();

#ifdef ARDUINO_M5STICK_C
  current_screen = STICKC;
#endif

#ifdef ARDUINO_M5STICK_C_PLUS_2
  current_screen = STICKCPLUS2;
#endif

  M5.Lcd.fillScreen(bg_color);
  M5.Lcd.setTextSize(1);
  M5.Lcd.setTextColor(txt_color, bg_color);

  // get tm from RTC
  tm rtc_tm = M5.Rtc.getDateTime().get_tm();
  setTime(rtc_tm.tm_hour, rtc_tm.tm_min, rtc_tm.tm_sec, rtc_tm.tm_mday,
          rtc_tm.tm_mon + 1, rtc_tm.tm_year + 1900);

  // Check if time may have drifted (last sync > 15 days ago)
  int last_synced = NVS.getInt("last_time_synced", 0);
  if (last_synced != 0) {
    const long fifteen_days_sec = 15L * 24 * 3600;
    long diff = (long)now() - (long)last_synced;
    if (diff < 0)
      diff = -diff;
    if (diff > fifteen_days_sec) {
      M5.Lcd.fillScreen(bg_color);
      M5.Lcd.setTextColor(txt_color, bg_color);
      M5.Lcd.setFont(&beta8pt7b);
      M5.Lcd.setCursor(5, 25);
      M5.Lcd.print("TIME MAY HAVE");
      M5.Lcd.setCursor(5, 45);
      M5.Lcd.print("DRIFTED!");
      while (true) {
        M5.update();
        if (M5.BtnA.wasPressed() || M5.BtnB.wasPressed())
          break;
      }
    }
  }
  PIN_screen();
}

void loop() {
  //   this handle the switch
  switch (menu_index) {
  case 0:
    OTP_screen();
    break;
  case 1:
    Time_screen();
    break;
  case 2:
    Wifi_screen();
    break;
  case 3:
    Time_drift_screen();
    break;
  }

  switchscreen();
}

// common functions for screen

#define OTP_width 19
#define OTP_height 16
#define N_screen 4 // number of pages

#define toolbar_height 17 // height of the toolbar area (battery, icons)

#define battery_width 20
#define battery_height 10
#define batt_margin 2
#define batt_border 2

PROGMEM const unsigned char OTP_bits[4][48] = {
    {0x00, 0x00, 0xf8, 0xfe, 0xff, 0xfb, 0xfe, 0xff, 0xfb,
     0x1e, 0xc0, 0xfb, // OTP_ICON
     0xfe, 0xfd, 0xfb, 0xce, 0x8d, 0xfb, 0xb6, 0x6d, 0xfb,
     0xb6, 0x6d, 0xfb, 0xb6, 0x8d, 0xfb, 0xb6, 0xed, 0xfb,
     0xb6, 0xed, 0xfb, 0xb6, 0xed, 0xf9, 0xce, 0xef, 0xf8,
     0xfe, 0x7f, 0xf8, 0xfe, 0x3f, 0xf8, 0x00, 0x00, 0xf8},
    {0x00, 0x00, 0xf8, 0xfe, 0xff, 0xfb, 0xfe, 0xff, 0xfb,
     0xfe, 0xff, 0xfb, // ClOCK_ICON
     0x46, 0xc7, 0xfb, 0x76, 0xd7, 0xfb, 0x76, 0xd7, 0xfb,
     0x46, 0xc4, 0xfb, 0xfe, 0xff, 0xfb, 0x46, 0xf9, 0xfb,
     0x76, 0xfe, 0xfb, 0x76, 0xfd, 0xf9, 0x46, 0xfb, 0xf8,
     0xfe, 0x7f, 0xf8, 0xfe, 0x3f, 0xf8, 0x00, 0x00, 0xf8},
    {0x00, 0x00, 0xf8, 0xfe, 0xff, 0xfb, 0xfe, 0xff, 0xfb,
     0xfe, 0xff, 0xfb, // WIFI_ICON
     0x7e, 0xf0, 0xfb, 0x3e, 0xe7, 0xfb, 0xde, 0xdf, 0xfb,
     0xfe, 0xf8, 0xfb, 0x7e, 0xf7, 0xfb, 0xfe, 0xff, 0xfb,
     0xfe, 0xfd, 0xfb, 0xfe, 0xff, 0xf9, 0xfe, 0xff, 0xf8,
     0xfe, 0x7f, 0xf8, 0xfe, 0x3f, 0xf8, 0x00, 0x00, 0xf8},
    {0x00, 0x00, 0xf8, 0xfe, 0xff, 0xfb, 0xfe, 0xff, 0xfb,
     0xfe, 0xf8, 0xfb, // CONFIG_ICON (time drift)
     0xbe, 0xea, 0xfb, 0x5e, 0xd7, 0xfb, 0xbe, 0xef, 0xfb,
     0xce, 0x9d, 0xfb, 0xee, 0xba, 0xfb, 0xce, 0x9d, 0xfb,
     0xbe, 0xef, 0xfb, 0x06, 0xe0, 0xf9, 0xfe, 0xff, 0xf8,
     0xfe, 0x7f, 0xf8, 0xfe, 0x3f, 0xf8, 0x00, 0x00, 0xf8}};

#define wait_icon_width 40
#define wait_icon_height 40
static unsigned char wait_icon[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xfe, 0x07, 0x00, 0x00, 0x00, 0x45, 0x04, 0x00,
    0x00, 0x80, 0x14, 0x05, 0x00, 0x00, 0x80, 0xd1, 0x06, 0x00, 0x00, 0x80,
    0x06, 0x04, 0x00, 0x00, 0x80, 0x68, 0x05, 0x00, 0x00, 0x80, 0x22, 0x05,
    0x00, 0x00, 0x00, 0xbb, 0x03, 0x00, 0x00, 0x00, 0x6e, 0x01, 0x00, 0x00,
    0x00, 0xd4, 0x00, 0x00, 0x00, 0x00, 0x78, 0x00, 0x00, 0x00, 0x00, 0x30,
    0x00, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x00, 0x48, 0x00, 0x00,
    0x00, 0x00, 0x94, 0x00, 0x00, 0x00, 0x00, 0x02, 0x01, 0x00, 0x00, 0x00,
    0x21, 0x02, 0x00, 0x00, 0x80, 0x00, 0x04, 0x00, 0x00, 0x80, 0x10, 0x04,
    0x00, 0x00, 0x80, 0x00, 0x04, 0x00, 0x00, 0x80, 0x00, 0x04, 0x00, 0x00,
    0x80, 0x55, 0x05, 0x00, 0x00, 0x80, 0xaa, 0x02, 0x00, 0x00, 0x80, 0xff,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

#define logoapp_width 52
#define logoapp_height 52
static unsigned char logoapp_bits[] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0x00, 0x00, 0x00,
    0xf8, 0xff, 0x7f, 0x00, 0x00, 0x00, 0x00, 0xc0, 0xff, 0x1f, 0xff, 0xff,
    0xff, 0xff, 0x8f, 0xff, 0x8f, 0xff, 0xff, 0xff, 0xff, 0x3f, 0xff, 0xe7,
    0xff, 0xff, 0xff, 0xff, 0x7f, 0xfe, 0xe7, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xfc, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfc, 0xf3, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf9,
    0xf3, 0x00, 0x3c, 0xff, 0xfc, 0xff, 0xf9, 0x73, 0x00, 0x18, 0x7e, 0xf8,
    0xff, 0xf9, 0x33, 0x00, 0x30, 0x3c, 0xfc, 0xff, 0xf9, 0x33, 0xfe, 0x71,
    0x18, 0xfe, 0xff, 0xf9, 0x33, 0xfe, 0xf1, 0x00, 0xff, 0xff, 0xf9, 0x33,
    0xfe, 0xf1, 0x81, 0xff, 0xff, 0xf9, 0x33, 0xfe, 0xf1, 0xc3, 0xff, 0xff,
    0xf9, 0x33, 0xfe, 0xf1, 0x81, 0xff, 0xff, 0xf9, 0x33, 0xfe, 0xf1, 0x00,
    0xff, 0xff, 0xf9, 0x33, 0xfe, 0x71, 0x18, 0xfe, 0xff, 0xf9, 0x33, 0x00,
    0x30, 0x3c, 0xfc, 0xff, 0xf9, 0x73, 0x00, 0x18, 0x7e, 0xf8, 0xff, 0xf9,
    0xf3, 0x00, 0x3c, 0xff, 0xfc, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3,
    0x01, 0x1c, 0x00, 0x0c, 0xf0, 0xf9, 0xf3, 0xfe, 0xfb, 0xf7, 0xef, 0xef,
    0xf9, 0x73, 0xff, 0xf7, 0xf7, 0xef, 0xdf, 0xf9, 0x73, 0xff, 0xf7, 0xf7,
    0xef, 0xdf, 0xf9, 0x73, 0xff, 0xf7, 0xf7, 0xef, 0xdf, 0xf9, 0x73, 0xff,
    0xf7, 0xf7, 0xef, 0xef, 0xf9, 0x73, 0xff, 0xf7, 0xf7, 0x0f, 0xf0, 0xf9,
    0x73, 0xff, 0xf7, 0xf7, 0xef, 0xff, 0xf9, 0x73, 0xff, 0xf7, 0xf7, 0xef,
    0xff, 0xf9, 0xf3, 0xfe, 0xfb, 0xf7, 0xef, 0xff, 0xf9, 0xf3, 0x01, 0xfc,
    0xf7, 0xef, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xf9, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf9, 0xf3, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xfc, 0xe7, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfc, 0xc7, 0xff,
    0xff, 0xff, 0xff, 0x7f, 0xfe, 0x8f, 0xff, 0xff, 0xff, 0xff, 0x3f, 0xff,
    0x1f, 0xff, 0xff, 0xff, 0xff, 0x8f, 0xff, 0x7f, 0x00, 0x00, 0x00, 0x00,
    0xc0, 0xff, 0xff, 0x01, 0x00, 0x00, 0x00, 0xf8, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff};

void show_wait_icon() {
  M5.Lcd.drawXBitmap(60, 22, wait_icon, wait_icon_width, wait_icon_height,
                     txt_color, bg_color);
}

void clear_wait_icon() {
  M5.Lcd.fillRect(60, 22, wait_icon_width, wait_icon_height, bg_color);
}

void drawBattery() {
  float batteryLevel = M5.Power.getBatteryLevel();

  // draw the outer base rectangle with white color, the inner rectangle with
  // black color, then fill the inner rectangle with greencolor with the battery
  // level
  int batteryLevelWidth =
      (int)(batteryLevel / 100.0 * (battery_width - batt_border));

  int batt_x = screen_x - battery_width - batt_margin;
  int batt_y = batt_margin;

  int batt_color = batteryLevel < 20 ? TFT_RED : TFT_GREEN;

  M5.Lcd.drawRect(batt_x, batt_y, battery_width, battery_height, txt_color);
  M5.Lcd.fillRect(batt_x + 1, batt_y + 1, battery_width - batt_border,
                  battery_height - batt_border, bg_color);

  M5.Lcd.fillRect(batt_x + 1, batt_y + 1, batteryLevelWidth,
                  battery_height - batt_border, batt_color);
}

void showmenu() {
  for (int i = 0; i < N_screen; i++) {
    M5.Lcd.drawXBitmap(20 * i, 0, OTP_bits[i], OTP_width, OTP_height,
                       menu_index == i ? txt_color : bg_color,
                       menu_index == i ? bg_color : txt_color);
  }
}

bool switchscreen() {
  unsigned long currentMillis = millis();
  if (currentMillis - previousMillis >= timeout_ScreenOn) {
    M5.Power.powerOff();
  }
  M5.update();
  if (M5.BtnB.wasPressed()) {
    previousMillis = currentMillis;
    if (menu_index == (N_screen - 1)) {
      menu_index = 0;
    } else {
      menu_index++;
    }
    showmenu();
    drawBattery();
    return true;
  }
#ifdef ARDUINO_M5STICK_C
  m5::Button_Class *btnc = &M5.BtnC;
#endif
#ifdef ARDUINO_M5STICK_C_PLUS_2
  m5::Button_Class *btnc = &M5.BtnPWR;
#endif

  if (btnc->wasPressed()) {
    previousMillis = currentMillis;
    if (menu_index == 0) {
      menu_index = (N_screen - 1);
    } else {
      menu_index--;
    }
    showmenu();
    drawBattery();
    return true;
  }
  showmenu();
  return false;
}

// OTP screen

void OTP_screen() {
  int how_many_otp_registred = 0;

  for (int i = 0; i < maxOTPs; i++) {
    String otpBool = "B" + String((i + 1));
    (NVS.getInt(otpBool) == 1) ? how_many_otp_registred++ : true;
  }

  // point before first OTP code to activate the first search in memory
  int pointer = 0;

  bool firstloadScreen = true;

  String totpCode = "";

  int sec = second(); // last sec of update
  while (switchscreen() == false) {
    if (how_many_otp_registred == 0) {
      if (firstloadScreen) {
        // fill the screen with bg color, except the toolbar
        M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                        bg_color);

        M5.Lcd.setCursor(10, 32);
        M5.Lcd.setFont(&beta5pt7b);
        M5.Lcd.print("NO OTPs");

        M5.Lcd.setCursor(10, 43);
        M5.Lcd.setFont(&beta5pt7b);
        M5.Lcd.print("GO TO WIFI SETUP");

        M5.Lcd.setCursor(10, 60);
        M5.Lcd.setFont(&beta8pt7b);
        M5.Lcd.print("OXOTP+");

        firstloadScreen = false;
      }
    } else {
      // short press cycles through the stored OTPs
      if (M5.BtnA.wasClicked() | firstloadScreen) {
        bool search = true;
        previousMillis = millis();

        while (search) { // Search in memory for valid OTP data
          (pointer == maxOTPs) ? pointer = 1 : pointer++;
          String otpBool = "B" + String(pointer);
          (NVS.getInt(otpBool) == 1) ? search = false : false;
          firstloadScreen = true;
        }
        M5.Speaker.tone(7000, 100);
      }

      String otpUser = NVS.getString(String("U") + String(pointer));
      String otpLabel = NVS.getString(String("L") + String(pointer));
      String text = otpLabel + otpUser;
      size_t hmac_length = NVS.getBlobSize(String(pointer));
      if (hmac_length < 1 || hmac_length > 64) {
	      Serial.println("Invalid data");
	      M5.Power.powerOff();
      }
      uint8_t hmacKey_in[hmac_length] = {};
      uint8_t hmacKey[hmac_length] = {};
      NVS.getBlob(String(pointer), hmacKey_in, hmac_length);
      int otpDigits = getOTPDigits(pointer);
      int j = 0;
      int k = 0;
      time_t ct = time(0);
#ifdef DEBUG
      static time_t pt = 0;
      if (ct > pt) {
        Serial.print("Text: ");
        Serial.println(text);
        Serial.print("HMAC1: ");
        for (int i = 0; i < hmac_length; i++) {
          Serial.printf("%02X ", hmacKey_in[i]);
        }
        Serial.println("");
      }
#endif
      nvram_aes_ctr(hmacKey_in, hmacKey, hmac_length, key, pointer,
                    text.c_str(), text.length());
#ifdef DEBUG
      if (ct > pt) {
        Serial.print("HMAC2: ");
        for (int i = 0; i < hmac_length; i++) {
          Serial.printf("%02X ", hmacKey[i]);
        }
        Serial.println("");
      }
#endif

#ifdef DEBUG
      if (ct > pt) {
        Serial.printf("ct = %ld\r\n", ct);
        pt = ct;
      }
#endif
      String newCode = generateTOTP(hmacKey, hmac_length, ct, otpDigits);

      if (totpCode != newCode | firstloadScreen) {
        firstloadScreen = false;
        // fill the screen with black color, except the toolbar
        M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                        bg_color);

        totpCode = String(newCode);

        if (current_screen == STICKC) { // set text for label
          M5.Lcd.setCursor(10, 18);
          M5.Lcd.setFont(&beta5pt7b);
        } else {
          M5.Lcd.setCursor(10, 31);
          M5.Lcd.setFont(&beta8pt7b);
        }

        String otpLabel = "L" + String(pointer);
        int charsNumber = 25;
        if (current_screen == STICKC) {
          charsNumber = 15;
        }
        M5.Lcd.print(String(pointer) + ": " +
                     NVS.getString(otpLabel).substring(0, charsNumber));

        if (current_screen == STICKC) { // set text for user
          M5.Lcd.setCursor(10, 30);
        } else {
          M5.Lcd.setFont(&beta5pt7b);
          M5.Lcd.setCursor(10, 47);
        }

        String otpUser = "U" + String(pointer);
        M5.Lcd.print(NVS.getString(otpUser).substring(0, charsNumber));

        // 8 digit codes need a smaller font to stay inside the display width
        if (current_screen == STICKC) { // set text for code
          M5.Lcd.setCursor(10, 45);
          M5.Lcd.setFont((otpDigits > 6) ? &beta10pt7b : &beta15pt7b);
        } else {
          M5.Lcd.setCursor(10, 77);
          M5.Lcd.setFont((otpDigits > 6) ? &beta15pt7b : &mishmash21pt7b);
        }

        M5.Lcd.print(newCode);
      }

      //-----------------------------------timebar----------------------------------------//
      if (sec != second()) {
        sec = second();
        int OTP_bar = second() % 30;
        float OTP_bar_x = OTP_bar;
        OTP_bar_x = (OTP_bar_x / 30) * screen_x;
        OTP_bar = OTP_bar_x;
        M5.Lcd.fillRect(0, screen_y - 3, OTP_bar, 3,
                        (OTP_bar < 130) ? txt_color : RED);
        M5.Lcd.fillRect(OTP_bar, screen_y - 3, screen_x - OTP_bar, 3, bg_color);
        if (OTP_bar < 130) {
          M5.Power.setLed(0);
        } else {
          M5.Power.setLed(1);
        }
      }
    } //-----------------------------------timebar----------------------------------------//
  }
}

// Time
//--Int converter 4(int) -> "04"(String)
String getString_2digit(int number) {
  if (number < 10) {
    return "0" + String(number);

  } else {
    return String(number);
  }
}
//--------------------------------

// Function to get the current time from RTC and adjust for time zone offset
static void getCurrentLocalTime(m5::rtc_datetime_t *localTime,
                                int timeZoneOffsetHours,
                                int timeZoneOffsetMinutes) {
  tm tm_struct = localTime->get_tm();
  time_t time_seconds = mktime(&tm_struct) + timeZoneOffsetHours * 3600 +
                        timeZoneOffsetMinutes * 60;
  // Convert back to tm struct
  struct tm *adjusted_tm = localtime(&time_seconds);

  // Set rtc_datetime_t with adjusted time
  localTime->set_tm(adjusted_tm);
}

// return weekday as string
static String getWeekDay(int weekday) {
  switch (weekday) {
  case 0:
    return "Sunday";
  case 1:
    return "Monday";
  case 2:
    return "Tuesday";
  case 3:
    return "Wednesday";
  case 4:
    return "Thursday";
  case 5:
    return "Friday";
  case 6:
    return "Saturday";
  default:
    return "Err";
  }
}

void sync_time_serial() {
  String unix;
  Serial.println("Sync time");
  time_t t = time(0);
  bool got_data = false;

  while (time(0) < t + 25) {
    if (Serial.available() > 0) {
      unix = Serial.readStringUntil('\n');
      unix.trim();
      got_data = true;
      break;
    } else {
      delay(10);
    }
  }
  if (!got_data) {
    Serial.println("Timeout while waiting for data");
    return;
  }
  struct timeval tv;
  tv.tv_sec = unix.toInt();
  tv.tv_usec = 0; // Microseconds
  settimeofday(&tv, nullptr);
  M5.Rtc.setDateTime(gmtime(&tv.tv_sec));
}

void Time_screen() {
  void sync_time_wifi();
  bool connect_to_wifi();
  void disconnect_wifi();
  int sec = second() - 1;
  while (switchscreen() == false) {
    if (M5.BtnA.wasHold()) {
      sync_time_serial();
    }
    if (M5.BtnA.wasClicked()) { // ask for NTP sync
      if (connect_to_wifi()) {
        sync_time_wifi();
        disconnect_wifi();
      }
    }

    if (sec != second()) {
      // clear the screen, except the toolbar area
      M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                      bg_color);
      sec = second();

      localTime = M5.Rtc.getDateTime();
      getCurrentLocalTime(&localTime, 0, 0);

      String currentTime = getString_2digit(localTime.time.hours) + ":" +
                           getString_2digit(localTime.time.minutes) + ":" +
                           getString_2digit(localTime.time.seconds);

      if (current_screen == STICKC) {
        M5.Lcd.setFont(&beta10pt7b);
        M5.Lcd.setCursor(10, 30);
      } else {
        M5.Lcd.setFont(&mishmash21pt7b);
        M5.Lcd.setCursor(13, 32);
      }
      M5.Lcd.setTextColor(txt_color, bg_color);
      M5.Lcd.print(currentTime);

      String currentDate = getString_2digit(localTime.date.date) + "/" +
                           getString_2digit(localTime.date.month) + "/" +
                           String(localTime.date.year);
      if (current_screen == STICKC) {
        M5.Lcd.setFont(&beta10pt7b);
        M5.Lcd.setCursor(10, 50);
        M5.Lcd.print(currentDate);
      } else {
        // print also weekday on bigger screen
        M5.Lcd.setFont(&beta10pt7b);
        M5.Lcd.setCursor(13, 78);
        M5.Lcd.print(getWeekDay(localTime.date.weekDay));

        M5.Lcd.setFont(&beta15pt7b); // todo set 15pt font
        M5.Lcd.setCursor(13, 98);
        M5.Lcd.print(currentDate);
      }
    }
  }
}

// WiFi screen

// DNS Server for Captive Portal
DNSServer dnsServer;
const byte DNS_PORT = 53;
bool _dnsStarted = false;

// NTP servers
char ntp1[32] = "pool.ntp.org";
char ntp2[32] = "time.google.com";
char ntp3[32] = "time.aws.com";

// Captive portal redirect handler
void handleCaptivePortal() {
  previousMillis = millis();
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

// Serve a simple redirect page for captive portal detection
void handleCaptiveDetect() {
  previousMillis = millis();
  String html = "<!DOCTYPE html><html><head><meta http-equiv='refresh' "
                "content='0;url=http://192.168.4.1/'></head><body><a "
                "href='http://192.168.4.1/'>Click here to configure "
                "OXOTP</a></body></html>";
  server.send(200, "text/html", html);
}

// Android captive portal detection (expects 204 response, we send redirect
// instead)
void handleGenerate204() {
  previousMillis = millis();
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

bool connect_to_wifi() {
  Wifi_Mode = NVS.getString("wifiMode"); // Default mode
  if (Wifi_Mode == "AP") {
#ifdef DEBUG
    Serial.println("WiFi mode == AP, can't connect");
#endif
    return false;
  }
  if (WiFi.status() == WL_CONNECTED) {
#ifdef DEBUG
    Serial.println("Already connected");
#endif
    return true;
  }
  Wifi_SSID = NVS.getString("wifi_ssid");
  Wifi_PASSWORD = NVS.getString("wifi_password");
#ifdef DEBUG
  Serial.println("Starting in STA mode");
#endif
  WiFi.mode(WIFI_STA);
  WiFi.begin(Wifi_SSID, Wifi_PASSWORD);
#ifdef DEBUG
  Serial.println("Try Connecting to " + Wifi_SSID);
#endif

  // Wait for the connection to complete
  unsigned long startTime = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    // If the connection doesn't complete within 10 seconds, break the loop
    if (millis() - startTime > 10000) {
      break;
    }
  }
#ifdef DEBUG
  Serial.println("Connection status: " + String(WiFi.status()));
  Serial.println("Connected to " + Wifi_SSID +
                 " with IP: " + WiFi.localIP().toString());
#endif
  return (WiFi.status() == WL_CONNECTED);
}

void disconnect_wifi() {
#ifdef DEBUG
  Serial.printf("WiFi.status == %d\r\n", WiFi.status());
  Serial.println("Disconnecting WiFi");
#endif
  if (_dnsStarted) {
    dnsServer.stop();
    _dnsStarted = false;
  }
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
#ifdef DEBUG
  delay(500);
  Serial.printf("WiFi.status == %d\r\n", WiFi.status());
#endif
}

void serial_config_wifi() {
  String ssid;
  String passwd;
  Serial.println("WiFi");
  time_t t = time(0);
  bool got_data = false;
  int i = 0;

  while (time(0) < t + 25) {
    if (Serial.available() > 0) {
      if (i == 0) {
        ssid = Serial.readStringUntil('\n');
        ssid.trim();
#ifdef DEBUG
        Serial.print("got: ");
        Serial.println(ssid);
#endif
        i = 1;
      } else if (i == 1) {
        passwd = Serial.readStringUntil('\n');
        passwd.trim();
        got_data = true;
#ifdef DEBUG
        Serial.print("got: ");
        Serial.println(passwd);
#endif
        break;
      }
    } else {
      delay(10);
    }
  }
  if (!got_data) {
    Serial.println("Timeout while waiting for data");
    return;
  }
  Wifi_SSID = ssid;
  NVS.setString("wifi_ssid", ssid);
  Wifi_PASSWORD = passwd;
  NVS.setString("wifi_password", passwd);
  Wifi_Mode = "STA";
  NVS.setString("wifiMode", Wifi_Mode);
}

void sync_time_wifi() {
  if (Wifi_Mode == "AP" || Wifi_SSID == "") {
    Serial.println("can't use NTP when is not connected to WiFi");
    return;
  }
#ifdef DEBUG
  Serial.println("Connecting to WiFi for time sync");
#endif
  if (!connect_to_wifi()) {
    Serial.println("can't use NTP when is not connected to WiFi");
    return;
  }

  int cnt = 0;
  struct tm timeInfo;
  while (!getLocalTime(&timeInfo) && cnt++ < 10) {
#ifdef DEBUG
    Serial.print(".");
#endif
    delayMicroseconds(100);
  }
#ifdef DEBUG
  Serial.printf("Before Sync: %02d:%02d:%02d\r\n", timeInfo.tm_hour,
                timeInfo.tm_min, timeInfo.tm_sec);

  Serial.print("\r\n");
  Serial.println("Sync time using NTP");
#endif
  configTime(0, 0, ntp1, ntp2, ntp3);
  delay(1600);

  while (!getLocalTime(&timeInfo) && cnt++ < 10) {
#ifdef DEBUG
    Serial.print(".");
#endif
    delayMicroseconds(100);
  }
#ifdef DEBUG
  Serial.print("\r\n");
#endif
  if (cnt < 10) {
    // Write the synced time into the M5StickC Plus2 hardware RTC
    M5.Rtc.setDateTime(&timeInfo);
#ifdef DEBUG
    Serial.println("NTP synced");
    Serial.printf("After Sync: %02d:%02d:%02d\r\n", timeInfo.tm_hour,
                  timeInfo.tm_min, timeInfo.tm_sec);
#endif
    time_t unix = mktime(&timeInfo);
    NVS.setInt("last_time_synced", (int)unix);
  } else {
    Serial.println("NTP Sync Failed!");
  }

  disconnect_wifi();
}

bool validate_jsondata() {
  if (!jsondata["id"].is<int>())
    return false;
  if (!jsondata["label"].is<String>())
    return false;
  if (!jsondata["user"].is<String>())
    return false;
  if (!jsondata["data"].is<JsonArray>())
    return false;

  int hmac_length = jsondata["hmac_length"];
  if (hmac_length > 64 || hmac_length < 5) {
    return false;
  }
  int id = jsondata["id"];
  if (id < 1 || id > 30) {
    return false;
  }
  if (jsondata["data"].size() != hmac_length)
    return false;
  /*  if (!jsondata["label"].isString() || jsondata["label"].length() > 64)
      return false;
    if (!jsondata["user"].isString() || jsondata["user"].length() > 64)
      return false;*/
  return true;
}

#define MAX_CONTENT_LENGTH 400
bool validate_size() {
  String body = server.arg(0);
  if (body.length() > MAX_CONTENT_LENGTH) {
    server.send(413, "text/plain", "Payload Too Large");
    return false;
  }
  return true;
}

void web_server() {
  //----- start server
  server.enableCORS();
  server.enableCrossOrigin();

  // ---- Captive Portal Detection URLs ----
  // These URLs are checked by devices to detect captive portals

  // Android
  server.on("/generate_204", HTTP_GET, handleGenerate204);
  server.on("/gen_204", HTTP_GET, handleGenerate204);
  server.on("/connecttest.txt", HTTP_GET, handleCaptiveDetect); // Windows
  server.on("/ncsi.txt", HTTP_GET, handleCaptiveDetect);        // Windows

  // iOS / Apple
  server.on("/hotspot-detect.html", HTTP_GET, handleCaptiveDetect);
  server.on("/library/test/success.html", HTTP_GET, handleCaptiveDetect);

  // Firefox
  server.on("/success.txt", HTTP_GET, handleCaptiveDetect);
  server.on("/canonical.html", HTTP_GET, handleCaptiveDetect);

  // Catch-all for any unhandled requests (redirect to main page)
  server.onNotFound([]() {
    // If it's a captive portal check or unknown URL, redirect to main page
    if (Wifi_Mode == "AP") {
      server.sendHeader("Location", "http://192.168.4.1/", true);
      server.send(302, "text/plain", "");
    } else {
      server.send(404, "text/plain", "Not Found");
    }
  });

  // Route for serving the zipped HTML page
  server.on("/", HTTP_GET, []() {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html", index_html_gz, sizeof(index_html_gz));
  });

  // Route to load style.css file
  server.on("/css/pico.violet.min.css", HTTP_GET, []() {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/css", css_gz, sizeof(css_gz));
  });

  // Route to load the favicon.ico file
  server.on("/favicon.png", HTTP_GET, []() {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "image/png", favico_gz, sizeof(favico_gz));
  });

  server.handleClient();

  //----------------add-------------------

  // preflight OPTIONS request for the /add endpoint
  server.on("/add", HTTP_OPTIONS, []() { server.send(200); });
  server.on("/add", HTTP_POST, []() {
    if (!validate_size())
      return;
    previousMillis = millis();
    jsondata.clear();
    deserializeJson(jsondata, server.arg(0));
    if (!validate_jsondata()) {
      server.send(503);
      return;
    }
    int hmac_length = jsondata["hmac_length"];
      if (hmac_length < 1 || hmac_length > 64) {
	      Serial.println("Invalid data");
	      M5.Power.powerOff();
      }
    uint8_t hmacKey[hmac_length] = {};
    int j = 0;
    int k = 0;
    int id = jsondata["id"];
    String text;
    {
      String s1 = jsondata["label"];
      String s2 = jsondata["user"];
      text = s1 + s2;
    }

#ifdef DEBUG
    Serial.print("Text: ");
    Serial.println(text);
    Serial.print("HMAC1: ");
    for (int i = 0; i < hmac_length; i++) {
      Serial.printf("%02X ", (uint8_t)jsondata["data"][i]);
    }
    Serial.println("");
#endif
    uint8_t hmacKey_in[hmac_length] = {};
    for (int i = 0; i < hmac_length; i++) {
      hmacKey_in[i] = (uint8_t)jsondata["data"][i];
    }
    nvram_aes_ctr((const uint8_t *)hmacKey_in, hmacKey, hmac_length, key, id,
                  text.c_str(), text.length());
#ifdef DEBUG
    Serial.print("HMAC2: ");
    for (int i = 0; i < hmac_length; i++) {
      Serial.printf("%02X ", hmacKey[i]);
    }
    Serial.println("");
#endif

    String otpBool = jsondata["id"];
    otpBool = "B" + otpBool;

    if (NVS.getInt(otpBool) == 0) {
      String otpUser = jsondata["id"];
      otpUser = "U" + otpUser;
      String otpLabel = jsondata["id"];
      otpLabel = "L" + otpLabel;

      NVS.setInt(otpBool, 1);
      NVS.setString(otpUser, jsondata["user"]);
      NVS.setString(otpLabel, jsondata["label"]);

      String otpDigits = jsondata["id"];
      otpDigits = "D" + otpDigits;
      NVS.setInt(otpDigits,
                 normalizeOTPDigits(jsondata["digits"] | OTP_DIGITS_DEFAULT));

      NVS.setBlob(jsondata["id"], hmacKey, hmac_length);
#ifdef DEBUG
      Serial.println("");
      Serial.print("Save HMAC2: ");
      for (int i = 0; i < hmac_length; i++) {
        Serial.printf("%02X ", hmacKey[i]);
      }
      Serial.println("");
      NVS.getBlob(jsondata["id"], hmacKey, hmac_length);
      Serial.print("Read HMAC2: ");
      for (int i = 0; i < hmac_length; i++) {
        Serial.printf("%02X ", hmacKey[i]);
      }
      Serial.println("");
#endif

      server.send(200, " text/html", "OK");

    } else {
      server.send(200, " text/html", "ALREADY EXIST");
    }
  });

  //----------------delete-------------------

  server.on("/delete", HTTP_OPTIONS, []() { server.send(200); });

  server.on("/delete", HTTP_POST, []() {
    if (!validate_size())
      return;
    previousMillis = millis();
    jsondata.clear();

    server.send(200, " text/html", "OK");
    deserializeJson(jsondata, server.arg(0));
    int id = jsondata["id"];

    String otpBool = jsondata["id"];
    otpBool = "B" + otpBool;

    String otpUser = jsondata["id"];
    otpUser = "U" + otpUser;

    String otpLabel = jsondata["id"];
    otpLabel = "L" + otpLabel;

    String otpDigits = jsondata["id"];
    otpDigits = "D" + otpDigits;

    NVS.erase(otpBool);
    NVS.erase(otpLabel);
    NVS.erase(otpUser);
    NVS.erase(otpDigits);
    NVS.erase(String(id));
  });

  //----------------unix--------------                 set time with UNIX
  // handle preflight OPTIONS request
  server.on("/unix", HTTP_OPTIONS, []() { server.send(200); });
  server.on("/unix", HTTP_POST, []() {
    if (!validate_size())
      return;
    previousMillis = millis();
    jsondata.clear();

    deserializeJson(jsondata, server.arg(0));
    time_t unix = jsondata["unix"];
    setTime(unix);

    // from unix to rtc_datetime_t
    tm *tm_struct = gmtime(&unix);

    M5.Rtc.setDateTime(tm_struct);

    // Store last sync time for drift detection
    NVS.setInt("last_time_synced", (int)unix);

    server.send(200, "text/html", "OK");
  });

  //----------------getOTPs--------------              get the OXOTP list
  server.on("/getOTPs", HTTP_GET, []() {
    previousMillis = millis();
    jsondata.clear();
    int json_counter = 0;
    JsonArray data = jsondata["OTPs"].to<JsonArray>();

    for (int i = 0; i < maxOTPs; i++) {
      String otpBool = "B" + String((i + 1));
      int id = NVS.getInt(otpBool);

      if (id == 1) {
        jsondata["OTPs"][json_counter]["id"] = (i + 1);
        String otpLabel = "L" + String((i + 1));
        jsondata["OTPs"][json_counter]["L"] = NVS.getString(otpLabel);
        String otpUser = "U" + String((i + 1));
        jsondata["OTPs"][json_counter]["U"] = NVS.getString(otpUser);
        jsondata["OTPs"][json_counter]["D"] = getOTPDigits(i + 1);
        json_counter++;
      }
    }

    String dataout = "";
    serializeJson(jsondata, dataout);

    server.send(200, "text/html", dataout);
  });

  // -----------------setWifi-----------------            set the wifi
  // settings
  server.on("/setWifi", HTTP_OPTIONS, []() { server.send(200); });

  server.on("/setWifi", HTTP_POST, []() {
    if (!validate_size())
      return;
    jsondata.clear();
    deserializeJson(jsondata, server.arg(0));

    if (!jsondata["mode"].isNull()) {
      String _mode = jsondata["mode"];
      NVS.setString("wifiMode", _mode);
      Wifi_Mode = _mode;
    }

    if (!jsondata["ssid"].isNull()) {
      String _ssid = jsondata["ssid"];
      NVS.setString("wifi_ssid", _ssid);
      Wifi_SSID = _ssid;
    }

    if (!jsondata["password"].isNull()) {
      String _pass = jsondata["password"];
      NVS.setString("wifi_password", _pass);
      Wifi_PASSWORD = _pass;
    }

    server.send(200, "text/html", "OK");
  });

  // endpoint for get the current wifi settings (mode, ssid)
  server.on("/getWifi", HTTP_GET, []() {
    jsondata.clear();

    jsondata["mode"] = NVS.getString("wifiMode");
    jsondata["ssid"] = NVS.getString("wifi_ssid");

    String dataout = "";
    serializeJson(jsondata, dataout);

    server.send(200, "text/html", dataout);
  });

  // Get Battery Level and Charging Status
  server.on("/getBattery", HTTP_GET, []() {
    jsondata.clear();

    float voltage = M5.Power.getBatteryVoltage();
    float percentage = M5.Power.getBatteryLevel();
    bool charging = M5.Power.isCharging();

    jsondata["voltage"] = voltage;
    jsondata["percentage"] = percentage;
    jsondata["charging"] = charging;

    String dataout = "";
    serializeJson(jsondata, dataout);

    server.send(200, "text/html", dataout);
  });

  // Set the LCD Brightness and timeout
  server.on("/setScreen", HTTP_OPTIONS, []() { server.send(200); });

  server.on("/setScreen", HTTP_POST, []() {
    if (!validate_size())
      return;
    jsondata.clear();
    deserializeJson(jsondata, server.arg(0));

    if (!jsondata["brightness"].isNull()) {
      int _brightness = jsondata["brightness"];
      // clamp the brightness value between 10 and 255
      _brightness = constrain(_brightness, 10, 255);
      M5.Lcd.setBrightness(_brightness);
      lcd_brightness = _brightness;

      // save the brightness value to the NVS
      NVS.setInt("lcd_brightness", _brightness);
    }

    if (!jsondata["timeout"].isNull()) {
      int _timeout = jsondata["timeout"];
      if (_timeout <= 0) {
        _timeout = -1;
      } else {
        _timeout = _timeout * 1000;
      }

      timeout_ScreenOn = _timeout;
      NVS.setInt("timeout_ScreenOn", _timeout);
#ifdef DEBUG
      Serial.println("timeout_ScreenOn: " + String(timeout_ScreenOn));
#endif

      if (!jsondata["bg_color"].isNull()) {
        bg_color = jsondata["bg_color"];
        NVS.setInt("bg_color", bg_color);
      }

      if (!jsondata["txt_color"].isNull()) {
        txt_color = jsondata["txt_color"];
        NVS.setInt("txt_color", txt_color);
      }
      M5.Lcd.fillScreen(bg_color);
      M5.Lcd.setTextColor(txt_color, bg_color);
    }

    server.send(200, "text/html", "OK");
  });

  // Get the current LCD Brightness and timeout in seconds
  server.on("/getScreen", HTTP_GET, []() {
    jsondata.clear();

    jsondata["brightness"] = lcd_brightness;
    int _timeout = timeout_ScreenOn == UINT32_MAX ? 0 : timeout_ScreenOn / 1000;
    jsondata["timeout"] = _timeout

    jsondata["bg_color"] = bg_color;
    jsondata["txt_color"] = txt_color;

    String dataout = "";
    serializeJson(jsondata, dataout);

    server.send(200, "text/html", dataout);
  });

  //----------------factoryReset--------------

  // Handle preflight OPTIONS
  server.on("/factoryReset", HTTP_OPTIONS, []() { server.send(200); });

  server.on("/factoryReset", HTTP_POST, []() {
    if (!validate_size())
      return;
    jsondata.clear();
    deserializeJson(jsondata, server.arg(0));
    String data1 = jsondata["data"];

    server.send(200, " text/html", "OK");
    NVS.eraseAll();
    ESP.restart();
  });

  server.begin();
#ifdef DEBUG
  Serial.println("HTTP server started");
#endif
}

int wifi_ap_mode(const char *ssid, const char *pass) {
  // Use supplied SSID, or build the default OXOTP_<last-6-mac-chars> SSID.
  String ssid_str = (ssid == NULL) ? String("") : String(ssid);

  if (ssid_str.length() == 0) {
    String macaddr = String(WiFi.macAddress());
    macaddr.replace(":", "");
    macaddr = macaddr.substring(6); // same rule as in Wifi_screen()
    ssid_str = "OXOTP_" + macaddr;
  }

  // Use supplied password, or generate an 8-character random password.
  String pass_str = (pass == NULL) ? String("") : String(pass);

  if (pass == NULL || pass_str.length() == 0) {
    pass_str.reserve(10);
    pass_str = "";

    static const char pass_chars[] =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    int alphabet_len = (int)(sizeof(pass_chars) - 1);

    for (int i = 0; i < 10; i++) {
      pass_str += pass_chars[random(0, alphabet_len)];
    }
  }

  // RAM-only runtime state. These are not saved to NVS here.
  Wifi_SSID = ssid_str;
  Wifi_PASSWORD = pass_str;
  Wifi_Mode = "AP";

  // Turn on AP mode. No NVS.setString / NVS.setInt / NVS.setBlob calls.
  WiFi.mode(WIFI_AP);

  if (!WiFi.softAP(ssid_str.c_str(), pass_str.c_str())) {
    return -1; // AP failed to start
  }

  return 0; // AP started successfully
}

void Wifi_screen() {
  // -------  GET THE WIFI SETTINGS --------- //
  String pass_static = ""; // Default password
  pass_static = NVS.getString("wifi_password");

  Wifi_Mode = NVS.getString("wifiMode"); // Default mode

  if (Wifi_Mode == "") {
    Wifi_Mode = "AP"; // if the mode is not set, default to AP mode
  }

  if (Wifi_Mode == "AP") {
    const char *pass = NULL;
    if (pass_static.length() > 0)
      pass = pass_static.c_str();
    wifi_ap_mode(NULL, pass);
  } else {
    Wifi_SSID = NVS.getString("wifi_ssid");
  }

  if (Wifi_PASSWORD.length() < 1 || Wifi_PASSWORD.length() > 64) {
	  Serial.println("Invalid data");
	  M5.Power.powerOff();
  }
  char password[Wifi_PASSWORD.length() + 1];
  Wifi_PASSWORD.toCharArray(password, Wifi_PASSWORD.length() + 1);

display_wifi: // used with goto for temporary WiFi AP mode
  // clear the screen, except the toolbar area
  M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                  bg_color);
  show_wait_icon();

  //-------  START WIFI  --------- //
  if (Wifi_Mode == "AP") {
    // Start DNS server for captive portal (redirect all DNS to this IP)
    dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
    _dnsStarted = true;
#ifdef DEBUG
    Serial.println("Captive portal DNS started");
#endif
  } else if (Wifi_Mode != "AP" && Wifi_SSID != "") {
    bool connected = connect_to_wifi();
    // If the connection failed, fallback to AP mode
    if (!connected) {
      const char *pass = NULL;
      if (pass_static.length() > 0)
        pass = pass_static.c_str();
      wifi_ap_mode(NULL, pass);
      // Start DNS server for captive portal
      dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
      _dnsStarted = true;
#ifdef DEBUG
      Serial.println("Captive portal DNS started (fallback)");
#endif
    }
  }

  // use random mdns to resolve the hostname
  String name = "T";
  static const char _chars[] = "CDEFXRTLSUVPCNM";
  int alphabet_len = (int)(sizeof(_chars) - 1);

  for (int i = 0; i < 4; i++) {
    name += _chars[random(0, alphabet_len)];
  }

  if (MDNS.begin(name)) {
#ifdef DEBUG
    Serial.print("mDNS responder started with ");
    Serial.println(name);
#endif
    _mdnsStarted = true;
  } else {
#ifdef DEBUG
    Serial.println("Error setting up mDNS responder!");
#endif
    _mdnsStarted = false;
  }

  // clear the wait icon
  clear_wait_icon();

  // print the wifi settings in the screen
  if (current_screen == STICKC) {
    M5.Lcd.setFont(&beta8pt7b);
    M5.Lcd.setCursor(10, 15);
  } else {
    M5.Lcd.setFont(&beta10pt7b);
    M5.Lcd.setCursor(9, 36);
  }
  M5.Lcd.print("CONNECT TO:");

  if (current_screen == STICKC) {
    M5.Lcd.setFont(&beta5pt7b);
    M5.Lcd.setCursor(10, 30);
  } else {
    M5.Lcd.setFont(&beta8pt7b);
    M5.Lcd.setCursor(10, 60);
  }
  M5.Lcd.print(Wifi_SSID);

  if (current_screen == STICKC) {
    M5.Lcd.setFont(&beta5pt7b);
    M5.Lcd.setCursor(10, 43);
  } else {
    M5.Lcd.setFont(&beta8pt7b);
    M5.Lcd.setCursor(10, 90);
  }

  // we don't want to show the password in the screen if not in AP mode
  // only for M5StickC Plus 2
  if (Wifi_Mode == "AP") {
    M5.Lcd.print(Wifi_PASSWORD);

    if (current_screen == STICKCPLUS2) {
      M5.Lcd.setFont(&beta5pt7b);
      M5.Lcd.setCursor(10, 110);
      M5.Lcd.print("Auto-popup on connect");
    }
  } else {
    if (_mdnsStarted) {
      M5.Lcd.print(String("goto: ") + name + String(".local"));
    } else {
      M5.Lcd.print(WiFi.localIP().toString());
    }
  }

  web_server();

  // serve from here, because this is screen related
  while (switchscreen() == false) {
    if (M5.BtnA.wasHold()) {
      serial_config_wifi();
    }
    if (M5.BtnA.wasClicked()) { // temporary enable WiFi AP
      wifi_ap_mode(NULL, NULL);
      if (_mdnsStarted) {
        MDNS.end();
        _mdnsStarted = false;
      }
      if (_dnsStarted) {
        dnsServer.stop();
        _dnsStarted = false;
      }
      server.stop();
      goto display_wifi; // not very beautiful, but
    }
    // Process DNS requests for captive portal
    if (_dnsStarted) {
      dnsServer.processNextRequest();
    }
    server.handleClient();
  }
  // Cleanup when leaving screen
  if (_mdnsStarted) {
    MDNS.end();
    _mdnsStarted = false;
  }
  if (_dnsStarted) {
    dnsServer.stop();
    _dnsStarted = false;
  }
  server.stop();
  disconnect_wifi();
}

// Time adjust screen

// Time drift correction screen - adjust RTC by minutes and seconds

#define DRIFT_DOUBLE_TAP_MS 600
#define DRIFT_LONG_PRESS_MS 500

void Time_drift_screen() {
  bool firstloadScreen = true;
  int8_t adjust_minutes = 0;
  int8_t adjust_seconds = 0;
  uint8_t selected_field = 0; // 0 = minutes, 1 = seconds
  int8_t last_adj_m = 0;
  int8_t last_adj_s = 0;
  uint8_t last_sel = 255;

  bool btn_was_down = false;
  uint32_t last_release_ms = 0;
  bool long_press_handled = false;
  bool pending_redraw = false;

  while (switchscreen() == false) {
    M5.update();

    if (pending_redraw) {
      pending_redraw = false;
      last_adj_m = adjust_minutes;
      last_adj_s = adjust_seconds;
      last_sel = selected_field;
      M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                      bg_color);
      if (current_screen == STICKC) {
        M5.Lcd.setFont(&beta8pt7b);
        M5.Lcd.setCursor(5, 25);
      } else {
        M5.Lcd.setFont(&beta10pt7b);
        M5.Lcd.setCursor(5, 30);
      }
      M5.Lcd.setTextColor(txt_color, bg_color);
      M5.Lcd.print("Fix Time Drift");
      localTime = M5.Rtc.getDateTime();
      getCurrentLocalTime(&localTime, 0, 0);
      String currentTime = getString_2digit(localTime.time.hours) + ":" +
                           getString_2digit(localTime.time.minutes) + ":" +
                           getString_2digit(localTime.time.seconds);
      if (current_screen == STICKC) {
        M5.Lcd.setFont(&beta8pt7b);
        M5.Lcd.setCursor(5, 45);
      } else {
        M5.Lcd.setFont(&beta10pt7b);
        M5.Lcd.setCursor(5, 55);
      }
      M5.Lcd.print(currentTime);
      if (current_screen == STICKC) {
        M5.Lcd.setFont(&beta5pt7b);
        M5.Lcd.setCursor(5, 65);
      } else {
        M5.Lcd.setFont(&beta8pt7b);
        M5.Lcd.setCursor(5, 85);
      }
      M5.Lcd.setTextColor(selected_field == 0 ? TFT_YELLOW : txt_color,
                          bg_color);
      M5.Lcd.printf("Minutes: %+d", (int)adjust_minutes);
      if (current_screen == STICKC) {
        M5.Lcd.setCursor(5, 80);
      } else {
        M5.Lcd.setCursor(5, 105);
      }
      M5.Lcd.setTextColor(selected_field == 1 ? TFT_YELLOW : txt_color,
                          bg_color);
      M5.Lcd.printf("Seconds: %+d", (int)adjust_seconds);
      if (current_screen == STICKCPLUS2) {
        M5.Lcd.setFont(&beta5pt7b);
        M5.Lcd.setTextColor(txt_color, bg_color);
        M5.Lcd.setCursor(5, 130);
        M5.Lcd.print("A:change field  B:next");
      }
    }

    uint32_t now_ms = millis();
    bool btn_down = M5.BtnA.isPressed();

    // Long press: decrement (fire once per hold)
    if (btn_down && M5.BtnA.pressedFor(DRIFT_LONG_PRESS_MS) &&
        !long_press_handled) {
      long_press_handled = true;
      btn_was_down = true;

      time_t t;
      if (selected_field == 0) {
        adjust_minutes--;
        adjust_minutes = (adjust_minutes < -59) ? -59 : adjust_minutes;
        tm rtc_tm = M5.Rtc.getDateTime().get_tm();
        t = mktime(&rtc_tm);
        t -= 60;
      } else {
        adjust_seconds -= 10;
        adjust_seconds = (adjust_seconds < -59) ? -59 : adjust_seconds;
        tm rtc_tm = M5.Rtc.getDateTime().get_tm();
        t = mktime(&rtc_tm);
        t -= 10;
      }
      struct tm *adj = localtime(&t);
      M5.Rtc.setDateTime(adj);
      setTime(adj->tm_hour, adj->tm_min, adj->tm_sec, adj->tm_mday,
              adj->tm_mon + 1, adj->tm_year + 1900);
      NVS.setInt("last_time_synced", (int)t);
      previousMillis = millis();
    }
    // Short press: detect release after brief hold (no long press)
    else if (btn_was_down && !btn_down && !long_press_handled) {
      bool is_double = (last_release_ms != 0 &&
                        (now_ms - last_release_ms) < DRIFT_DOUBLE_TAP_MS);

      if (is_double) {
        selected_field = 1 - selected_field;
        last_release_ms = 0;
        M5.Speaker.tone(3000, 80);
      } else {
        time_t t;
        tm rtc_tm = M5.Rtc.getDateTime().get_tm();
        t = mktime(&rtc_tm);
        if (selected_field == 0) {
          adjust_minutes++;
          adjust_minutes = (adjust_minutes > 59) ? 59 : adjust_minutes;
          t += 60;
        } else {
          adjust_seconds += 10;
          adjust_seconds = (adjust_seconds > 59) ? 59 : adjust_seconds;
          t += 10;
        }
        struct tm *adj = localtime(&t);
        M5.Rtc.setDateTime(adj);
        setTime(adj->tm_hour, adj->tm_min, adj->tm_sec, adj->tm_mday,
                adj->tm_mon + 1, adj->tm_year + 1900);
        NVS.setInt("last_time_synced", (int)t);
        M5.Speaker.tone(2000, 50);
        last_release_ms = now_ms;
      }
      previousMillis = millis();
    }

    if (!btn_down) {
      long_press_handled = false;
    }
    btn_was_down = btn_down;

    bool need_redraw = firstloadScreen || adjust_minutes != last_adj_m ||
                       adjust_seconds != last_adj_s ||
                       selected_field != last_sel;
    if (need_redraw) {
      if (firstloadScreen) {
        firstloadScreen = false;
        last_adj_m = adjust_minutes;
        last_adj_s = adjust_seconds;
        last_sel = selected_field;
        M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                        bg_color);
        if (current_screen == STICKC) {
          M5.Lcd.setFont(&beta8pt7b);
          M5.Lcd.setCursor(5, 25);
        } else {
          M5.Lcd.setFont(&beta10pt7b);
          M5.Lcd.setCursor(5, 30);
        }
        M5.Lcd.setTextColor(txt_color, bg_color);
        M5.Lcd.print("Fix Time Drift");
        localTime = M5.Rtc.getDateTime();
        getCurrentLocalTime(&localTime, 0, 0);
        String currentTime = getString_2digit(localTime.time.hours) + ":" +
                             getString_2digit(localTime.time.minutes) + ":" +
                             getString_2digit(localTime.time.seconds);
        if (current_screen == STICKC) {
          M5.Lcd.setFont(&beta8pt7b);
          M5.Lcd.setCursor(5, 45);
        } else {
          M5.Lcd.setFont(&beta10pt7b);
          M5.Lcd.setCursor(5, 55);
        }
        M5.Lcd.print(currentTime);
        if (current_screen == STICKC) {
          M5.Lcd.setFont(&beta5pt7b);
          M5.Lcd.setCursor(5, 65);
        } else {
          M5.Lcd.setFont(&beta8pt7b);
          M5.Lcd.setCursor(5, 85);
        }
        M5.Lcd.setTextColor(selected_field == 0 ? TFT_YELLOW : txt_color,
                            bg_color);
        M5.Lcd.printf("Minutes: %+d", (int)adjust_minutes);
        if (current_screen == STICKC) {
          M5.Lcd.setCursor(5, 80);
        } else {
          M5.Lcd.setCursor(5, 105);
        }
        M5.Lcd.setTextColor(selected_field == 1 ? TFT_YELLOW : txt_color,
                            bg_color);
        M5.Lcd.printf("Seconds: %+d", (int)adjust_seconds);
        if (current_screen == STICKCPLUS2) {
          M5.Lcd.setFont(&beta5pt7b);
          M5.Lcd.setTextColor(txt_color, bg_color);
          M5.Lcd.setCursor(5, 130);
          M5.Lcd.print("A:change field  B:next");
        }
      } else {
        pending_redraw = true;
      }
    }

    delay(10);
  }
}

void enterPin();
bool pin_done = false; // set when BtnB ends input
char symbols[] = "0123456789ABCDEF";
bool shuffled = true;
size_t s_ind = 0;

void shuffle_char(char *arr, size_t sz) {
  for (size_t i = sz - 2; i > 0; i--) {
    size_t j = (size_t)rand() % (i + 1);
    char tmp = arr[i];
    arr[i] = arr[j];
    arr[j] = tmp;
  }
  shuffled = true;
#ifdef DEBUG
  Serial.println(symbols);
#endif
}

void PIN_screen() {
  int derive_key_mbedtls_hkdf(const char *pin, const char *mac,
                              unsigned char *out_key);
  int lastLen = -1;
  pinLen = 0;
  pin[0] = '\0';
  pin_done = false;

  shuffle_char(symbols, sizeof(symbols));

  // fill the screen with bg color, except the toolbar
  M5.Lcd.fillRect(0, toolbar_height, screen_x, screen_y - toolbar_height,
                  bg_color);
  while (!pin_done) {
    enterPin();
  }
  pin[pinLen] = '\0';
#ifdef DEBUG
  Serial.print("PIN = ");
  Serial.println(pin);
#endif
  if (derive_key_mbedtls_hkdf(pin, mac_str, key)) {
    Serial.println("Can't derive key");
    M5.Power.powerOff();
  }
  memset(pin, 0, sizeof(pin));
}

// ---- Timing -----------------------------------------------------------
#define FLASH_MS 1000 // how long each random digit stays on screen
#define DOUBLE_MS 350 // two presses within this window = double-press

// ---- State -----------------------------------------------------------
char flashDigit = 'x';  // digit currently shown in the middle
uint32_t lastFlash = 0; // millis() when current flash started
bool show_pin = false;

// Manual press/release edge detection (no library click handlers)
bool btnDown = false;     // currently physically pressed?
uint32_t lastRelease = 0; // millis() of the previous release

// ---- Sound helpers (Speaker, not Buzzer) ------------------------------
void tick() { M5.Speaker.tone(8000, 20); }    // digit appended
void finish() { M5.Speaker.tone(6000, 120); } // input complete

// ---- Draw current state on the 128x64 screen -------------------------
void drawPin() {
  // Top: number of digits entered so far (printf overwrites in place)
  M5.Lcd.setCursor(0, 2);
  M5.Lcd.setTextSize(1);
  if (show_pin) {
    M5.Lcd.printf("Digits: %s", pin);
  } else {
    M5.Lcd.printf("Digits: %d", pinLen);
  }

  // Middle: large random digit
  M5.Lcd.setCursor(40, 18);
  M5.Lcd.setTextSize(3);
  M5.Lcd.printf("%c", flashDigit);

  // Bottom: hint
  M5.Lcd.setTextSize(1);
  M5.Lcd.setCursor(0, 52);
  M5.Lcd.printf("A=add  C=show_pin/shuffle  Dbl=done");
  if (shuffled) {
    M5.Lcd.setCursor(0, 70);
    M5.Lcd.setTextSize(2);
    M5.Lcd.print(symbols);
    shuffled = false;
  }
}

// ---- Main PIN-entry loop (call repeatedly) ---------------------------
void enterPin() {
  static int flash_ms = FLASH_MS;
  if (pin_done)
    return; // input already finished

  unsigned long currentMillis = millis();
  if (currentMillis - previousMillis >= timeout_ScreenOn) {
    M5.Power.powerOff();
  }

  M5.update();                       // refresh button state + display
  bool isDown = M5.BtnA.isPressed(); // read AFTER update => non-stale

  if (isDown != btnDown) { // btn chnaged state
    previousMillis = currentMillis;
  }
  uint32_t now = millis();

  // --- Flash a new random digit every FLASH_MS ----------------------
  if (now - lastFlash >= flash_ms) {
    flashDigit = symbols[s_ind++];
    lastFlash = now;
    if (s_ind > sizeof(symbols) - 1)
      s_ind = 0;
  }

  btnDown = isDown; // update edge state every loop

  if (!isDown) { // button is NOT held
    // A press just ended? (was down last loop, up now)
    if (M5.BtnA.wasReleased()) {
      // Decide: was this the 2nd press of a double-press?
      if (now - lastRelease < DOUBLE_MS) { // 2nd release within window
        pin_done = true; // double-press => finish, append nothing
        lastRelease = 0; // reset so a fresh press can start
        if (pinLen > 0)
          pinLen--; // remove single click
        finish();
      } else { // isolated release => single click
        if (pinLen < sizeof(pin) - 1) {
          pin[pinLen++] = flashDigit; // append the flashed digit
          shuffle_char(symbols, sizeof(symbols));
        }
        tick(); // short click = appended
      }
      lastRelease = now; // record this release for next compare
    }
  }

  if (M5.BtnB.wasPressed()) {
    show_pin = !show_pin;
    M5.Lcd.fillRect(0, 0, screen_x, toolbar_height, bg_color);
    previousMillis = currentMillis;
    s_ind = 0;
    shuffle_char(symbols, sizeof(symbols));
  }
#ifdef ARDUINO_M5STICK_C
  m5::Button_Class *btnc = &M5.BtnC;
#endif
#ifdef ARDUINO_M5STICK_C_PLUS_2
  m5::Button_Class *btnc = &M5.BtnPWR;
#endif
  if (btnc->wasPressed()) {
    flash_ms -= 200;
    if (flash_ms < FLASH_MS / 5)
      flash_ms = FLASH_MS;
  }

  drawPin(); // redraw every loop (printf overwrites)
}

/**
 * MurmurHash3 32-bit mix function for variable-length text hashing.
 * Optimized for alignment-safe reading on the ESP32.
 */
static uint32_t murmurhash3_32(const char *key, uint32_t len, uint32_t seed) {
  uint32_t h = seed;
  uint32_t c1 = 0xcc9e2d51;
  uint32_t c2 = 0x1b873593;

  int nblocks = len / 4;
  // Using safe byte copying to prevent unaligned reading exceptions
  for (int i = 0; i < nblocks; i++) {
    uint32_t k;
    memcpy(&k, key + (i * 4), 4);

    k *= c1;
    k = (k << 15) | (k >> 17);
    k *= c2;

    h ^= k;
    h = (h << 13) | (h >> 19);
    h = h * 5 + 0xe6546b64;
  }

  const uint8_t *tail = (const uint8_t *)(key + nblocks * 4);
  uint32_t k1 = 0;
  switch (len & 3) {
  case 3:
    k1 ^= tail[2] << 16;
  case 2:
    k1 ^= tail[1] << 8;
  case 1:
    k1 ^= tail[0];
    k1 *= c1;
    k1 = (k1 << 15) | (k1 >> 17);
    k1 *= c2;
    h ^= k1;
  };

  h ^= len;
  h ^= h >> 16;
  h *= 0x85ebca6b;
  h ^= h >> 13;
  h *= 0xc2b2ae35;
  h ^= h >> 16;

  return h;
}

/**
 * Generates the deterministic 16-byte IV block.
 */
#include "secret.h"
void generate_nvram_iv(uint8_t out_iv[16], uint32_t index,
                       const char *ascii_text, uint32_t text_len) {
  const uint8_t pepper[8] = PEPPER;
  uint32_t text_hash = murmurhash3_32(ascii_text, text_len, SEED);

  memcpy(&out_iv[0], &index, sizeof(index));
  memcpy(&out_iv[4], &text_hash, sizeof(text_hash));
  memcpy(&out_iv[8], pepper, 8);
}


/**
 * Using AES-CTR without auth because we don't care if HMAC is overwritten, it will just then return wrong TOTP
 * This is not primary device for OTP
 */
esp_err_t nvram_aes_ctr(const uint8_t *input, uint8_t *output, uint32_t len,
                        const uint8_t key[16], uint32_t index,
                        const char *ascii_text, uint32_t text_len) {
  mbedtls_aes_context aes_ctx;
  mbedtls_aes_init(&aes_ctx);

  // Initialize the hardware-accelerated AES context with your 128-bit key
  int ret = mbedtls_aes_setkey_enc(&aes_ctx, key, 128);
  if (ret != 0) {
    Serial.printf("Failed to set AES key: -0x%04X\n\r", -ret);
    mbedtls_aes_free(&aes_ctx);
    return ESP_FAIL;
  }

  // Generate our temporary IV based on row layout
  uint8_t iv[16];
  generate_nvram_iv(iv, index, ascii_text, text_len);

  // Tracking variables required by Mbed TLS for stream positions
  size_t nc_off = 0;
  uint8_t stream_block[16] = {0};

  // Execute the encryption.
  // This maps exactly to the ESP32's hardware Crypto Engine.
  ret = mbedtls_aes_crypt_ctr(&aes_ctx, len, &nc_off, iv, stream_block, input,
                              output);

  mbedtls_aes_free(&aes_ctx);

  if (ret != 0) {
    Serial.printf("AES-CTR operation failed: -0x%04X\n\r", -ret);
    return ESP_FAIL;
  }

  return ESP_OK;
}

int derive_key_mbedtls_hkdf(const char *pin, const char *mac,
                            uint8_t *out_key) {
  const mbedtls_md_info_t *md_info =
      mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (md_info == NULL)
    return -1;

  unsigned char prk[32]; // Pseudo-random key buffer
  unsigned char info[] = "Niste-String";
  unsigned char info_expanded[sizeof(info) + 1];

  // Step 1: HKDF-Extract -> HMAC(salt=MAC, ikm=PIN)
  int ret = mbedtls_md_hmac(md_info, (const unsigned char *)mac, strlen(mac),
                            (const unsigned char *)pin, strlen(pin), prk);
  if (ret != 0)
    return ret;

  // Step 2: HKDF-Expand -> HMAC(key=PRK, info + 0x01)
  memcpy(info_expanded, info, sizeof(info));
  info_expanded[sizeof(info)] = 0x01; // Counter byte

  unsigned char t[32];
  ret = mbedtls_md_hmac(md_info, prk, sizeof(prk), info_expanded,
                        sizeof(info_expanded), t);
  if (ret != 0)
    return ret;

  // Step 3: Extract the 16 bytes needed
  memcpy(out_key, t, 16);
  return 0;
}
