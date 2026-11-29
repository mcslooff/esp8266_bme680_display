#pragma once
#include "ConfigManager.h"
#include <string.h>

bool isConcreteMqttTopic(const char* topic);
// JSON object members for /settings; never returns the saved MQTT password.
String mqttSettingsJson(const MqttConfiguration& cfg);

// Stage the whole account update before mutating or persisting active settings.
// Empty password input means keep the current secret (it is never read back).
class MqttSettingsUpdate {
 public:
  explicit MqttSettingsUpdate(const MqttConfiguration& original)
      : original_(original), candidate_(original) {}
  void broker(const String& value) { copy(candidate_.broker, value); }
  void username(const String& value) { copy(candidate_.username, value); }
  void clientId(const String& value) { copy(candidate_.clientId, value); }
  void producerTopic(const String& value) { copy(candidate_.producerTopic, value); }
  void listenerTopic(const String& value) { copy(candidate_.listenerTopic, value); }
  void password(const String& value);
  void port(const String& value);
  bool applyTo(MqttConfiguration& destination) const;

 private:
  template <size_t N>
  void copy(char (&destination)[N], const String& value) {
    if (value.length() >= N || strlen(value.c_str()) != value.length()) {
      valid_ = false;
      return;
    }
    memcpy(destination, value.c_str(), value.length() + 1);
  }
  const MqttConfiguration& original_;
  MqttConfiguration candidate_;
  bool valid_ = true, passwordSupplied_ = false;
};
