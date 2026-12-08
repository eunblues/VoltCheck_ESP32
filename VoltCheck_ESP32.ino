/*
  VoltCheck – sample ESP32 firmware for the capstone dashboard
  ------------------------------------------------------------
  What it does:
    1. Creates its own Wi-Fi network "VoltCheck" (password: voltcheck123).
    2. Serves the dashboard (data/index.html) at http://192.168.4.1
    3. Answers the dashboard's API with JSON:
         /api/status          -> {"ok":true}
         /api/lan             -> {"map":[1,2,3,4,5,6,7,8]}  (0 = open, -1 = short)
         /api/cont            -> {"closed":true,"ohms":0.8}
         /api/usb             -> {"volts":5.02}
         /api/dc?nom=12       -> {"volts":12.05}

  Wiring (SAMPLE – change pins/resistors to match your final schematic):
    OLED SSD1306 + MCP23017 share I2C:  SDA = GPIO21, SCL = GPIO22
    MCP23017 pins GPA0–GPA7 -> RJ45 jack A, pins 1–8 (sends the signal)
    MCP23017 pins GPB0–GPB7 -> RJ45 jack B, pins 1–8 (receives the signal)
      Plug one end of the LAN cable into jack A and the other into jack B.
    DC input  : + probe -> 180k -> GPIO34 -> 10k -> GND   (ratio 19, so 50 V -> 2.63 V)
    USB input : USB VBUS -> 10k -> GPIO35 -> 10k -> GND   (ratio 2,  so 5 V  -> 2.5 V)
    Continuity: 3.3 V -> 1k -> probe A + GPIO36 ; probe B -> GND
    Add a 3.3 V zener (or clamp diodes) on every ADC pin and a fuse on the DC probe.
    Use only ADC1 pins (GPIO32–39): ADC2 pins stop working while Wi-Fi is on.

  Libraries (Arduino IDE > Library Manager):
    "Adafruit MCP23017 Arduino Library", "ArduinoJson"
  Board: ESP32 Dev Module. Upload the data/ folder with the LittleFS uploader.
*/
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <Adafruit_MCP23X17.h>
#include <ArduinoJson.h>

const char* AP_SSID = "VoltCheck";
const char* AP_PASS = "voltcheck123";

const int PIN_DC = 34, PIN_USB = 35, PIN_CONT = 36;
const float DC_RATIO = (180.0 + 10.0) / 10.0;   // 19.0
const float USB_RATIO = (10.0 + 10.0) / 10.0;   // 2.0
const float CAL_DC = 1.00, CAL_USB = 1.00;      // adjust after comparing with your multimeter

WebServer server(80);
Adafruit_MCP23X17 mcp;

float readVolts(int pin, float ratio, float cal) {
  uint32_t sum = 0;
  for (int i = 0; i < 32; i++) { sum += analogReadMilliVolts(pin); delay(2); }  // average 32 samples
  return (sum / 32.0) / 1000.0 * ratio * cal;
}

void sendJson(JsonDocument& doc) {
  String out; serializeJson(doc, out);
  server.send(200, "application/json", out);
}

// LAN wire map: pull one sending wire LOW at a time, see which receiving wires go LOW.
void handleLan() {
  JsonDocument doc; JsonArray map = doc["map"].to<JsonArray>();
  for (int i = 0; i < 8; i++) mcp.pinMode(i, INPUT);              // all senders off
  for (int i = 8; i < 16; i++) mcp.pinMode(i, INPUT_PULLUP);      // receivers idle HIGH
  for (int i = 0; i < 8; i++) {
    mcp.pinMode(i, OUTPUT); mcp.digitalWrite(i, LOW); delay(3);
    int hits = 0, where = 0;
    for (int j = 0; j < 8; j++) if (mcp.digitalRead(8 + j) == LOW) { hits++; where = j + 1; }
    map.add(hits == 0 ? 0 : hits > 1 ? -1 : where);                // 0 open, -1 short, else pin reached
    mcp.pinMode(i, INPUT);
  }
  sendJson(doc);
}

void handleCont() {
  float v = analogReadMilliVolts(PIN_CONT) / 1000.0;
  float ohms = v >= 3.2 ? 99999 : 1000.0 * v / (3.3 - v);         // divider with the 1k resistor
  JsonDocument doc; doc["closed"] = ohms < 50; doc["ohms"] = round(ohms * 100) / 100.0;
  sendJson(doc);
}

void handleUsb() { JsonDocument d; d["volts"] = readVolts(PIN_USB, USB_RATIO, CAL_USB); sendJson(d); }
void handleDc()  { JsonDocument d; d["volts"] = readVolts(PIN_DC, DC_RATIO, CAL_DC);    sendJson(d); }
void handleStatus() { JsonDocument d; d["ok"] = true; sendJson(d); }

void setup() {
  Serial.begin(115200);
  analogSetAttenuation(ADC_11db);                                 // lets the ADC read up to ~3.1 V
  Wire.begin(21, 22);
  if (!mcp.begin_I2C(0x20)) Serial.println("MCP23017 not found – check wiring");
  if (!LittleFS.begin(true)) Serial.println("LittleFS failed – upload the data folder");

  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("Dashboard: http://"); Serial.println(WiFi.softAPIP());   // 192.168.4.1

  server.on("/api/status", handleStatus);
  server.on("/api/lan", handleLan);
  server.on("/api/cont", handleCont);
  server.on("/api/usb", handleUsb);
  server.on("/api/dc", handleDc);
  server.serveStatic("/", LittleFS, "/index.html");
  server.begin();
}

void loop() {
  server.handleClient();
  // TODO: update the OLED and read the physical buttons here
}
