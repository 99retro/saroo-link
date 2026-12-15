// The SAROO's SD card for the page (files.cpp): its folders and files, and the SAROO's own configuration.
#pragma once
#include <WebServer.h>

// Adds to the web server:
//   GET    /api/ls?dir=/SAROO/ISO   {"dir","entries":[{"name","dir":bool,"size"}]}
//   GET    /card/<path>             the file
//   PUT    /card/<path>             write it (the request's body, never held in memory)
//   DELETE /card/<path>             a file, or a folder that is empty
//   POST   /api/mkdir?dir=<path>    a folder (the module's mkdir: fw-link/src/ff_link.c)
//   GET    /api/config              /SAROO/saroocfg.txt; header X-From: card, or link = the copy of the last time
//   PUT    /api/config[?new=1]      write it: the one before is kept on the Link, the new one read back
//   GET    /cfg/previous.txt        that copy
//   POST   /api/rescan              read the list of games again
// Everything that touches the card answers 409 while cart_files_ok() says no.
void files_begin(WebServer &server);
// One setting of [global] in saroocfg.txt ("key = value": its line, or a new one at the top of the section), on the card.
// keep: only when the file has none.
bool config_set(const char *key, const String &value, bool keep = false);
// A number of [global] in saroocfg.txt, fallback when there is none or the card cannot be read.
int config_value(const char *key, int fallback);
// A file of the card to another name (card_path.h: monitor_err; -4 too big to copy without the module's "mv").
int card_move(const String &from, const String &to);
// A file of the card replaced whole and safely: the new one written beside it and read back, then put in its
// place; the old one taken away only once the new one is there (back in its place if the new one could not go).
// 0 done; otherwise as card_move, or -5 the new one did not write. Only while cart_files_ok().
int card_replace(const String &path, const uint8_t *data, uint32_t size);
// A game's section of saroocfg.txt (by the game's 16-character id, as the SAROO matches them): its lines ("" when
// there is none), and its lines that start with prefix put in place of by line ("": taken out; the section made
// when there is none).
String config_game(const String &gid);
bool config_game_set(const String &gid, const char *prefix, const String &line);
// A folder of the card with everything in it.
int card_rmdir(const String &dir);
// Has this game (a folder of /SAROO/ISO) a cover in cover.bin: 1 yes, 0 no, -1 could not tell. remove: taken away
// (0 when done).
int cover_of(const String &folder, bool remove);
// /api/cover (covers.cpp): a game's picture in /SAROO/cover.bin, read, put or taken away.
void covers_begin(WebServer &server);
