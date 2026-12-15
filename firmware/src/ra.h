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
// The running game's achievements, as JSON for the page: title, description, points, unlocked, progress
// ("12/50"), percent, bucket (rcheevos' group: "Unlocked", "Almost There"...), badge (an image URL).
String ra_achievements();
// n bytes (up to 4 KiB) of a running game's memory at the Saturn's address `at`, copied by the agent inside the
// game's interrupt (no peek: safe while it plays).
bool ra_ram(uint32_t at, uint8_t *dst, uint32_t n);
