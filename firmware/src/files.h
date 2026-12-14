// The SAROO's SD card for the page (files.cpp): its folders and files, and the SAROO's own configuration.
#pragma once
#include <WebServer.h>

// Adds to the web server:
//   GET    /api/ls?dir=/SAROO/ISO   {"dir","entries":[{"name","dir":bool,"size"}]}
//   GET    /card/<path>             the file
//   PUT    /card/<path>             write it (the request's body, never held in memory)
//   DELETE /card/<path>             a file, or a folder that is empty (there is no making one: the SAROO's FatFs has no f_mkdir)
//   GET    /api/config              /SAROO/saroocfg.txt; header X-From: card, or link = the copy of the last time
//   PUT    /api/config[?new=1]      write it: the one before is kept on the Link, the new one read back
//   GET    /cfg/previous.txt        that copy
//   POST   /api/rescan              read the list of games again
// Everything that touches the card answers 409 while cart_files_ok() says no.
void files_begin(WebServer &server);
// One setting of saroocfg.txt ("key = value", the first line that sets it, or a new one on top), on the card.
// keep: only when the file has none.
bool config_set(const char *key, const String &value, bool keep = false);
