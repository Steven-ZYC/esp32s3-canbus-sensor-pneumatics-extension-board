#include <WiFi.h>
#include <WebServer.h>
#include "ExpansionBoard.h"
#include "Dashboard.h"

WebServer web(80);
ValveBank valves;
GateBank gates;
CanBus can;
History<32> events;
SemaphoreHandle_t boardMutex;

class BoardLock {
public:
  BoardLock() { xSemaphoreTake(boardMutex, portMAX_DELAY); }
  ~BoardLock() { xSemaphoreGive(boardMutex); }
};

void serviceBoard(void *) {
  for (;;) {
    {
      BoardLock lock;
      valves.poll(events);
      gates.poll(events);
      can.poll();
    }
    vTaskDelay(1);
  }
}

void statusPage(bool gatesOnly) {
  String json;
  json.reserve(gatesOnly ? 128 : 7000);
  {
    BoardLock lock;
    json = '{';
    gates.appendSnapshot(json);
    if (!gatesOnly) {
      json += ",\"valves\":"; json += valves.outputs();
      json += ",\"maxPulse\":"; json += Config::maxPulseMs;
      json += ",\"events\":"; events.appendJson(json);
      can.appendJson(json);
    }
    json += '}';
  }
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", json);
}

bool number(const String &s, unsigned base, uint32_t limit, uint32_t &value) {
  if (s.isEmpty()) return false;
  value = 0;
  for (size_t i = 0; i < s.length(); ++i) {
    const char c = s[i];
    unsigned digit;
    if (c >= '0' && c <= '9') digit = c-'0';
    else if (c >= 'a' && c <= 'f') digit = c-'a'+10;
    else if (c >= 'A' && c <= 'F') digit = c-'A'+10;
    else return false;
    if (digit >= base || digit > limit || value > (limit-digit)/base) return false;
    value = value*base + digit;
  }
  return true;
}

bool localCommand() {
  if (web.header("X-Board-Control") == "1") return true;
  web.send(403, "text/plain", "Missing control header");
  return false;
}

void valveCommand() {
  if (!localCommand()) return;
  String action = web.arg("action");
  if (action == "allOff") {
    BoardLock lock;
    valves.allOff(events);
  } else {
    uint32_t channel, pulse = 0;
    if (!number(web.arg("channel"), 10, sizeof(Config::valves), channel) || !channel ||
        (action != "on" && action != "off" && action != "pulse") ||
        (action == "pulse" && (!number(web.arg("ms"), 10, Config::maxPulseMs, pulse) || !pulse))) {
      web.send(400, "text/plain", "Invalid valve command");
      return;
    }
    BoardLock lock;
    valves.set(channel-1, action != "off", pulse, events);
  }
  web.send(200, "text/plain", "OK");
}

void canCommand() {
  if (!localCommand()) return;
  twai_message_t frame{};
  String format = web.arg("format"), data = web.arg("data");
  frame.extd = format == "ext";
  if ((format != "std" && format != "ext") ||
      !number(web.arg("id"), 16, frame.extd ? 0x1FFFFFFF : 0x7FF, frame.identifier) ||
      data.length() > 16 || data.length()%2) {
    web.send(400, "text/plain", "Invalid CAN ID, format or length");
    return;
  }
  for (size_t i = 0; i < data.length(); i += 2) {
    uint32_t byteValue;
    if (!number(data.substring(i, i+2), 16, 255, byteValue)) {
      web.send(400, "text/plain", "Invalid CAN byte");
      return;
    }
    frame.data[frame.data_length_code++] = byteValue;
  }
  bool queued;
  {
    BoardLock lock;
    queued = can.send(frame);
  }
  web.send(queued ? 202 : 503, "text/plain", queued ? "Queued" : "CAN unavailable or queue full");
}

void setup() {
  valves.begin();
  Serial.begin(115200);
  gates.begin();
  can.begin();
  events.record("BOOT - outputs OFF");
  boardMutex = xSemaphoreCreateMutex();
  if (!boardMutex || xTaskCreate(serviceBoard, "board-io", 4096, nullptr, 2, nullptr) != pdPASS) {
    Serial.println("Board I/O task failed");
    return;
  }
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(Config::ssid, Config::password)) {
    Serial.println("Wi-Fi AP failed");
    return;
  }
  Serial.println(WiFi.softAPIP());
  const char *headers[] = {"X-Board-Control"};
  web.collectHeaders(headers, 1);
  web.on("/", HTTP_GET, [] { web.send_P(200, "text/html; charset=utf-8", DASHBOARD); });
  web.on("/api/status", HTTP_GET, [] { statusPage(false); });
  web.on("/api/gates", HTTP_GET, [] { statusPage(true); });
  web.on("/api/valve", HTTP_POST, valveCommand);
  web.on("/api/can", HTTP_POST, canCommand);
  web.begin();
}

void loop() {
  web.handleClient();
  delay(1);
}
