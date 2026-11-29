#include "ConfigManager.h"
#include "LegacyConfigV3.h"
#include <string.h>
#include <memory>
#include <new>

namespace {
template <size_t N>
bool terminated(const char (&value)[N]) {
  return memchr(value, '\0', N) != nullptr;
}

bool stringsTerminated(const AppConfig& cfg) {
  return terminated(cfg.mode) && terminated(cfg.accessPoint.SSID) &&
         terminated(cfg.accessPoint.password) && terminated(cfg.station.SSID) &&
         terminated(cfg.station.password) && terminated(cfg.station.hostname) &&
         terminated(cfg.server.username) && terminated(cfg.server.password) &&
         terminated(cfg.httpPost.url) && terminated(cfg.httpPost.username) &&
         terminated(cfg.httpPost.password) && terminated(cfg.mqtt.broker) &&
         terminated(cfg.mqtt.producerTopic) && terminated(cfg.mqtt.listenerTopic) &&
         terminated(cfg.mqtt.username) && terminated(cfg.mqtt.password) &&
         terminated(cfg.mqtt.clientId) && terminated(cfg.ntp.NTPPoolURL);
}
}  // namespace

void ConfigManager::begin() { EEPROM.begin(EEPROM_SIZE); }
uint32_t ConfigManager::crc32(const uint8_t* data, size_t len) const {
  uint32_t crc = 0xFFFFFFFFUL;
  while (len--) {
    crc ^= *data++;
    for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320UL : 0);
  }
  return ~crc;
}
bool ConfigManager::load(AppConfig& cfg) {
  migrated_ = false;
  Header h{};
  EEPROM.get(0, h);
  if (h.magic != MAGIC || CONFIG_OFFSET + h.size > EEPROM_SIZE) return false;
  // Keep these buffers off the ESP8266's small stack. Loading never writes EEPROM,
  // and failed CRC/format checks must not partially replace the caller's config.
  std::unique_ptr<AppConfig> loaded(new (std::nothrow) AppConfig{});
  if (!loaded) return false;
  if (h.version == VERSION && h.size == sizeof(AppConfig)) {
    EEPROM.get(CONFIG_OFFSET, *loaded);
    if (crc32(reinterpret_cast<const uint8_t*>(loaded.get()), sizeof(*loaded)) != h.crc)
      return false;
  } else if (h.version == 3 && h.size == sizeof(config_v3::AppConfig)) {
    std::unique_ptr<config_v3::AppConfig> old(new (std::nothrow) config_v3::AppConfig{});
    if (!old) return false;
    EEPROM.get(CONFIG_OFFSET, *old);
    if (crc32(reinterpret_cast<const uint8_t*>(old.get()), sizeof(*old)) != h.crc) return false;
    loaded->accessPoint = old->accessPoint;
    loaded->station = old->station;
    loaded->server = old->server;
    loaded->httpPost = old->httpPost;
    loaded->ntp = old->ntp;
    loaded->power = old->power;
    loaded->measurement = old->measurement;
    memcpy(loaded->mode, old->mode, sizeof(old->mode));
    memcpy(loaded->mqtt.broker, old->mqtt.broker, sizeof(old->mqtt.broker));
    loaded->mqtt.port = old->mqtt.port;
    memcpy(loaded->mqtt.producerTopic, old->mqtt.producerTopic, sizeof(old->mqtt.producerTopic));
    memcpy(loaded->mqtt.listenerTopic, old->mqtt.listenerTopic, sizeof(old->mqtt.listenerTopic));
    memcpy(loaded->mqtt.username, old->mqtt.username, sizeof(old->mqtt.username));
    memcpy(loaded->mqtt.password, old->mqtt.password, sizeof(old->mqtt.password));
    // Widening a corrupt unterminated V3 topic must not make it look valid.
    if (!terminated(old->mqtt.producerTopic) || !terminated(old->mqtt.listenerTopic)) return false;
    migrated_ = true;
  } else {
    return false;
  }
  if (!stringsTerminated(*loaded)) {
    migrated_ = false;
    return false;
  }
  cfg = *loaded;
  return true;
}

bool ConfigManager::save(const AppConfig& cfg) {
  if (!stringsTerminated(cfg)) return false;
  Header h{};
  h.magic = MAGIC;
  h.version = VERSION;
  h.size = sizeof(AppConfig);
  h.crc = crc32(reinterpret_cast<const uint8_t*>(&cfg), sizeof(cfg));
  Header old{};
  EEPROM.get(0, old);
  h.bootCounter = old.magic == MAGIC ? old.bootCounter : 0;
  EEPROM.put(CONFIG_OFFSET, cfg);
  EEPROM.put(0, h);
  return EEPROM.commit();
}
