#include "MqttSettings.h"
#include <string.h>

namespace {
bool metadataClientId(const MqttConfiguration& cfg) {
  const size_t usernameLength = strlen(cfg.username);
  if (!usernameLength || strncmp(cfg.clientId, cfg.username, usernameLength) ||
      strncmp(cfg.clientId + usernameLength, ":v", 2))
    return false;
  const char* generation = cfg.clientId + usernameLength + 2;
  if (*generation < '1' || *generation > '9') return false;
  size_t digits = 0;
  for (; *generation; ++generation) {
    if (*generation < '0' || *generation > '9' || ++digits > 20) return false;
  }
  return true;
}

bool homeMonitorTopic(const char* topic) {
  const size_t length = strlen(topic);
  // "sensors/" + a 1..64 byte device ID + "/measur".
  if (length < 16 || strncmp(topic, "sensors/", 8) || strcmp(topic + length - 7, "/measur"))
    return false;
  for (size_t i = 8; i < length - 7; ++i) {
    const char c = topic[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
          c == '-'))
      return false;
  }
  return true;
}

String escaped(const char* text) {
  String result;
  for (; *text; ++text) {
    const unsigned char c = *text;
    if (c == '"' || c == '\\') {
      result += '\\';
      result += static_cast<char>(c);
    } else if (c < 0x20) {
      char encoded[7];
      snprintf(encoded, sizeof(encoded), "\\u%04x", c);
      result += encoded;
    } else {
      result += static_cast<char>(c);
    }
  }
  return result;
}
}  // namespace

bool isConcreteMqttTopic(const char* topic) {
  const size_t length = strnlen(topic, MAX_TOPIC_LENGTH);
  if (!length || length == MAX_TOPIC_LENGTH) return false;
  for (size_t i = 0; i < length; ++i)
    if (topic[i] == '+' || topic[i] == '#' || static_cast<unsigned char>(topic[i]) < 0x20)
      return false;
  return true;
}

String mqttSettingsJson(const MqttConfiguration& cfg) {
  return "\"mqttBrokerAddress\":\"" + escaped(cfg.broker) + "\",\"mqttPort\":" + String(cfg.port) +
         ",\"mqttUsername\":\"" + escaped(cfg.username) +
         "\",\"mqttPassword\":\"\",\"mqttClientId\":\"" + escaped(cfg.clientId) +
         "\",\"mqttPublishTopic\":\"" + escaped(cfg.producerTopic) + "\",\"mqttListenerTopic\":\"" +
         escaped(cfg.listenerTopic) + "\"";
}

void MqttSettingsUpdate::password(const String& value) {
  if (!value.length()) return;
  passwordSupplied_ = true;
  copy(candidate_.password, value);
}

void MqttSettingsUpdate::port(const String& text) {
  unsigned int value = 0;
  if (!text.length() || text.length() > 5) {
    valid_ = false;
    return;
  }
  for (size_t i = 0; i < text.length(); ++i) {
    if (text[i] < '0' || text[i] > '9') {
      valid_ = false;
      return;
    }
    value = value * 10 + (text[i] - '0');
  }
  if (!value || value > 65535) {
    valid_ = false;
    return;
  }
  candidate_.port = value;
}

bool MqttSettingsUpdate::applyTo(MqttConfiguration& destination) const {
  if (!valid_ || candidate_.port < 1 || candidate_.port > 65535) return false;
  if (candidate_.producerTopic[0] && !isConcreteMqttTopic(candidate_.producerTopic)) return false;
  if (candidate_.clientId[0]) {
    if (!metadataClientId(candidate_) || !candidate_.password[0] ||
        !isConcreteMqttTopic(candidate_.producerTopic) ||
        !homeMonitorTopic(candidate_.producerTopic) || candidate_.listenerTopic[0])
      return false;
    const bool identityChanged = strcmp(candidate_.username, original_.username) ||
                                 strcmp(candidate_.clientId, original_.clientId);
    const bool secretChanged = strcmp(candidate_.password, original_.password);
    // A new identity/generation must be submitted with its matching new secret.
    // Rotation must also supply the new metadata client ID, not keep the old one.
    if ((identityChanged && !passwordSupplied_) ||
        (original_.clientId[0] && secretChanged &&
         !strcmp(candidate_.clientId, original_.clientId)))
      return false;
  }
  destination = candidate_;
  return true;
}
