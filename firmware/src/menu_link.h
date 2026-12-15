// The SAROO Link's own menu on the Saturn (menu/ in this repo), seen from the Link: its mailbox (menu_link.cpp).
#pragma once
#include <Arduino.h>
#include <WebServer.h>

void menu_link_begin();
// The SAROO Link's menu is the one on the Saturn (its mailbox is there; stock ssfirm v0.9 has none).
bool menu_link_there();
// ...and it is running right now: in the menu, not in a game.
bool menu_link_alive();
// Start the game at this place of the SAROO's list (IMGINFO). Only while menu_link_alive().
bool menu_link_launch(uint32_t index);
// GET /api/settings {"sort_mode","auto_update","music","background"} (music, background: 0 none, 1 on, 2 off),
// POST /api/settings?key=<one of those>&value=<n>: the same settings as the menu's Settings tab.
void menu_link_web(WebServer &web);
