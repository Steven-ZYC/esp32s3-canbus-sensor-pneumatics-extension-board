#pragma once
#include "BoardConfig.h"

// Fixed-size, newest-first histories. Only board-generated ASCII is stored.
template<size_t N> class History {
  char lines[N][96]{};
  size_t next = 0, used = 0;
public:
  void record(const char *message) {
    snprintf(lines[next], sizeof(lines[next]), "%lu ms  %s", (unsigned long)millis(), message);
    next = (next + 1) % N;
    if (used < N) ++used;
  }
  void appendJson(String &out) const {
    out += '[';
    for (size_t i = 0; i < used; ++i) {
      if (i) out += ',';
      out += '"';
      out += lines[(next + N - 1 - i) % N];
      out += '"';
    }
    out += ']';
  }
};

class ValveBank {
  uint16_t mask = 0;
  uint32_t started[sizeof(Config::valves)]{}, duration[sizeof(Config::valves)]{};
public:
  void begin() {
    for (auto pin : Config::valves) {
      pinMode(pin, OUTPUT);
      digitalWrite(pin, LOW);
    }
  }
  uint16_t outputs() const { return mask; }
  void set(size_t i, bool on, uint32_t pulse, History<32> &log) {
    digitalWrite(Config::valves[i], on ? HIGH : LOW);
    bitWrite(mask, i, on);
    duration[i] = on ? pulse : 0;
    started[i] = millis();
    char msg[56];
    if (pulse) snprintf(msg, sizeof(msg), "V%u PULSE %lu ms", unsigned(i+1), (unsigned long)pulse);
    else snprintf(msg, sizeof(msg), "V%u %s", unsigned(i+1), on ? "ON" : "OFF");
    log.record(msg);
  }
  void allOff(History<32> &log) {
    for (size_t i = 0; i < sizeof(Config::valves); ++i)
      if (bitRead(mask, i)) set(i, false, 0, log);
    log.record("ALL OFF");
  }
  void poll(History<32> &log) {
    const uint32_t now = millis();
    for (size_t i = 0; i < sizeof(Config::valves); ++i)
      if (duration[i] && now - started[i] >= duration[i]) set(i, false, 0, log);
  }
};

class GateBank {
  uint8_t raw = 0, stable = 0;
  uint32_t activations[sizeof(Config::gates)]{};
  uint32_t changed[sizeof(Config::gates)]{};
public:
  void begin() {
    for (size_t i = 0; i < sizeof(Config::gates); ++i) {
      pinMode(Config::gates[i], Config::gateActive == LOW ? INPUT_PULLUP : INPUT_PULLDOWN);
      bitWrite(stable, i, Config::gateActive == LOW);
      changed[i] = millis();
      bitWrite(raw, i, digitalRead(Config::gates[i]));
    }
    rgbLedWrite(Config::rgbPin, 0, 0, 0);
  }
  uint8_t levels() const { return raw; }
  uint8_t triggered() const {
    return Config::gateActive == LOW ? (~stable & ((1U << sizeof(Config::gates)) - 1)) : stable;
  }
  void appendSnapshot(String &json) const {
    json += "\"gates\":"; json += triggered();
    json += ",\"levels\":"; json += levels();
    json += ",\"gateCounts\":[";
    for (size_t i = 0; i < sizeof(Config::gates); ++i) {
      if (i) json += ',';
      json += activations[i];
    }
    json += ']';
  }
  void poll(History<32> &log) {
    const uint32_t now = millis();
    for (size_t i = 0; i < sizeof(Config::gates); ++i) {
      bool level = digitalRead(Config::gates[i]);
      if (level != bitRead(raw, i)) {
        bitWrite(raw, i, level);
        changed[i] = now;
      }
      if (level != bitRead(stable, i) && now - changed[i] >= Config::debounceMs) {
        bitWrite(stable, i, level);
        const bool active = level == Config::gateActive;
        if (active) ++activations[i];
        if (i == 0) rgbLedWrite(Config::rgbPin, 0, 0, active ? Config::blueBrightness : 0);
        char msg[32];
        snprintf(msg, sizeof(msg), "G%u %s", unsigned(i+1), level == Config::gateActive ? "ACTIVE" : "CLEAR");
        log.record(msg);
      }
    }
  }
};

class CanBus {
  bool ready = false;
  History<32> frames;
  uint32_t received = 0;
  void record(const char *kind, const twai_message_t &m) {
    char msg[84];
    size_t n = snprintf(msg, sizeof(msg), "%s %s %lX%s [%u]", kind, m.extd ? "EXT" : "STD",
                        (unsigned long)m.identifier, m.rtr ? " RTR" : "", m.data_length_code);
    for (int i = 0; !m.rtr && i < m.data_length_code && i < 8; ++i)
      n += snprintf(msg+n, sizeof(msg)-n, " %02X", m.data[i]);
    frames.record(msg);
  }
public:
  void begin() {
    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(Config::canTx, Config::canRx, TWAI_MODE_NORMAL);
    g.rx_queue_len = 64;
    auto timing = Config::canTiming();
    twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (twai_driver_install(&g, &timing, &filter) != ESP_OK) return;
    ready = twai_start() == ESP_OK;
    if (!ready) twai_driver_uninstall();
  }
  void poll() {
    if (!ready) return;
    twai_message_t m{};
    for (int i = 0; i < 32 && twai_receive(&m, 0) == ESP_OK; ++i) {
      ++received;
      record("RX", m);
    }
    twai_status_info_t s{};
    if (twai_get_status_info(&s) != ESP_OK) return;
    if (s.state == TWAI_STATE_BUS_OFF && twai_initiate_recovery() == ESP_OK) frames.record("BUS OFF - recovering");
    if (s.state == TWAI_STATE_STOPPED && twai_start() == ESP_OK) frames.record("RESTART");
  }
  bool send(twai_message_t &m) {
    m.ss = 1;
    if (!ready || twai_transmit(&m, 0) != ESP_OK) return false;
    record("TX queued", m);
    return true;
  }
  void appendJson(String &out) const {
    twai_status_info_t s{};
    bool ok = ready && twai_get_status_info(&s) == ESP_OK;
    const char *state = !ok ? "offline" : s.state == TWAI_STATE_RUNNING ? "running" :
                        s.state == TWAI_STATE_BUS_OFF ? "bus-off" : s.state == TWAI_STATE_RECOVERING ? "recovering" : "stopped";
    out += ",\"can\":\""; out += state;
    out += "\",\"rx\":"; out += received;
    out += ",\"missed\":"; out += s.rx_missed_count;
    out += ",\"txFailed\":"; out += s.tx_failed_count;
    out += ",\"errors\":"; out += s.bus_error_count;
    out += ",\"frames\":"; frames.appendJson(out);
  }
};
