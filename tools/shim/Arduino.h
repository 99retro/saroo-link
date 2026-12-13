// Stand-in for Arduino.h so the firmware's pure headers (mqtt_payload.h) compile on a computer.
#pragma once
#include <cstdint>
#include <string>

struct String : std::string {
    using std::string::string;
    String(const std::string &s) : std::string(s) {}
};
