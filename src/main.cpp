#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <WebSocketsServer.h>
#include <WiFiUdp.h>

// --- WiFi AP настройки ---
const char *ssid = "ESP32_MICS6814";
const char *password = "esp32-sensor";

// --- I2C и ADS1015 ---
#define ADS1015_ADDR 0x48
#define ADS1015_CONV_REG 0x00
#define ADS1015_CONFIG_REG 0x01

// --- TCP/UDP настройки ---
WiFiServer tcpServer(3333);
WiFiUDP udp;

// --- Web сървър/Socket ---
AsyncWebServer httpServer(80);
WebSocketsServer wsServer = WebSocketsServer(81);

// Функция за четене на дадения канал (0..3) от ADS1015
int16_t readADS1015(uint8_t channel) {
  // Single-ended input config (като datasheet)
  uint16_t mux = 0x4000 | (channel << 12);
  uint16_t config = 0x8583 | mux; 
  Wire.beginTransmission(ADS1015_ADDR);
  Wire.write(ADS1015_CONFIG_REG);
  Wire.write((config >> 8) & 0xFF);
  Wire.write(config & 0xFF);
  Wire.endTransmission();
  delay(2); // ADS1015: 2ms conversion
  Wire.beginTransmission(ADS1015_ADDR);
  Wire.write(ADS1015_CONV_REG);
  Wire.endTransmission();
  Wire.requestFrom(ADS1015_ADDR, 2);
  int16_t value = ((Wire.read() << 8) | Wire.read()) >> 4;
  return value;
}

// Чети каналите на MICS-6814 -> връща форматиран текст
String readMICS6814() {
  int16_t no2 = readADS1015(0);
  int16_t nh3 = readADS1015(1);
  int16_t co  = readADS1015(2);
  String data = "NO2: " + String(no2) + ", NH3: " + String(nh3) + ", CO: " + String(co);
  return data;
}

// --- HTTP handler ---
void setupHTTP() {
  httpServer.on("/data", HTTP_GET, [](AsyncWebServerRequest *request){
    if (request->hasParam("cmd") && request->getParam("cmd")->value() == "GET_DATA") {
      String data = readMICS6814();
      request->send(200, "text/plain", data);
    } else {
      request->send(400, "text/plain", "Bad Request");
    }
  });
  httpServer.begin();
}

// --- WebSocket handler ---
void wsEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t length) {
  if (type == WStype_TEXT) {
    String msg = String((char*)payload);
    if (msg == "GET_DATA") {
      String data = readMICS6814();
      wsServer.sendTXT(num, data);
    }
  }
}
void setupWebSocket() {
  wsServer.begin();
  wsServer.onEvent(wsEvent);
}

// --- TCP handler ---
void handleTCP() {
  WiFiClient client = tcpServer.available();
  if (client) {
    String req = client.readStringUntil('\n');
    req.trim();
    if (req == "GET_DATA") {
      String data = readMICS6814();
      client.println(data);
    } else {
      client.println("Bad Command");
    }
    client.stop();
  }
}

// --- UDP handler ---
void handleUDP() {
  int packetSize = udp.parsePacket();
  if (packetSize) {
    char incoming[32];
    int len = udp.read(incoming, sizeof(incoming) - 1);
    if (len > 0) incoming[len] = 0;
    String req = String(incoming); req.trim();
    if (req == "GET_DATA") {
      String data = readMICS6814();
      udp.beginPacket(udp.remoteIP(), udp.remotePort());
      udp.print(data);
      udp.endPacket();
    }
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(); // SDA/SCL по default

  // WiFi AP
  WiFi.softAP(ssid, password);
  Serial.print("AP IP address: ");
  Serial.println(WiFi.softAPIP());

  setupHTTP();
  setupWebSocket();

  tcpServer.begin();
  udp.begin(3333);

  Serial.println("Ready for: HTTP / WebSocket / TCP / UDP");
}

void loop() {
  wsServer.loop();      // WebSocket
  handleTCP();          // TCP
  handleUDP();          // UDP
}
