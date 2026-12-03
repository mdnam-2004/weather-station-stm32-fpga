/*
 * ESP32 gateway of the environmental monitoring station.
 *
 *   STM32 sensor node --UART--> FPGA packet bridge --UART--> ESP32 (this sketch)
 *
 *  1. Receives CRC-16 protected frames from the FPGA on UART2 (GPIO16).
 *  2. Shows temperature, humidity, MQ135 gas level and dust density on a
 *     1.8" ST7735S TFT and drives a warning LED when the air quality is poor.
 *  3. Publishes JSON to MQTT over WiFi (the display keeps working offline).
 *  4. Serves a dashboard at http://<ip>/ or http://weatherstation.local/
 *     with live values, history charts and link / sensor diagnostics.
 *
 * Wiring (carrier PCB):
 *   TFT CS 25, RST 26, DC 27, MOSI 14, SCK 13, VCC/LED 3V3
 *   Warning LED GPIO4 (330 Ohm, active high)
 *   UART from FPGA pin 48 -> GPIO16 (RX2)
 */
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include "web_page.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "secrets.h not found, using placeholders from secrets.h.example"
#define WIFI_SSID      "your-ssid"
#define WIFI_PASSWORD  "your-password"
#define MQTT_HOST      "192.168.1.10"
#define MQTT_PORT      1883
#endif

const char* mqtt_topic = "station/environment/data";
const char* mdns_name  = "weatherstation";
#define HISTORY_LEN 180                      // Chart samples (~6 min at 2 s)

// Pins
#define TFT_CS    25
#define TFT_RST   26
#define TFT_DC    27
#define TFT_MOSI  14
#define TFT_SCLK  13
#define LED_WARN   4
#define RXD2      16
#define TXD2      17                         // Not connected

// Display: most red 1.8" modules are BLACKTAB; try GREENTAB/REDTAB if colours are off
#define TFT_TAB       INITR_BLACKTAB
#define TFT_ROTATION  1

// Air quality thresholds
#define DUST_BAD_UGM3   150.0f
#define MQ135_BAD_RAW   2000
#define TEMP_BAD_C       40.0f
#define DATA_TIMEOUT_MS  5000                // No frame from the FPGA

// FPGA frame: [AA][ID][LEN=10][T_H][T_L][H_H][H_L][MQ_H][MQ_L][PM_H][PM_L][STATUS][LINK_ERR][CRC_H][CRC_L][55]
#define FRAME_SIZE     16
#define FRAME_LEN      10
#define ID_DATA        0x01
#define ID_TIMEOUT     0x02                  // FPGA reports a silent sensor node
#define RX_TIMEOUT_MS  50

// Sensor status flags set by the STM32
#define ST_DHT_STALE   0x01
#define ST_DHT_LOST    0x02
#define ST_MQ_FAULT    0x04
#define ST_MQ_WARMUP   0x08
#define ST_DUST_FAULT  0x10

uint8_t  rxBuffer[FRAME_SIZE];
uint8_t  bufferIndex     = 0;
uint32_t lastByteMs      = 0;
uint32_t lastFrameMs     = 0;
uint32_t lastReconnectMs = 0;
uint32_t lastStatusMs    = 0;
uint32_t frameCount      = 0;
uint32_t frameBad        = 0;
uint32_t reconnectDelay  = 5000;
bool     mdnsStarted     = false;
bool     haveData        = false;
bool     nodeTimeout     = false;

float    temperature = 0, humidity = 0, dust = 0;
uint16_t mqRaw = 0;
uint8_t  sensorStatus = 0;
uint8_t  linkErr = 0;

WiFiClient      espClient;
PubSubClient    client(espClient);
SPIClass        tftSPI(HSPI);
Adafruit_ST7735 tft(&tftSPI, TFT_CS, TFT_DC, TFT_RST);
WebServer       server(80);

struct Sample {
  uint32_t ms;
  int16_t  temp_x10;
  uint16_t hum_x10;
  uint16_t mq;
  uint16_t dust_x100;
};
Sample   history[HISTORY_LEN];
uint16_t histHead = 0, histCount = 0;

// ===================== Frame decoding =====================
// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF), same as the FPGA
uint16_t crc16_ccitt(const uint8_t* d, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint16_t)d[i] << 8;
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
  }
  return crc;
}

bool frameValid(const uint8_t* f) {
  if (f[0] != 0xAA || f[2] != FRAME_LEN || f[FRAME_SIZE - 1] != 0x55) return false;
  if (f[1] != ID_DATA && f[1] != ID_TIMEOUT) return false;
  uint16_t rxCrc = ((uint16_t)f[13] << 8) | f[14];
  return crc16_ccitt(&f[1], 12) == rxCrc;      // ID + LEN + 10 payload bytes
}

bool dataFresh() {
  return haveData && !nodeTimeout && (millis() - lastFrameMs < DATA_TIMEOUT_MS);
}

bool sensorFault() {
  return sensorStatus & (ST_DHT_LOST | ST_MQ_FAULT | ST_DUST_FAULT);
}

// Only channels with a healthy sensor can raise the air quality warning
bool isBadEnvironment() {
  if (!dataFresh()) return false;
  bool tempBad = !(sensorStatus & ST_DHT_LOST) && temperature > TEMP_BAD_C;
  bool mqBad   = !(sensorStatus & (ST_MQ_FAULT | ST_MQ_WARMUP)) && mqRaw > MQ135_BAD_RAW;
  bool dustBad = !(sensorStatus & ST_DUST_FAULT) && dust > DUST_BAD_UGM3;
  return tempBad || mqBad || dustBad;
}

// ===================== TFT (160 x 128, landscape) =====================
#define ROW_Y(i)  (24 + (i) * 22)
#define VAL_X     78

void drawStatic() {
  tft.fillScreen(ST77XX_BLACK);
  tft.fillRect(0, 0, tft.width(), 18, ST77XX_BLUE);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLUE);
  tft.setCursor(4, 5);
  tft.print("ENVIRONMENT MONITOR");

  const char* labels[4] = {"Temperature", "Humidity", "Gas MQ135", "Dust PM"};
  tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
  for (int i = 0; i < 4; i++) {
    tft.setCursor(4, ROW_Y(i) + 4);
    tft.print(labels[i]);
  }
  tft.drawFastHLine(0, 111, tft.width(), ST77XX_WHITE);
}

void drawValue(int row, const String& text, uint16_t color) {
  tft.fillRect(VAL_X, ROW_Y(row), tft.width() - VAL_X, 16, ST77XX_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(color, ST77XX_BLACK);
  tft.setCursor(VAL_X, ROW_Y(row));
  tft.print(text);
  tft.setTextSize(1);
}

void drawValues() {
  if (!haveData) {
    for (int i = 0; i < 4; i++) drawValue(i, "--", ST77XX_WHITE);
    return;
  }
  bool dhtOk = !(sensorStatus & ST_DHT_LOST);
  drawValue(0, dhtOk ? String(temperature, 1) + "C" : "ERR",
            !dhtOk ? ST77XX_YELLOW : temperature > TEMP_BAD_C ? ST77XX_RED : ST77XX_WHITE);
  drawValue(1, dhtOk ? String(humidity, 1) + "%" : "ERR", dhtOk ? ST77XX_WHITE : ST77XX_YELLOW);
  drawValue(2, (sensorStatus & ST_MQ_FAULT) ? "ERR" : String(mqRaw),
            (sensorStatus & ST_MQ_FAULT) ? ST77XX_YELLOW
            : mqRaw > MQ135_BAD_RAW ? ST77XX_RED : ST77XX_GREEN);
  drawValue(3, (sensorStatus & ST_DUST_FAULT) ? "ERR" : String((int)(dust + 0.5f)),
            (sensorStatus & ST_DUST_FAULT) ? ST77XX_YELLOW
            : dust > DUST_BAD_UGM3 ? ST77XX_RED : ST77XX_GREEN);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
  tft.setCursor(tft.width() - 34, ROW_Y(3) + 8);
  tft.print("ug/m3");
}

void drawStatusBar() {
  tft.fillRect(0, 113, tft.width(), 15, ST77XX_BLACK);
  tft.setTextSize(1);
  tft.setCursor(2, 117);

  // With WiFi, alternate with the IP address every 3 s so the dashboard is easy to find
  if (WiFi.status() == WL_CONNECTED && (millis() / 3000) % 2) {
    tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    tft.print("IP ");
    tft.print(WiFi.localIP());
  } else if (!haveData || millis() - lastFrameMs >= DATA_TIMEOUT_MS) {
    tft.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    tft.print("NO DATA FROM FPGA");
  } else if (nodeTimeout) {
    tft.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    tft.print("SENSOR NODE OFFLINE");
  } else if (isBadEnvironment()) {
    tft.setTextColor(ST77XX_RED, ST77XX_BLACK);
    tft.print("WARNING: POOR AIR");
  } else if (sensorFault()) {
    tft.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    tft.print("SENSOR FAULT");
  } else if (sensorStatus & ST_MQ_WARMUP) {
    tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
    tft.print("MQ135 WARMING UP");
  } else {
    tft.setTextColor(ST77XX_GREEN, ST77XX_BLACK);
    tft.print("AIR QUALITY GOOD");
  }

  tft.setCursor(tft.width() - 46, 117);
  if (WiFi.status() != WL_CONNECTED) {
    tft.setTextColor(ST77XX_RED, ST77XX_BLACK);
    tft.print("NO WIFI");
  } else if (!client.connected()) {
    tft.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    tft.print("WIFI");
  } else {
    tft.setTextColor(ST77XX_GREEN, ST77XX_BLACK);
    tft.print("MQTT");
  }
}

void updateWarningLed() {
  digitalWrite(LED_WARN, isBadEnvironment() ? HIGH : LOW);
}

// ===================== MQTT =====================
void publishData() {
  if (!client.connected()) return;
  char json[224];
  snprintf(json, sizeof(json),
           "{\"temp\":%.1f,\"hum\":%.1f,\"mq135\":%u,\"dust\":%.2f,\"status\":%u,"
           "\"node\":\"%s\",\"link_err\":%u,\"warning\":%s}",
           temperature, humidity, mqRaw, dust, sensorStatus,
           nodeTimeout ? "timeout" : "online", linkErr, isBadEnvironment() ? "true" : "false");
  bool ok = client.publish(mqtt_topic, json);
  Serial.printf("%s %s\n", ok ? "published" : "publish failed", json);
}

// Non-blocking: WiFi reconnects by itself; MQTT retries with back-off (5 s to 30 s)
// because each attempt can block for up to the 3 s socket timeout.
void networkMaintain() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (!mdnsStarted) {
    mdnsStarted = true;
    Serial.print("WiFi connected, dashboard: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/");
    if (MDNS.begin(mdns_name)) {
      MDNS.addService("http", "tcp", 80);
      Serial.printf("Dashboard: http://%s.local/\n", mdns_name);
    }
  }

  if (client.connected()) { client.loop(); return; }
  if (millis() - lastReconnectMs < reconnectDelay) return;
  lastReconnectMs = millis();
  String clientId = "esp32-env-" + String((uint32_t)esp_random(), HEX);
  if (client.connect(clientId.c_str())) {
    Serial.println("MQTT connected");
    reconnectDelay = 5000;
  } else {
    Serial.printf("MQTT connect failed, rc=%d\n", client.state());
    reconnectDelay = (reconnectDelay >= 15000) ? 30000 : reconnectDelay * 2;
  }
}

// ===================== Web server =====================
void storeSample(const uint8_t* f) {
  Sample& s   = history[histHead];
  s.ms        = millis();
  s.temp_x10  = (int16_t)(((uint16_t)f[3] << 8) | f[4]);
  s.hum_x10   = ((uint16_t)f[5] << 8) | f[6];
  s.mq        = ((uint16_t)f[7] << 8) | f[8];
  s.dust_x100 = ((uint16_t)f[9] << 8) | f[10];
  histHead = (histHead + 1) % HISTORY_LEN;
  if (histCount < HISTORY_LEN) histCount++;
}

void handleRoot() {
  server.sendHeader("Cache-Control", "no-cache");
  server.send(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleData() {
  char buf[640];
  int n = snprintf(buf, sizeof(buf),
      "{\"seq\":%lu,\"bad\":%lu,\"uptime\":%lu,\"rssi\":%d,\"ip\":\"%s\","
      "\"mqtt\":%s,\"warning\":%s,\"timeout\":%d,\"node\":\"%s\",\"status\":%u,\"link_err\":%u,"
      "\"lim\":{\"temp\":%.1f,\"mq135\":%d,\"dust\":%.1f}",
      (unsigned long)frameCount, (unsigned long)frameBad,
      (unsigned long)(millis() / 1000), WiFi.RSSI(),
      WiFi.localIP().toString().c_str(),
      client.connected() ? "true" : "false",
      isBadEnvironment() ? "true" : "false", DATA_TIMEOUT_MS,
      nodeTimeout ? "timeout" : "online", sensorStatus, linkErr,
      TEMP_BAD_C, MQ135_BAD_RAW, DUST_BAD_UGM3);
  if (haveData)
    n += snprintf(buf + n, sizeof(buf) - n,
                  ",\"age\":%lu,\"temp\":%.1f,\"hum\":%.1f,\"mq135\":%u,\"dust\":%.2f",
                  (unsigned long)(millis() - lastFrameMs),
                  temperature, humidity, mqRaw, dust);
  snprintf(buf + n, sizeof(buf) - n, "}");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", buf);
}

// History: {"s":[[age_ms,temp,hum,mq,dust],...]}, oldest first
void handleHistory() {
  String out;
  out.reserve(16 + histCount * 40);
  uint32_t now = millis();
  out += "{\"s\":[";
  char buf[64];
  for (uint16_t i = 0; i < histCount; i++) {
    const Sample& s = history[(histHead + HISTORY_LEN - histCount + i) % HISTORY_LEN];
    snprintf(buf, sizeof(buf), "%s[%lu,%.1f,%.1f,%u,%.2f]", i ? "," : "",
             (unsigned long)(now - s.ms), s.temp_x10 / 10.0f, s.hum_x10 / 10.0f,
             s.mq, s.dust_x100 / 100.0f);
    out += buf;
  }
  out += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

void setupWeb() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/data", HTTP_GET, handleData);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();
}

// ===================== Frame handling =====================
void handleFrame(const uint8_t* f) {
  lastFrameMs = millis();
  frameCount++;
  linkErr = f[12];
  sensorStatus = f[11];

  if (f[1] == ID_TIMEOUT) {
    // The FPGA repeats the last payload: keep the values, mark the node offline
    nodeTimeout = true;
  } else {
    nodeTimeout = false;
    temperature = (int16_t)(((uint16_t)f[3] << 8) | f[4]) / 10.0f;
    humidity    = (((uint16_t)f[5] << 8) | f[6]) / 10.0f;
    mqRaw       = ((uint16_t)f[7] << 8) | f[8];
    dust        = (((uint16_t)f[9] << 8) | f[10]) / 100.0f;
    haveData    = true;
    storeSample(f);
  }

  drawValues();
  drawStatusBar();
  updateWarningLed();
  publishData();
}

void readUart() {
  // Drop a partial frame after a pause
  if (bufferIndex > 0 && millis() - lastByteMs > RX_TIMEOUT_MS) bufferIndex = 0;

  while (Serial2.available()) {
    uint8_t b = Serial2.read();
    lastByteMs = millis();

    if (bufferIndex == 0 && b != 0xAA) continue;
    rxBuffer[bufferIndex++] = b;

    if (bufferIndex == FRAME_SIZE) {
      if (frameValid(rxBuffer)) {
        handleFrame(rxBuffer);
        bufferIndex = 0;
      } else {
        frameBad++;
        Serial.println("bad frame (CRC/format), resynchronizing");
        int next = -1;
        for (int i = 1; i < FRAME_SIZE; i++)
          if (rxBuffer[i] == 0xAA) { next = i; break; }
        if (next < 0) {
          bufferIndex = 0;
        } else {
          memmove(rxBuffer, rxBuffer + next, FRAME_SIZE - next);
          bufferIndex = FRAME_SIZE - next;
        }
      }
    }
  }
}

// ===================== setup / loop =====================
void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, RXD2, TXD2);

  pinMode(LED_WARN, OUTPUT);
  digitalWrite(LED_WARN, HIGH);                // Lamp test
  delay(300);
  digitalWrite(LED_WARN, LOW);

  tftSPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(TFT_TAB);
  tft.setSPISpeed(20000000);
  tft.setRotation(TFT_ROTATION);
  drawStatic();
  drawValues();
  drawStatusBar();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);                        // Faster web responses
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);        // Non-blocking
  client.setServer(MQTT_HOST, MQTT_PORT);
  client.setSocketTimeout(3);
  setupWeb();
}

void loop() {
  readUart();
  networkMaintain();
  server.handleClient();

  if (millis() - lastStatusMs > 1000) {
    lastStatusMs = millis();
    drawStatusBar();
    updateWarningLed();
  }
}
