// A box of two lines of text over the running game (ss-agent/popup.S paints it; see popup.cpp).
#pragma once
#include <Arduino.h>

void popup_begin();
// From any task; shown for a few seconds once the cable is free. 37 characters a line, plain ASCII.
void popup_show(const String &headline, const String &title);
