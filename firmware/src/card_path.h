// What the page may ask about the SAROO's card, and how the monitor's answers read (files.cpp). No Arduino in
// here: tools/files_test.cpp runs it on a computer.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// A path that may go into a monitor command: /SAROO or below it, one line (a CR in it would start a second
// command), no way up, and short enough for the monitor's line (640) and cart_fread's (320).
static bool card_path_ok(const char *path) {
    size_t n = strlen(path);
    if (n < 6 || n > 250 || strncasecmp(path, "/SAROO", 6) || (path[6] && path[6] != '/') || path[n - 1] == '/' || path[n - 1] == ' ') return false;
    for (const char *p = path; *p; p++) {
        if ((uint8_t)*p < 0x20 || *p == 0x7f || *p == '\\') return false;
        if (*p != '/') continue;
        if (p[1] == '/' || p[1] == ' ') return false;
        size_t dots = strspn(p + 1, ".");
        if (dots && dots < 3 && (p[1 + dots] == '/' || !p[1 + dots])) return false;  // "." and ".."
    }
    return true;
}

// Not to be written or deleted from the page: what the SAROO starts from, what its firmware would flash
// (/SAROO/update with auto_update), and the two files it keeps open the whole time. Its FatFs has no file locks
// (FF_FS_LOCK 0), so nothing else would stop a write under an open file.
static bool card_path_protected(const char *path) {
    static const char *const keep[] = {"", "/ISO", "/mcuapp.bin", "/mcuapp.orig.bin", "/mculink.bin", "/ssfirm.bin", "/SS_SAVE.BIN", "/SS_MEMS.BIN", "/update"};
    const char *rest = path + 6;
    for (const char *name : keep)
        if (!strcasecmp(rest, name)) return true;
    return !strncasecmp(rest, "/update/", 8);
}

// The next entry of an "ls" answer ("d          0 name\r\n", "f     123456 name\r\n"); at moves past it.
// games.h has one without the size.
static bool ls_entry(const char *&at, bool &dir, uint32_t &size, const char *&name, size_t &name_n) {
    for (const char *end; (end = strchr(at, '\n')); at = end + 1) {
        size_t n = end - at - (end > at && end[-1] == '\r');
        if (n > 13 && (at[0] == 'd' || at[0] == 'f') && at[1] == ' ' && at[12] == ' ') {
            dir = at[0] == 'd';
            size = strtoul(at + 2, nullptr, 10);
            name = at + 13;
            name_n = n - 13;
            at = end + 1;
            return true;
        }
    }
    return false;
}

// How a file command ended: the FatFs code of its last "err <n>" line (0 = done, 4 no file, 5 no path, 7 denied:
// a folder that is not empty), -1 without one, -2 when the monitor only echoed the line: a command it does not
// have ("eco: fmkdir ...").
static int monitor_err(const char *answer) {
    int err = -1;
    for (const char *line = answer; line; line = strchr(line, '\n')) {
        line += *line == '\n';
        if (!strncmp(line, "eco: ", 5)) return -2;
        if (!strncmp(line, "err ", 4)) err = atoi(line + 4);
    }
    return err;
}
