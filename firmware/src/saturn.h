// The Saturn driven from the Link, with nobody at the console: reset, the SAROO menu's buttons, a game by name.
#pragma once
#include <Arduino.h>

void saturn_begin();
// From any task; done in the background, what happened goes to the log. action: "reset", "launch" (arg: part of
// the game's name as the SAROO's list shows it), "press" (arg: the menu's button bits, e.g. 0x0400 for A; 0x0800 START; in Daytona USA too),
// "button" (arg: a URL POSTed to press the console's RESET button when a game freezes; empty: none), "poke" (in a
// game: "at value calls peek", a byte held in its memory for that many hook calls, and a long read back).
bool saturn_do(const String &action, const String &arg);
