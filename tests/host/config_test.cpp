#include <cassert>
#include <cstring>
#include "../../src/config/ConfigManager.h"
#include "../../src/config/LegacyConfigV3.h"
#include "../../src/config/MqttSettings.h"

EEPROMClass EEPROM;

namespace {
struct Header {
  uint32_t magic;
  uint16_t version, size;
  uint32_t crc, bootCounter;
};
static_assert(sizeof(Header) == 16, "Fixture header layout");

uint32_t crc(const void* value, size_t size) {
  const auto* bytes = static_cast<const uint8_t*>(value);
  uint32_t result = 0xffffffff;
  while (size--) {
    result ^= *bytes++;
    for (int bit = 0; bit < 8; ++bit) result = (result >> 1) ^ (0xedb88320 & (0u - (result & 1)));
  }
  return ~result;
}

template <typename T>
void seed(const T& cfg, uint16_t version) {
  EEPROM = EEPROMClass{};
  EEPROM.begin(ConfigManager::EEPROM_SIZE);
  Header header{ConfigManager::MAGIC, version, sizeof(T), crc(&cfg, sizeof(T)), 77};
  EEPROM.put(0, header);
  EEPROM.put(16, cfg);
  assert(EEPROM.commit());
}

config_v3::AppConfig legacy() {
  config_v3::AppConfig cfg{};
  std::strcpy(cfg.mode, "WiFiClient");
  std::strcpy(cfg.accessPoint.SSID, "old-ap");
  std::strcpy(cfg.accessPoint.password, "synthetic-ap-secret");
  cfg.accessPoint.IP[0] = 10;
  cfg.accessPoint.channel = 6;
  std::strcpy(cfg.station.SSID, "old-station");
  std::strcpy(cfg.station.password, "synthetic-wifi-secret");
  std::strcpy(cfg.station.hostname, "old-host");
  cfg.server.port = 8080;
  cfg.server.requireAuthentication = true;
  std::strcpy(cfg.server.username, "old-admin");
  std::strcpy(cfg.server.password, "synthetic-admin-secret");
  std::strcpy(cfg.httpPost.url, "http://collector.test/old");
  std::strcpy(cfg.httpPost.username, "old-http");
  std::strcpy(cfg.httpPost.password, "synthetic-http-secret");
  std::strcpy(cfg.mqtt.broker, "broker.test");
  cfg.mqtt.port = 1884;
  std::strcpy(cfg.mqtt.producerTopic, "1234567890123456789");
  std::strcpy(cfg.mqtt.listenerTopic, "old-commands/#");
  std::strcpy(cfg.mqtt.username, "old-user");
  std::strcpy(cfg.mqtt.password, "synthetic-old-mqtt-secret");
  cfg.ntp.useNTP = false;
  std::strcpy(cfg.ntp.NTPPoolURL, "time.test");
  cfg.ntp.NTPOffset = 7200;
  cfg.power.deepSleepEnabled = true;
  cfg.power.deepSleepThreshold = 1234;
  cfg.power.wakeDisplaySeconds = 42;
  cfg.measurement.sampleIntervalSeconds = 37;
  cfg.measurement.publishHttp = cfg.measurement.publishMqtt = true;
  cfg.measurement.humidity = cfg.measurement.temperature = cfg.measurement.gasResistance = false;
  return cfg;
}

void migrationAndPersistence() {
  const auto old = legacy();
  seed(old, 3);
  const auto snapshot = EEPROM.persisted;
  const size_t commits = EEPROM.commitCalls;
  ConfigManager manager;
  manager.begin();
  AppConfig loaded;
  assert(manager.load(loaded) && manager.wasMigrated());
  assert(EEPROM.persisted == snapshot && EEPROM.commitCalls == commits);
  assert(!std::memcmp(loaded.mode, old.mode, sizeof(old.mode)));
  assert(!std::memcmp(&loaded.accessPoint, &old.accessPoint, sizeof(old.accessPoint)));
  assert(!std::memcmp(&loaded.station, &old.station, sizeof(old.station)));
  assert(!std::memcmp(&loaded.server, &old.server, sizeof(old.server)));
  assert(!std::memcmp(&loaded.httpPost, &old.httpPost, sizeof(old.httpPost)));
  assert(!std::memcmp(&loaded.ntp, &old.ntp, sizeof(old.ntp)));
  assert(!std::memcmp(&loaded.power, &old.power, sizeof(old.power)));
  assert(!std::memcmp(&loaded.measurement, &old.measurement, sizeof(old.measurement)));
  assert(!std::strcmp(loaded.mqtt.broker, old.mqtt.broker) && loaded.mqtt.port == old.mqtt.port);
  assert(!std::strcmp(loaded.mqtt.username, old.mqtt.username));
  assert(!std::strcmp(loaded.mqtt.password, old.mqtt.password));
  assert(!std::strcmp(loaded.mqtt.producerTopic, old.mqtt.producerTopic));
  assert(!std::strcmp(loaded.mqtt.listenerTopic, old.mqtt.listenerTopic));
  assert(!loaded.mqtt.clientId[0]);  // No invented identity/generation during migration.

  const std::string topic = "sensors/" + std::string(64, 'd') + "/measur";
  const std::string secret(43, 'x');  // Synthetic, not a real provisioned account.
  MqttSettingsUpdate update(loaded.mqtt);
  update.username("device-test");
  update.clientId("device-test:v1");
  update.password(secret.c_str());
  update.producerTopic(topic.c_str());
  update.listenerTopic("");
  assert(update.applyTo(loaded.mqtt));
  assert(manager.save(loaded));
  manager.begin();  // A power cycle discards the emulated EEPROM staging buffer.
  AppConfig rebooted;
  assert(manager.load(rebooted) && !manager.wasMigrated());
  assert(!std::strcmp(rebooted.mqtt.clientId, "device-test:v1"));
  assert(rebooted.mqtt.password == secret && rebooted.mqtt.producerTopic == topic);
  assert(!rebooted.mqtt.listenerTopic[0]);
  assert(!std::strcmp(rebooted.station.SSID, old.station.SSID));
  Header header{};
  EEPROM.get(0, header);
  assert(header.version == 4 && header.size == sizeof(AppConfig) && header.bootCounter == 77);

  MqttSettingsUpdate rotation(rebooted.mqtt);
  rotation.clientId("device-test:v2");
  rotation.password("synthetic-rotated-secret");
  assert(rotation.applyTo(rebooted.mqtt) && manager.save(rebooted));
  manager.begin();
  assert(manager.load(loaded));
  assert(!std::strcmp(loaded.mqtt.clientId, "device-test:v2"));
  assert(!std::strcmp(loaded.mqtt.password, "synthetic-rotated-secret"));
  assert(loaded.mqtt.producerTopic == topic);

  const auto persisted = EEPROM.persisted;
  EEPROM.failCommit = true;
  std::strcpy(loaded.mqtt.clientId, "device-test:v3");
  assert(!manager.save(loaded));
  assert(EEPROM.persisted == persisted);
  manager.begin();
  assert(manager.load(loaded));
  assert(!std::strcmp(loaded.mqtt.clientId, "device-test:v2"));

  // The widest supported identity and topic must survive the EEPROM boundary.
  EEPROM.failCommit = false;
  MqttSettingsUpdate maximum(loaded.mqtt);
  const std::string username(99, 'u');
  const std::string clientId = username + ":v18446744073709551615";
  maximum.username(username.c_str());
  maximum.clientId(clientId.c_str());
  maximum.password("synthetic-maximum-identity-secret");
  assert(maximum.applyTo(loaded.mqtt) && manager.save(loaded));
  manager.begin();
  assert(manager.load(rebooted));
  assert(rebooted.mqtt.clientId == clientId && rebooted.mqtt.producerTopic == topic);
}

void invalidImagesRemainUntouched() {
  ConfigManager manager;
  AppConfig cfg;
  std::strcpy(cfg.station.hostname, "unchanged");
  const AppConfig before = cfg;
  for (int scenario = 0; scenario < 4; ++scenario) {
    auto old = legacy();
    if (scenario == 3) std::memset(old.mqtt.producerTopic, 'x', sizeof(old.mqtt.producerTopic));
    seed(old, scenario == 1 ? 99 : 3);
    if (scenario == 0) EEPROM.persisted[20] ^= 1;  // Bad CRC.
    if (scenario == 2) EEPROM.persisted[6] ^= 1;   // Wrong layout size.
    const auto snapshot = EEPROM.persisted;
    manager.begin();
    assert(!manager.load(cfg) && !manager.wasMigrated());
    assert(!std::memcmp(&cfg, &before, sizeof(cfg)));
    assert(EEPROM.persisted == snapshot);
  }
  AppConfig broken;
  std::memset(broken.mqtt.clientId, 'x', sizeof(broken.mqtt.clientId));
  seed(broken, 4);  // CRC-valid but unsafe strings must not be accepted.
  manager.begin();
  assert(!manager.load(cfg));
  assert(!manager.save(broken));
}
}  // namespace

void configTests() {
  migrationAndPersistence();
  invalidImagesRemainUntouched();
}
