#pragma once

#include <stdint.h>

class ServoDriver {
 public:
  void begin();
  void write(int deg);
  void release();
  int  angle() const { return deg_; }

 private:
  void writeUs(uint32_t us);
  int  deg_ = -1;
  bool ready_ = false;
};
