#pragma once
#include "ConfigManager.h"
#include <stddef.h>

// On-flash V3 layout. Never replace these topic arrays with MAX_TOPIC_LENGTH.
// The unchanged shared sections are pinned by the offsets/size below; changes
// to them require another explicit legacy layout/migration review.
namespace config_v3 {
struct MqttConfiguration {
  char broker[200];
  int port;
  char producerTopic[20];
  char listenerTopic[20];
  char username[100];
  char password[64];
};

struct AppConfig {
  char mode[20];
  AccessPointConfiguration accessPoint;
  StationConfiguration station;
  HttpServerConfiguration server;
  HttpPostConfiguration httpPost;
  MqttConfiguration mqtt;
  NtpConfiguration ntp;
  PowerConfig power;
  MeasurementConfiguration measurement;
};

static_assert(sizeof(MqttConfiguration) == 408, "V3 MQTT layout changed");
static_assert(offsetof(AppConfig, accessPoint) == 20, "V3 AP offset changed");
static_assert(offsetof(AppConfig, mqtt) == 780, "V3 MQTT offset changed");
static_assert(offsetof(AppConfig, ntp) == 1188, "V3 NTP offset changed");
static_assert(sizeof(AppConfig) == 1420, "V3 EEPROM layout changed");
}  // namespace config_v3
