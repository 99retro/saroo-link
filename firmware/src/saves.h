// The saves on the page and back onto the card (saves.cpp).
#pragma once
#include <Arduino.h>
#include <WebServer.h>

// The page's routes under /api/saves and /api/drive, and the Google Drive copies (drive.cpp).
void saves_begin(WebServer &web);
// The MD5 of the Link's current copy of the card's save file ("" while there is none), and the copy itself:
// PSRAM that the caller frees. False: no copy.
String saves_md5();
bool saves_copy(uint8_t *&data, size_t &size);
// A whole save file (one brought from the Drive) back onto the card, by the rules at the top of saves.cpp.
// Answers what the page's own requests answer: {"ok","why","n","left"}.
String saves_restore(const uint8_t *file, size_t size);
// One save taken off the card: the game's slot in SS_SAVE.BIN, the save's first block and its name (as listed).
bool saves_erase(int slot, uint32_t block, const String &name);
