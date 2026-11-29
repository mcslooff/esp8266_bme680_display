#pragma once
#include <LittleFS.h>

// A failed mount may mean legacy SPIFFS data or corruption, not an empty device.
// Provision/convert the partition offline; never format it during normal boot.
inline bool mountMeasurementFilesystem(FS& filesystem) {
  LittleFSConfig config;
  config.setAutoFormat(false);
  return filesystem.setConfig(config) && filesystem.begin();
}
