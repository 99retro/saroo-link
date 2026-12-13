// RetroAchievements on the Link (see ra.cpp).
#pragma once
#include <Arduino.h>

#include "mqtt_payload.h"

void ra_begin();
// Log in with a password; it is exchanged for a token, which is what gets stored.
void ra_login(const String &user, const String &password);
void ra_logout();
// A plain HTTPS GET with the Link's user agent (the list of games asks the server which ones it knows).
bool ra_http_get(const String &url, String &body);
// Multi-line, human readable state for the status page.
String ra_status();
// The same state as data, for MQTT (a copy).
RaState ra_state();
