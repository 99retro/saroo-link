// Time played, the last start and the favourites, per game (played_text.h).
#pragma once
#include <Arduino.h>

void played_begin();
void played_start(const String &md5);  // a game started (ra.cpp: its header's MD5)
void played_tick(bool playing);        // every couple of seconds (main.cpp): adds the time while a game runs
bool played_fav(const String &md5, bool on);
String played_json();
