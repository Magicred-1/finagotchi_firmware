/*
  ota.cpp — OTA mode: a stripped-down firmware-update environment the device
  reboots into after an update is confirmed (see ota.h for the why).

  Nothing from the normal firmware is up: no BLE, no LVGL, no pet, no poll
  tasks. The progress screen is drawn with raw TFT_eSPI text (the same
  direct-to-TFT approach as the boot splash in main.cpp). Wi-Fi credentials
  come from NVS (app-provisioned "fina"/wssid+wpass) with the config.h
  compile-time defaults as fallback — the same sources loadWiFiCreds() uses.

  Security (OTA.md §6): the download goes over HTTPS validated against the
  pinned ISRG Root X1 (api_root_ca.h) — never setInsecure() — and the
  written image is SHA-256-checked against the manifest before
  Update.end(true) flips the boot slot. That means the manifest's url must
  terminate TLS with a Let's Encrypt-issued cert (api.finagotchi.app or an
  LE-fronted bucket); a raw github.com asset URL would fail validation.

  Boot safety is Tier 1 (OTA.md §5): Update only flips the boot partition
  after the full image verifies, so an interrupted/corrupt download always
  boots the old app. Tier 2 (bootloader rollback) remains future work.

  NVS marker (namespace "fina"): otaPend (u8), otaUrl, otaSha, otaSize,
  otaVer, otaTries (u8 attempt counter — a poisoned manifest must not boot
  loop the device, so after OTA_MAX_TRIES failures the marker is dropped
  and the device boots normally).
*/

#include "board.h"
// mbedTLS 3 (core 3) dropped the *_ret names; they return int in both.
#if FG_ARDUINO3
#define FG_SHA256_STARTS mbedtls_sha256_starts
#define FG_SHA256_UPDATE mbedtls_sha256_update
#define FG_SHA256_FINISH mbedtls_sha256_finish
#else
#define FG_SHA256_STARTS mbedtls_sha256_starts_ret
#define FG_SHA256_UPDATE mbedtls_sha256_update_ret
#define FG_SHA256_FINISH mbedtls_sha256_finish_ret
#endif
#include "boot_screen.h"
#include "ota.h"

#include <WiFi.h>
#include <esp_wifi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <time.h>
#include "config.h"
#include "api_root_ca.h"

namespace {

constexpr uint8_t  OTA_MAX_TRIES = 3;
constexpr uint32_t WIFI_JOIN_MS = 20000;
constexpr uint32_t NTP_WAIT_MS = 6000;
constexpr uint32_t STALL_MS = 30000;      // no download progress -> fail
constexpr uint32_t ERROR_HOLD_MS = 5000;

// Battery guard (same hardware as main.cpp's gauge: LiPo/2 on GPIO5, ADC1).
// The PCB has no VBUS sense pin, so "USB connected" can't be detected —
// the guard is battery-only: no battery present = USB power = OK to flash.
constexpr uint8_t BATTERY_ADC_PIN = BOARD_BATTERY_ADC;
constexpr float   BATTERY_DIVIDER = 2.0f;
constexpr int     BATTERY_FULL_MV = 4200;
constexpr int     BATTERY_EMPTY_MV = 3000;
constexpr int     BATTERY_PRESENT_MV = 2500;
constexpr int     OTA_MIN_BATTERY_PCT = 40;

// --- progress screen (drawn without LVGL, see boot_screen.h) ------------------

struct OtaScreen {
  TFT_eSPI* tft;
  char subtitle[48];
  char line1[40], line2[40];
  int pct = 0;
  int lastPct = -1;
  bool error = false;
};

OtaScreen scr;

void screenDraw(bool everything) {
  bootscreen::Update u;
  u.subtitle = scr.subtitle;
  u.pct = scr.pct;
  u.line1 = scr.line1;
  u.line2 = scr.line2;
  u.error = scr.error;
  bootscreen::update(*scr.tft, u, everything);
}

void screenStatic(const char* subtitle) {
  strlcpy(scr.subtitle, subtitle, sizeof(scr.subtitle));
  scr.lastPct = -1;
  screenDraw(true);
}

void screenProgress(int pct) {
  if (pct == scr.lastPct) return;
  scr.pct = scr.lastPct = pct;
  scr.error = false;
  snprintf(scr.line1, sizeof(scr.line1), "%d%%", pct);
  strlcpy(scr.line2, "Keep it powered", sizeof(scr.line2));
  screenDraw(false);
}

void screenMessage(const char* line1, const char* line2, bool isError) {
  strlcpy(scr.line1, line1, sizeof(scr.line1));
  strlcpy(scr.line2, line2 ? line2 : "", sizeof(scr.line2));
  scr.error = isError;
  screenDraw(false);
}

// --- NVS marker ---------------------------------------------------------------

void clearMarker() {
  Preferences prefs;
  prefs.begin("fina", false);
  prefs.remove("otaPend");
  prefs.remove("otaUrl");
  prefs.remove("otaSha");
  prefs.remove("otaSize");
  prefs.remove("otaVer");
  prefs.remove("otaTries");
  prefs.end();
}

// Never returns: shows the error and reboots. (Not marked [[noreturn]] —
// core 2.0.17's ESP.restart() isn't, and the mismatch warns.)
// retry = transient failure (Wi-Fi, clock, network): the marker stays, so
// the next boot tries again until OTA_MAX_TRIES is spent — a brief Wi-Fi
// blip no longer silently discards the update the user confirmed. Permanent
// failures (bad manifest, hash mismatch, flash error) clear it at once.
void fail(const char* line1, const char* line2, bool retry = false) {
  Serial.printf("OTA: FAILED (%s): %s %s\n", retry ? "will retry" : "final",
                line1, line2 ? line2 : "");
  if (Update.isRunning()) Update.abort();
  screenMessage(line1, line2, true);
  if (!retry) clearMarker();
  delay(ERROR_HOLD_MS);
  ESP.restart();
}

// --- battery ------------------------------------------------------------------

// Fresh read (no EMA — OTA mode wants the value now). Returns 100 when no
// battery is present (divider reads nothing = USB power).
int batteryPercentNow() {
  analogReadResolution(12);
  analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) {
    sum += analogReadMilliVolts(BATTERY_ADC_PIN);
    delay(5);
  }
  int mv = static_cast<int>(sum / 8 * BATTERY_DIVIDER);
  if (mv < BATTERY_PRESENT_MV) return 100;
  int pct = (mv - BATTERY_EMPTY_MV) * 100 / (BATTERY_FULL_MV - BATTERY_EMPTY_MV);
  return pct < 0 ? 0 : (pct > 100 ? 100 : pct);
}

// --- Wi-Fi + clock --------------------------------------------------------------

// App-provisioned NVS credentials win over the config.h defaults (same
// precedence as main.cpp's loadWiFiCreds).
void joinWiFi() {
  Preferences prefs;
  prefs.begin("fina", true);
  String s = prefs.getString("wssid", "");
  String p = prefs.getString("wpass", "");
  prefs.end();
  if (s.length() == 0 || s.length() > 32) {
    s = WIFI_SSID;
    p = WIFI_PASS;
  }
  if (s.length() == 0) fail("No Wi-Fi saved", "set it up in the app");

  WiFi.mode(WIFI_STA);
  // Same 1-13 channel domain as the normal firmware (main.cpp
  // wifiRejoinUnlocked): without it a network on channel 12/13 that the
  // device joins fine normally is invisible in OTA mode.
  wifi_country_t country = {"01", 1, 13, WIFI_COUNTRY_POLICY_MANUAL};
  esp_wifi_set_country(&country);
  WiFi.begin(s.c_str(), p.c_str());
  screenMessage("Connecting to Wi-Fi", "", false);
  Serial.printf("OTA: joining WiFi '%s'\n", s.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_JOIN_MS) {
    esp_task_wdt_reset();
    delay(250);
  }
  if (WiFi.status() != WL_CONNECTED)
    fail("Wi-Fi join failed", "will retry", true);

  // Pinned-CA validation needs a plausible wall clock (cert validity window).
  configTzTime(TZ_POSIX, "pool.ntp.org", "time.nist.gov");
  struct tm ti;
  start = millis();
  while (millis() - start < NTP_WAIT_MS) {
    if (getLocalTime(&ti, 200) && ti.tm_year > 120) return;
    esp_task_wdt_reset();
  }
  fail("Clock sync failed", "will retry", true);
}

// --- download + flash -----------------------------------------------------------

void toHex(const uint8_t* in, size_t n, char* out) {
  static const char* DIGITS = "0123456789abcdef";   // not HEX: Arduino macro
  for (size_t i = 0; i < n; i++) {
    out[i * 2] = DIGITS[in[i] >> 4];
    out[i * 2 + 1] = DIGITS[in[i] & 0xF];
  }
  out[n * 2] = 0;
}

// Never returns: every failure path goes through fail() -> ESP.restart(),
// success ends in Update.end(true) + reboot.
void downloadAndFlash(const char* url, const char* sha256, uint32_t size) {
  // HTTPS only: the pinned CA is the transport guarantee; never fall back.
  if (strncmp(url, "https://", 8) != 0) fail("Bad update link", "not https");
  screenMessage("Downloading", "", false);
  WiFiClientSecure client;
  client.setCACert(kApiRootCa);   // pinned ISRG Root X1 — never setInsecure()
  client.setHandshakeTimeout(15);
  HTTPClient http;
  http.setTimeout(15000);
  // No redirects: a 3xx to another host must not be followed (it would
  // fail the pinned CA anyway, but this keeps the failure explicit).
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(client, url)) fail("Bad update link", "");
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    char msg[32];
    snprintf(msg, sizeof(msg), "server error %d", code);
    http.end();
    // 4xx = the file isn't there (permanent); network/5xx = retry.
    fail("Download failed", msg, code <= 0 || code >= 500);
  }
  int served = http.getSize();
  if (served > 0 && static_cast<uint32_t>(served) != size) {
    http.end();
    fail("Size mismatch", "update rejected");
  }

  if (!Update.begin(size)) {
    String err = Update.errorString();
    http.end();
    fail("Update failed", err.c_str());
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  FG_SHA256_STARTS(&sha, 0);   // 0 = SHA-256 (not 224)

  static uint8_t buf[4096];   // static: keep the loop task stack small
  uint32_t written = 0;
  uint32_t lastProgressAt = millis();
  WiFiClient* stream = http.getStreamPtr();
  while (written < size) {
    size_t want = size - written < sizeof(buf) ? size - written : sizeof(buf);
    int rd = stream->readBytes(reinterpret_cast<char*>(buf), want);
    if (rd > 0) {
      lastProgressAt = millis();
      FG_SHA256_UPDATE(&sha, buf, static_cast<size_t>(rd));
      if (Update.write(buf, static_cast<size_t>(rd)) != static_cast<size_t>(rd)) {
        mbedtls_sha256_free(&sha);
        String err = Update.errorString();
        http.end();
        fail("Flash write failed", err.c_str());
      }
      written += static_cast<uint32_t>(rd);
      screenProgress(static_cast<int>(written * 100 / size));
    } else if (millis() - lastProgressAt > STALL_MS) {
      mbedtls_sha256_free(&sha);
      http.end();
      fail("Download stalled", "will retry", true);
    }
    esp_task_wdt_reset();   // feed the watchdog each chunk
    yield();
  }
  http.end();

  // SHA-256 of the written image vs the manifest — before Update.end(true)
  // gets the chance to flip the boot slot.
  uint8_t digest[32];
  FG_SHA256_FINISH(&sha, digest);
  mbedtls_sha256_free(&sha);
  char hex[65];
  toHex(digest, sizeof(digest), hex);
  if (strcasecmp(hex, sha256) != 0) {
    Serial.printf("OTA: sha256 mismatch\n  got:  %s\n  want: %s\n", hex, sha256);
    fail("Verification failed", "update rejected");
  }

  if (!Update.end(true)) {
    String err = Update.errorString();
    fail("Update failed", err.c_str());
  }
  Serial.printf("OTA: %lu bytes written, sha256 OK — rebooting into new slot\n",
                static_cast<unsigned long>(written));
  screenProgress(100);
  screenMessage("Update complete", "Restarting", false);
  clearMarker();
  delay(1500);
  ESP.restart();
}

} // namespace

bool ota::pending() {
  Preferences prefs;
  prefs.begin("fina", true);
  bool p = prefs.getUChar("otaPend", 0) != 0;
  prefs.end();
  return p;
}

void ota::schedule(const char* url, const char* sha256,
                   uint32_t size, const char* version) {
  Preferences prefs;
  prefs.begin("fina", false);
  prefs.putUChar("otaPend", 1);
  prefs.putString("otaUrl", url);
  prefs.putString("otaSha", sha256);
  prefs.putUInt("otaSize", size);
  prefs.putString("otaVer", version);
  prefs.putUChar("otaTries", 0);
  prefs.end();
  Serial.printf("OTA: update to %s scheduled (%lu bytes) — rebooting into OTA mode\n",
                version, static_cast<unsigned long>(size));
  delay(300);   // let the serial log + any pending BLE notify flush
  ESP.restart();
}

void ota::run(TFT_eSPI& tft) {
  disableLoopWDT();   // long TLS/download phases; chunks still feed the TWDT
  // The running image got far enough to schedule this update, so it works:
  // confirm it, otherwise Update.begin() refuses to write the other slot
  // while this one is still PENDING_VERIFY (ESP_ERR_OTA_ROLLBACK_INVALID_STATE).
  esp_ota_mark_app_valid_cancel_rollback();

  scr.tft = &tft;
  Serial.println("\nOTA mode: minimal bring-up (no BLE/LVGL/pet)");

  Preferences prefs;
  prefs.begin("fina", true);
  String url = prefs.getString("otaUrl", "");
  String sha = prefs.getString("otaSha", "");
  uint32_t size = prefs.getUInt("otaSize", 0);
  String ver = prefs.getString("otaVer", "?");
  uint8_t tries = prefs.getUChar("otaTries", 0);
  prefs.end();

  // A marker that keeps failing (poisoned URL, dead server) must not loop
  // the device forever: give up and boot the normal firmware.
  if (tries >= OTA_MAX_TRIES) {
    Serial.printf("OTA: %u failed attempts, dropping marker\n", tries);
    screenStatic(ver.c_str());
    screenMessage("Update failed", "Starting normally", true);
    clearMarker();
    delay(ERROR_HOLD_MS);
    ESP.restart();
  }
  prefs.begin("fina", false);
  prefs.putUChar("otaTries", tries + 1);
  prefs.end();

  if (url.length() == 0 || sha.length() != 64 || size == 0)
    fail("Update data invalid", "check again from menu");

  char sub[48];
  snprintf(sub, sizeof(sub), "v%s  %.2f MB", ver.c_str(),
           static_cast<double>(size) / 1048576.0);
  screenStatic(sub);
  screenProgress(0);

  if (batteryPercentNow() < OTA_MIN_BATTERY_PCT)
    fail("Battery too low", "charge to 40% first");

  joinWiFi();
  downloadAndFlash(url.c_str(), sha.c_str(), size);   // never returns
}
