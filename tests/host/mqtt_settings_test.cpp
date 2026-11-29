#include <cassert>
#include <cstring>
#include <iostream>
#include "../../src/config/MqttSettings.h"
#include "PublishingFixture.h"

namespace {
void configure(MqttConfiguration& cfg) {
  MqttSettingsUpdate update(cfg);
  update.broker("broker.test");
  update.port("1883");
  update.username("device-test");
  update.password(std::string(43, 'x').c_str());
  update.clientId("device-test:v1");
  update.producerTopic(("sensors/" + std::string(64, 'd') + "/measur").c_str());
  update.listenerTopic("");
  assert(update.applyTo(cfg));
}

void updateAndSerialize() {
  MqttConfiguration cfg;
  configure(cfg);
  const MqttConfiguration before = cfg;
  const std::string json = mqttSettingsJson(cfg).c_str();
  assert(json.find(std::string(43, 'x')) == std::string::npos);
  assert(json.find("\"mqttPassword\":\"\"") != std::string::npos);
  assert(json.find("\"mqttClientId\":\"device-test:v1\"") != std::string::npos);
  assert(json.find("sensors/" + std::string(64, 'd') + "/measur") != std::string::npos);
  std::cout << "MQTT_SETTINGS_CONTRACT {" << json << "}\n";
  MqttSettingsUpdate unchanged(cfg);
  unchanged.password("");
  assert(unchanged.applyTo(cfg));
  assert(!std::memcmp(&cfg, &before, sizeof(cfg)));

  // Reject length overflow instead of silently truncating any account field.
  for (int field = 0; field < 7; ++field) {
    MqttSettingsUpdate tooLong(cfg);
    switch (field) {
      case 0:
        tooLong.producerTopic(std::string(MAX_TOPIC_LENGTH, 't').c_str());
        break;
      case 1:
        tooLong.listenerTopic(std::string(MAX_TOPIC_LENGTH, 't').c_str());
        break;
      case 2:
        tooLong.clientId(std::string(MAX_MQTT_CLIENT_ID_LENGTH, 'i').c_str());
        break;
      case 3:
        tooLong.username(std::string(MAX_USR_LENGTH, 'u').c_str());
        break;
      case 4:
        tooLong.password(std::string(MAX_PWD_LENGTH, 'p').c_str());
        break;
      case 5:
        tooLong.broker(std::string(MAX_URL_LENGTH, 'b').c_str());
        break;
      case 6:
        tooLong.port("65536");
        break;
    }
    assert(!tooLong.applyTo(cfg));
    assert(!std::memcmp(&cfg, &before, sizeof(cfg)));
  }
  for (const char* topic : {"sensors/+/measur", "sensors/#", "", "sensors/a/extra/measur",
                            "measurements", "sensors/a/measur\n"}) {
    MqttSettingsUpdate invalid(cfg);
    invalid.producerTopic(topic);
    assert(!invalid.applyTo(cfg));
  }
  MqttSettingsUpdate listener(cfg);
  listener.listenerTopic("commands");
  assert(!listener.applyTo(cfg));
  for (const char* id : {"another:v2", "device-test", "device-test:v0", "device-test:v01",
                         "device-test:v123456789012345678901", "device-test:v2extra"}) {
    MqttSettingsUpdate invalid(cfg);
    invalid.clientId(id);
    invalid.password("synthetic-new-secret");
    assert(!invalid.applyTo(cfg));
  }
  MqttSettingsUpdate missingSecret(cfg);
  missingSecret.clientId("device-test:v2");
  assert(!missingSecret.applyTo(cfg));
  MqttSettingsUpdate missingGeneration(cfg);
  missingGeneration.password("synthetic-new-secret");
  assert(!missingGeneration.applyTo(cfg));

  MqttConfiguration maximum;
  MqttSettingsUpdate full(maximum);
  full.username(std::string(99, 'u').c_str());
  full.clientId((std::string(99, 'u') + ":v18446744073709551615").c_str());
  full.password("synthetic-secret");
  full.producerTopic("sensors/device-test/measur");
  assert(full.applyTo(maximum));
  assert(strlen(maximum.clientId) == MAX_MQTT_CLIENT_ID_LENGTH - 1);

  MqttConfiguration legacy;
  MqttSettingsUpdate legacyListener(legacy);
  const std::string longListener(MAX_TOPIC_LENGTH - 1, 'l');
  legacyListener.listenerTopic(longListener.c_str());
  assert(legacyListener.applyTo(legacy));
  assert(legacy.listenerTopic == longListener);
  assert(std::string(mqttSettingsJson(legacy).c_str()).find(longListener) != std::string::npos);
}

void identityReconnectAndRotation() {
  Fixture f;
  configure(f.cfg.mqtt);
  f.connect();
  assert(f.client.clientId == "device-test:v1");
  assert(f.client.username == "device-test" && f.client.password == std::string(43, 'x'));
  assert(f.client.subscribeCalls == 0);
  assert(f.mqtt.publish("{}"));
  assert(f.client.topic == "sensors/" + std::string(64, 'd') + "/measur");
  assert(f.client.publishCalls == 1);  // One concrete topic, no derived/shared fallback.
  f.client.fail();
  f.mqtt.update(10);
  f.mqtt.update(5010);
  f.client.completeConnect();
  f.mqtt.update(5011);
  assert(f.client.clientId == "device-test:v1" && f.client.subscribeCalls == 0);

  // Save & reboot is the supported rotation boundary, not a live partial edit.
  Fixture reboot;
  reboot.cfg.mqtt = f.cfg.mqtt;
  MqttSettingsUpdate rotation(reboot.cfg.mqtt);
  rotation.clientId("device-test:v2");
  rotation.password("synthetic-rotated-secret");
  assert(rotation.applyTo(reboot.cfg.mqtt));
  reboot.connect();
  assert(reboot.client.clientId == "device-test:v2");
  assert(reboot.client.password == "synthetic-rotated-secret");
  assert(reboot.mqtt.publish("{}") && reboot.client.topic == f.client.topic);
  assert(reboot.client.subscribeCalls == 0);
  assert(Serial.output.find("synthetic-rotated-secret") == std::string::npos);
  assert(Serial.output.find("device-test:v2") == std::string::npos);

  Fixture legacy;
  legacy.connect();
  assert(legacy.client.clientId == "esp8266-abc123");
  std::strcpy(legacy.cfg.mqtt.producerTopic, "sensors/#");
  assert(!legacy.mqtt.publish("{}") && legacy.client.publishCalls == 0);
}
}  // namespace

void mqttSettingsTests() {
  updateAndSerialize();
  identityReconnectAndRotation();
}
