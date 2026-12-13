// The "achievement unlocked" box over the running game (ss-agent/popup.S paints it; see popup.cpp).
#pragma once
#include <Arduino.h>

void popup_begin();
// From any task; shown for a few seconds once the cable is free. Three lines of 32 characters, plain ASCII
// (headline in gold, title in white, text in grey) and the badge fetched from image_url (PNG; none: a gold square).
void popup_show(const String &headline, const String &title, const String &text = "", const String &image_url = "");
