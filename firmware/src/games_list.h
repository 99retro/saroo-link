// The list of games on the card for the page (games.cpp).
#pragma once
#include <Arduino.h>

void games_begin();
// Read the card again (when the SAROO shows up). Returns at once; the work is done by a task.
void games_scan();
// {"scanning":bool,"games":[{"name","product","id","set","gid"}]}; id: null not asked yet, 0 not on RetroAchievements.
String games_json();
// For the SAROO Link's menu (menu_link.cpp): a folder of /SAROO/ISO on RetroAchievements (0 not known yet, 1 no
// set, 2 a set), and how many of the card's games have a set.
int games_ra(const String &folder);
void games_count(int &with, int &total);
