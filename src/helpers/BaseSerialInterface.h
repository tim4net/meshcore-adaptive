#pragma once

#include <Arduino.h>

#define MAX_FRAME_SIZE  176   // +4 for transport codes (region scoping)

class BaseSerialInterface {
protected:
  BaseSerialInterface() { }

public:
  virtual void enable() = 0;
  virtual void disable() = 0;
  virtual bool isEnabled() const = 0;

  virtual bool isConnected() const = 0;
  virtual void loop() {};

  virtual bool isWriteBusy() const = 0;
  virtual size_t writeFrame(const uint8_t src[], size_t len) = 0;
  virtual size_t checkRecvFrame(uint8_t dest[]) = 0;

  // True only when the most recently received frame arrived on a local
  // interface (USB, Bluetooth, hardware serial). Network interfaces
  // (WiFi TCP, Ethernet) are unauthenticated, so sensitive commands
  // (wifi clone, private-key export, update administration) must check
  // this. Default is false: fail closed for interface types that do
  // not track frame origin.
  virtual bool lastFrameFromLocalInterface() const { return false; }

  // Write a reply only to the interface the last frame arrived on,
  // instead of broadcasting to every enabled interface. Used for CLI
  // replies and private-key export so a passive network client cannot
  // observe a local session. Default: plain writeFrame (single
  // interface builds have nowhere else for the frame to go).
  virtual size_t writeFrameToLastRecv(const uint8_t src[], size_t len) {
    return writeFrame(src, len);
  }
};
