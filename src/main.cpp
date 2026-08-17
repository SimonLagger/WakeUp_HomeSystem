#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <time.h>
#include <ESP32Servo.h>

//____________________________________________
// -- Config -- 

Servo myServo;

const char* WIFI_SSID     = "Mieter-E27";
const char* WIFI_PASSWORD = "0b3r3r3ttl3b3rG";

RTC_DATA_ATTR int  alarmHour   = -1;
RTC_DATA_ATTR int  alarmMinute = -1;
RTC_DATA_ATTR bool alarmSet    = false;

// Pin and PMW Config for Summer and Light Switch 
#define RELAY_PIN   32         // Light 
#define BUZZER_PIN  33
#define PWM_CHANNEL 5
#define PWM_RES     8
#define DUTY_50     128

// Servo Settings used for Main Window opening 
const int SERVO_PIN  = 27;  
const int POS_offen  = 5;
const int POS_zu     = 100;

WebServer server(80);

//____________________________________________
// HTML for Websever 

const char* htmlPage = R"rawhtml(
<!DOCTYPE html><html><head><meta charset="UTF-8">
<title>ESP32 Alarm</title>
<style>
  body { font-family: sans-serif; display: flex; flex-direction: column;
         align-items: center; padding: 40px; background: #1a1a2e; color: #eee; }
  h2 { margin-bottom: 24px; }
  input, button { font-size: 1.2em; padding: 10px 18px; margin: 8px;
                  border-radius: 8px; border: none; cursor: pointer; }
  input { background: #16213e; color: #eee; border: 1px solid #444; }
  .btn-set  { background: #0f3460; color: #eee; }
  .btn-test { background: #e94560; color: #fff; }
  .btn-set:hover  { background: #1a4a80; }
  .btn-test:hover { background: #c73652; }
</style></head>
<body>
<h2>⏰ Alarmzeit einstellen</h2>
<form action="/set" method="GET">
  <input type="time" name="time" required>
  <button class="btn-set" type="submit">Alarm setzen</button>
</form>
<br>
<form action="/test" method="GET">
  <button class="btn-test" type="submit">🔔 Probe-Alarm</button>
</form>
</body></html>
)rawhtml";


// ___________________________________________
// Functions for Buzzer

void beep(uint32_t freq, uint32_t durationMs) {
    ledcSetup(PWM_CHANNEL, freq, PWM_RES);
    ledcWrite(PWM_CHANNEL, DUTY_50);
    delay(durationMs);
    ledcWrite(PWM_CHANNEL, 0);
}

void buzzerOff() {
    ledcWrite(PWM_CHANNEL, 0);
    ledcDetachPin(BUZZER_PIN);
    delay(500);
}

void buzzerOn() {
    ledcAttachPin(BUZZER_PIN, PWM_CHANNEL);
    ledcWrite(PWM_CHANNEL, 0);
}

void Pause(uint16_t Zeit_s) {
    delay((uint32_t)Zeit_s * 1000);
}

//______________________________________
// functions for Alarm routine 
void alarm() {

    buzzerOn();
    delay(2000);

    // Servo öffnen
    for (int pos = POS_zu; pos >= POS_offen; pos--) {
      myServo.write(pos);
      delay(25);
    }

    beep(240, 300); Pause(60);
    beep(480, 300); Pause(60);
    beep(240, 300); Pause(60);

    digitalWrite(RELAY_PIN, HIGH);
    Pause(60);
    digitalWrite(RELAY_PIN, LOW);

    beep(440,  300); delay(100);
    beep(880,  300); delay(100);
    beep(1760, 300);
    Pause(60);

    beep(440,  300); delay(100);
    beep(880,  300); delay(100);
    beep(1760, 300);
    digitalWrite(RELAY_PIN, HIGH);
}

//___________________________________________________
// synchronizes the ESP32's internal clock with Internet
// NTP (Network Time Protocol)
// 7200 = GMT offset in seconds (+2h, e.g. CEST)
// Fallback Servers --> "pool.ntp.org", "time.nist.gov" 

bool syncNTP() {
    configTime(7200, 0, "pool.ntp.org", "time.nist.gov");
    Serial.print("NTP sync");
    struct tm timeinfo;

    // polling Loop 20 x 500ms = 10s
    for (int i = 0; i < 20; i++) {   
        if (getLocalTime(&timeinfo)) {
            Serial.printf(" OK → %02d:%02d:%02d\n",
                timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
            return true;
        }
        Serial.print(".");
        delay(500);
    }
    Serial.println("Error Could not connect to NTP Server");
    buzzerOn();
    beep(1000, 200);
    buzzerOff();
    return false;
}

// Calculate how long ESP sleeps 
// system time (assumes already NTP-synced via syncNTP()).

long secondsUntilAlarm(int targetHour, int targetMin) {
    struct tm now;
    getLocalTime(&now);

    // Convert current time-of-day to seconds since midnight (0–86399)
    long nowSec   = now.tm_hour * 3600L + now.tm_min * 60 + now.tm_sec;
    
    // Convert target alarm time-of-day to seconds since midnight
    long alarmSec = targetHour  * 3600L + targetMin  * 60;
    
    // Difference between alarm time and current time
    long diff     = alarmSec - nowSec;

    if (diff <= 0) diff += 86400L;
    return diff;
}

//_____________________________________________________________
// -- Webserver -- 

void handleRoot() { server.send(200, "text/html", htmlPage); }

void handleSet() {
    if (!server.hasArg("time")) {
        server.send(400, "text/plain", "Keine Zeit angegeben");
        return;
    }
    String t    = server.arg("time");
    alarmHour   = t.substring(0, 2).toInt();
    alarmMinute = t.substring(3, 5).toInt();
    alarmSet    = true;

    String msg = "<h2>Alarm gesetzt: " + t + "</h2>"
                 "<p>ESP32 schläft jetzt bis zum Alarm.</p>";
    server.send(200, "text/html", msg);
    buzzerOn();
    beep(1000, 200);
    buzzerOff();
    delay(1000);
    server.stop();
    WiFi.softAPdisconnect(true);
}

void handleTest() {
    server.send(200, "text/html",
        "<h2>🔔 Probe-Alarm läuft...</h2><p><a href='/'>← Zurück</a></p>");
    alarm();
}


// __________________________________________________
//-- SETUP -- 

void setup() {
    Serial.begin(115200);
    delay(200);

    pinMode(RELAY_PIN, OUTPUT);
    digitalWrite(RELAY_PIN, LOW);

    // Servo immer zuerst initialisieren
    myServo.attach(SERVO_PIN);

    // Buzzer LEDC einmalig binden
    ledcSetup(PWM_CHANNEL, 1000, PWM_RES);
    ledcAttachPin(BUZZER_PIN, PWM_CHANNEL);
    ledcWrite(PWM_CHANNEL, 0);

    esp_sleep_wakeup_cause_t wakeReason  = esp_sleep_get_wakeup_cause();
    esp_reset_reason_t       resetReason = esp_reset_reason();

    // ── Kaltstart: Servo einmal auf offen ──────────
    bool coldBoot = (resetReason == ESP_RST_POWERON);
    if (coldBoot) {
        Serial.println("Kaltstart → Servo auf offen");
        // Servo öffnen
        for (int pos = POS_zu; pos >= POS_offen; pos--) {
          myServo.write(pos);
          delay(25);
        }
        delay(2000);
    }

    beep(1000, 200);

    // ── Deep Sleep Wakeup ──────────────────────────
    if (wakeReason == ESP_SLEEP_WAKEUP_TIMER && alarmSet) {
        delay(2000);

        Serial.printf("Wakeup: Verbinde mit %s...\n", WIFI_SSID);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        int tries = 0;
        while (WiFi.status() != WL_CONNECTED && tries < 30) {
            delay(500); Serial.print("."); tries++;
        }

        if (WiFi.status() == WL_CONNECTED && syncNTP()) {
            long diff = secondsUntilAlarm(alarmHour, alarmMinute);
            const long TOO_EARLY  = 5 * 60;
            const long MISSED     = 86400 - 60;

            if (diff > TOO_EARLY && diff < MISSED) {
                Serial.printf("Zu früh! Schlafe noch %ld s\n", diff);
                WiFi.disconnect(true);
                esp_sleep_enable_timer_wakeup((uint64_t)diff * 1000000ULL);
                esp_deep_sleep_start();
            }
        } else {
            Serial.println("NTP fehlgeschlagen – Alarm wird trotzdem ausgelöst");
        }

        WiFi.disconnect(true);
        alarm();
        alarmSet = false;
        return;
    }

    // ── Normaler Start: AP + Webserver ─────────────
    // Servo öffnen
        for (int pos = POS_zu; pos >= POS_offen; pos--) {
          myServo.write(pos);
          delay(25);
        }
    delay(2000);

    Serial.println("Starte Access Point...");
    WiFi.softAP("ESP32-Alarm", "12345678");
    Serial.printf("AP IP: %s\n", WiFi.softAPIP().toString().c_str());

    server.on("/",     handleRoot);
    server.on("/set",  handleSet);
    server.on("/test", handleTest);
    server.begin();

    while (!alarmSet) {
        server.handleClient();
        delay(10);
    }

    // ── WLAN + NTP ─────────────────────────────────
    Serial.printf("Verbinde mit %s...\n", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    int tries1 = 0;
    while (WiFi.status() != WL_CONNECTED && tries1 < 30) {
        delay(500); Serial.print("."); tries1++;
    }
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\nWLAN fehlgeschlagen!");
        return;
    }
    if (!syncNTP()) return;

    for (int pos = POS_offen; pos <= POS_zu; pos++) {
      myServo.write(pos);
      delay(25);  // ~1.4 Sekunden für den ganzen Weg
    }   

    // ── Deep Sleep ─────────────────────────────────
    long sleepSec = secondsUntilAlarm(alarmHour, alarmMinute);
    Serial.printf("Schlafe %ld Sekunden\n", sleepSec);
    esp_sleep_enable_timer_wakeup((uint64_t)sleepSec * 1000000ULL);
    esp_deep_sleep_start();
}

void loop() {}