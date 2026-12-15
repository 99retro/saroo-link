// Cheats: Action Replay codes per game, kept on the Link (/cheats/<md5>.txt) and written by the agent into the
// game's memory on every interrupt while it runs (cheats_text.h, ss-agent/agent.S).
#pragma once
#include <Arduino.h>

void cheats_start(const String &md5);  // a game started (ra.cpp: its header's MD5), "" none
String cheats_get(const String &md5);
// Kept, and in the game right away when it is the one running. The answer: what is on, and what was left out.
String cheats_set(const String &md5, const String &text);
bool cheats_on();  // codes are being written into the game running: its achievements wait
