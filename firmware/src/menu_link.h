// The SAROO Link's own menu on the Saturn (menu/ in this repo), seen from the Link: its mailbox (menu_link.cpp).
#pragma once
#include <Arduino.h>

void menu_link_begin();
// The SAROO Link's menu is the one on the Saturn (its mailbox is there; stock ssfirm v0.9 has none).
bool menu_link_there();
// ...and it is running right now: in the menu, not in a game.
bool menu_link_alive();
// Start the game at this place of the SAROO's list (IMGINFO). Only while menu_link_alive().
bool menu_link_launch(uint32_t index);
