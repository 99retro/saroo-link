// firmware/src/card_path.h on a computer: which paths the page may name, and how the monitor's answers read.
//   c++ -std=c++17 -Wall -o tools/ra/build/files_test tools/files_test.cpp && tools/ra/build/files_test
#include <cstdio>
#include <string>

#include "../firmware/src/card_path.h"

static int failed;
static void check(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
#define CHECK(what) check(what, #what)

int main() {
    CHECK(card_path_ok("/SAROO"));
    CHECK(card_path_ok("/SAROO/ISO/Daytona USA (J)/Daytona USA.cue"));
    CHECK(card_path_ok("/saroo/ISO/..hidden/a...b"));
    CHECK(!card_path_ok("/"));
    CHECK(!card_path_ok("/SAROOX/a"));
    CHECK(!card_path_ok("/SAROO/"));
    CHECK(!card_path_ok("/SAROO/../ramimage.bin"));
    CHECK(!card_path_ok("/SAROO/ISO/.."));
    CHECK(!card_path_ok("/SAROO/./a"));
    CHECK(!card_path_ok("/SAROO//a"));
    CHECK(!card_path_ok("/SAROO/a\\..\\b"));
    CHECK(!card_path_ok("/SAROO/a\rfrm /SAROO/ssfirm.bin"));  // a second command for the monitor
    CHECK(!card_path_ok("/SAROO/a\nb"));
    CHECK(!card_path_ok(("/SAROO/" + std::string(250, 'a')).c_str()));

    CHECK(card_path_protected("/SAROO"));
    CHECK(card_path_protected("/SAROO/iso"));
    CHECK(card_path_protected("/SAROO/mculink.bin"));
    CHECK(card_path_protected("/SAROO/SSFIRM.BIN"));
    CHECK(card_path_protected("/SAROO/ss_save.bin"));
    CHECK(card_path_protected("/SAROO/update/ssmaster.bin"));
    CHECK(!card_path_protected("/SAROO/saroocfg.txt"));
    CHECK(!card_path_protected("/SAROO/ISO/Sonic R/Sonic R.bin"));
    CHECK(!card_path_protected("/SAROO/updates.txt"));

    // An answer as the monitor sends it: the echo of the command, the entries, the prompt.
    const char *listing = "ls /SAROO/ISO/A d\r\nd          0 Sub Folder\r\nf  734003200 Daytona USA (J).bin\r\nf        117 d f.cue\r\nSAROO> ";
    const char *at = listing, *name;
    bool dir;
    uint32_t size;
    size_t n;
    CHECK(ls_entry(at, dir, size, name, n) && dir && size == 0 && std::string(name, n) == "Sub Folder");
    CHECK(ls_entry(at, dir, size, name, n) && !dir && size == 734003200 && std::string(name, n) == "Daytona USA (J).bin");
    CHECK(ls_entry(at, dir, size, name, n) && !dir && size == 117 && std::string(name, n) == "d f.cue");
    CHECK(!ls_entry(at, dir, size, name, n));
    CHECK(monitor_err(listing) == -1);
    CHECK(monitor_err("ls /SAROO/none\r\nerr 5\r\nSAROO> ") == 5);
    CHECK(monitor_err("frm /SAROO/err 9\r\nerr 0\r\nSAROO> ") == 0);
    CHECK(monitor_err("frm /SAROO/ISO/Full\r\nerr 7\r\nSAROO> ") == 7);
    CHECK(monitor_err("fmkdir /SAROO/ISO/New\r\neco: fmkdir /SAROO/ISO/New\r\nSAROO> ") == -2);
    CHECK(monitor_err("") == -1);
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed != 0;
}
