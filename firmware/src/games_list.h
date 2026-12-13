// The list of games on the card for the page (games.cpp).
#pragma once
#include <Arduino.h>

void games_begin();
// Read the card again (when the SAROO shows up). Returns at once; the work is done by a task.
void games_scan();
// {"scanning":bool,"games":[{"name","product","id","set","gid"}]}; id: null not asked yet, 0 not on RetroAchievements.
String games_json();
