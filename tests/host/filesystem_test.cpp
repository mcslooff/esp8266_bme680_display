#include <cassert>
#include "../../src/storage/MeasurementFilesystem.h"
#include "PublishingFixture.h"

void filesystemTests() {
  Fixture f;
  f.cfg.measurement.publishMqtt = true;
  f.fs.seed("legacy-or-damaged-buffer\r\n");
  f.fs.end();
  f.fs.failMount = true;
  assert(!mountMeasurementFilesystem(f.fs));
  assert(!f.fs.autoFormat && f.fs.formatCalls == 0);
  assert(f.fs.buffered() == "legacy-or-damaged-buffer\r\n");
  assert(!f.buffered.publish(f.measurement, 0));
  f.buffered.update(0);
  assert(f.fs.buffered() == "legacy-or-damaged-buffer\r\n");

  // Repeated boots must not format an incompatible/corrupt partition either.
  assert(!mountMeasurementFilesystem(f.fs));
  assert(f.fs.formatCalls == 0 && f.fs.beginCalls == 2);
  assert(f.fs.buffered() == "legacy-or-damaged-buffer\r\n");

  FS rejectedConfig;
  rejectedConfig.end();
  rejectedConfig.failConfig = true;
  assert(!mountMeasurementFilesystem(rejectedConfig));
  assert(rejectedConfig.beginCalls == 0);

  // Simulate a verified offline conversion, then boot with a non-empty buffer.
  f.fs.seed("one\r\ntwo\r\n");
  f.fs.failMount = false;
  assert(mountMeasurementFilesystem(f.fs));
  assert(!f.fs.autoFormat && f.fs.formatCalls == 0);
  f.connect();
  BufferedPublisher firstBoot(f.publisher, f.serializer, f.fs, f.cfg.measurement, f.log);
  firstBoot.update(10);
  assert(f.client.payload == "one");
  assert(f.fs.buffered() == "one\r\ntwo\r\n");
  f.fs.end();  // Simulate losing the mount as well as the replay cursor on reboot.
  assert(mountMeasurementFilesystem(f.fs));
  BufferedPublisher reboot(f.publisher, f.serializer, f.fs, f.cfg.measurement, f.log);
  reboot.update(20);
  assert(f.client.payload == "one");  // The RAM cursor resets; original data survives.
  reboot.update(30);
  assert(f.client.payload == "two");
  reboot.update(40);
  assert(!f.fs.exists("buffer.json"));
}
