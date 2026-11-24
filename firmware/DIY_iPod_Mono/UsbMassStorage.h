#pragma once
#include "Config.h"

class UsbMassStorageService {
public:
#if FEATURE_USB_MSC
  void begin();
  void loop();
  bool busy() const;
  bool attached() const;
#else
  void begin() {}
  void loop() {}
  bool busy() const { return false; }
  bool attached() const { return false; }
#endif
};

extern UsbMassStorageService usbStorage;
