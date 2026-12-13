// The save formats of the Link (firmware/src/saves_format.h) on a computer.
//
//   tools/saves_test.sh [SS_SAVE.BIN]      builds this and runs it; with a real file, the round trip on it too,
//                                          and the same exports and imports done by the SAROO's own savetool
//   saves_test                             an image made here: import, list, export, replace, delete, full, damage
//   saves_test SS_SAVE.BIN                 that, then every save of the file out as .BUP, into an empty image, compared
//   saves_test export SS_SAVE.BIN dir      every save as dir/<slot>/<name>.BUP
//   saves_test import SS_SAVE.BIN slot file.BUP out.BIN
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../firmware/src/saves_format.h"

static int failed;
static void check(bool ok, const char *what, int line) {
    if (!ok) printf("FAIL  line %d: %s\n", line, what), failed++;
}
#define CHECK(what) check(what, #what, __LINE__)

typedef std::vector<uint8_t> Bytes;

static Bytes load(const char *path) {
    Bytes data;
    FILE *file = fopen(path, "rb");
    if (!file) return perror(path), data;
    for (int c; (c = fgetc(file)) != EOF;) data.push_back(c);
    fclose(file);
    return data;
}

static void store(const std::string &path, const uint8_t *data, size_t n) {
    FILE *file = fopen(path.c_str(), "wb");
    if (!file || fwrite(data, 1, n, file) != n) perror(path.c_str()), exit(2);
    fclose(file);
}

// A .BUP made here: size bytes that depend on seed, so two of them never look alike.
static Bytes bup(const char *name, const char *comment, uint32_t size, uint32_t seed) {
    Bytes file(BUP_HEADER + size);
    memcpy(file.data(), "Vmem", 4);
    strncpy((char *)file.data() + 0x10, name, 11);
    strncpy((char *)file.data() + 0x1C, comment, 10);
    file[0x27] = 1;
    ss_put32(file.data() + 0x28, 7759553 + seed);
    ss_put32(file.data() + 0x2C, size);
    ss_put32(file.data() + 0x34, 7759553 + seed);
    for (uint32_t i = 0; i < size; i++) file[BUP_HEADER + i] = (seed = seed * 1103515245 + 12345) >> 16;
    return file;
}

static std::vector<SsSave> saves(const uint8_t *area) {
    std::vector<SsSave> list(SS_BLOCKS);
    int n = ss_list(area, list.data(), list.size());
    list.resize(n < 0 ? 0 : n);
    return list;
}

static Bytes out(const uint8_t *area, const SsSave &save) {
    Bytes file(BUP_HEADER + save.size);
    CHECK(ss_export(area, save, file.data()) == file.size());
    return file;
}

// The blocks an area's map says are in use must be exactly block 0 and the blocks of its saves, none twice.
static bool sound(const uint8_t *area) {
    uint8_t used[SS_BLOCKS / 8] = {1};
    uint32_t free = SS_BLOCKS - 1;
    for (const SsSave &save : saves(area)) {
        const uint8_t *p = area + save.block * SS_BLOCK;
        for (uint32_t i = 0; i < SS_BLOCKS; i++) {
            if (i != save.block && !ss_bit(p + 0x40, i)) continue;
            if (ss_bit(used, i)) return false;
            ss_set(used, i, true);
            free--;
        }
    }
    return ss_list(area, nullptr, 0) >= 0 && !memcmp(used, area + 0x40, sizeof used) && ss_be16(area + 0x0E) == free;
}

static void made_here() {
    static uint8_t image[4 * SS_AREA];
    const uint8_t one[17] = "MK-81200  V1.000", two[17] = "T-3111G   V1.002", other[17] = "MK-81200  V1.999";
    size_t size = ss_new(image);
    CHECK(ss_games(image, size) == 0 && ss_intact(image, size));
    CHECK(ss_games(image, 100) == -1 && ss_games((const uint8_t *)"nothing of the kind", 20) == -1);
    CHECK(ss_create(image, size, sizeof image, one) == 1 && ss_create(image, size, sizeof image, two) == 2 && size == 3 * SS_AREA);
    CHECK(ss_create(image, size, sizeof image, other) == 1 && size == 3 * SS_AREA);  // same first 8 characters: the same game to the SAROO
    CHECK(ss_create(image, size, 3 * SS_AREA, (const uint8_t *)"T-9527G   V1.400") == 0);  // no room
    CHECK(ss_games(image, size) == 2 && ss_intact(image, size) && !ss_intact(image, size - 1) && ss_games(image, size - 1) == 1);
    CHECK(ss_find_game(image, size, two) == 2 && ss_find_game(image, size, (const uint8_t *)"T-9527G   V1.400") == 0);

    uint8_t *area = image + SS_AREA;
    CHECK(sound(area) && saves(area).empty() && ss_be16(area + 0x0E) == 511);
    // Sizes around a block's edge, and the biggest that fits a whole area.
    const uint32_t sizes[] = {1, 127, 128, 129, 5000};
    std::vector<Bytes> files;
    for (uint32_t i = 0; i < 5; i++) {
        char name[12];
        snprintf(name, sizeof name, "SAVE_____%02u", (unsigned)i);
        files.push_back(bup(name, "comment", sizes[i], i + 1));
        CHECK(ss_import(area, one, files[i].data(), files[i].size()) == SS_OK && sound(area));
    }
    std::vector<SsSave> list = saves(area);
    CHECK(list.size() == 5);
    for (uint32_t i = 0; i < list.size(); i++) {
        CHECK(list[i].size == sizes[i] && list[i].blocks == 1 + (sizes[i] + 127) / 128 && list[i].language == 1 && list[i].date == 7759553 + i + 1);
        CHECK(out(area, list[i]) == files[i]);
    }
    CHECK(list[0].block == 1 && list[1].block == 3);  // the lowest free blocks, as the SAROO takes them

    // The same name again, bigger: one save of that name, the new bytes, last in the chain; the others untouched.
    Bytes again = bup("SAVE_____01", "again", 3000, 77);
    CHECK(ss_import(area, one, again.data(), again.size()) == SS_OK && sound(area));
    list = saves(area);
    CHECK(list.size() == 5 && !strcmp(list[4].name, "SAVE_____01") && out(area, list[4]) == again && out(area, list[0]) == files[0] && out(area, list[3]) == files[4]);

    // Out of the middle, the start and the end of the chain.
    CHECK(ss_delete(area, list[2].block) && sound(area) && saves(area).size() == 4);
    CHECK(!ss_delete(area, list[2].block) && !ss_delete(area, 0) && !ss_delete(area, 400) && !ss_delete(area, 9999));  // not there (any more)
    CHECK(ss_delete(area, list[0].block) && ss_delete(area, list[4].block) && sound(area));
    list = saves(area);
    CHECK(list.size() == 2 && out(area, list[0]) == files[2] && out(area, list[1]) == files[4]);
    CHECK(ss_delete(area, list[0].block) && ss_delete(area, list[1].block) && sound(area) && ss_be16(area + 0x0E) == 511 && !ss_be16(area + 0x3E));

    // Full: the biggest save takes everything; nothing else fits, and a refused import changes nothing.
    Bytes whole = bup("WHOLE", "", SS_MAX_DATA, 5), small = bup("SMALL", "", 1, 6), too_big = bup("BIG", "", SS_MAX_DATA + 1, 7);
    CHECK(ss_import(area, one, too_big.data(), too_big.size()) == SS_NOT_BUP);
    CHECK(ss_import(area, one, whole.data(), whole.size()) == SS_OK && sound(area) && ss_be16(area + 0x0E) == 0);
    Bytes before(area, area + SS_AREA);
    CHECK(ss_import(area, one, small.data(), small.size()) == SS_FULL && !memcmp(area, before.data(), SS_AREA));
    CHECK(ss_import(area, one, whole.data(), whole.size()) == SS_OK && sound(area));  // over itself: its own blocks count as free
    list = saves(area);
    CHECK(list.size() == 1 && out(area, list[0]) == whole);

    // What is not a .BUP: short, another magic, a size that the file does not hold, no name.
    Bytes bad = files[4];
    CHECK(ss_import(image + 2 * SS_AREA, two, bad.data(), BUP_HEADER) == SS_NOT_BUP);
    bad[0] = 'X';
    CHECK(ss_import(image + 2 * SS_AREA, two, bad.data(), bad.size()) == SS_NOT_BUP);
    bad = files[4];
    CHECK(ss_import(image + 2 * SS_AREA, two, bad.data(), bad.size() - 1) == SS_NOT_BUP);
    bad[0x10] = 0;
    CHECK(ss_import(image + 2 * SS_AREA, two, bad.data(), bad.size()) == SS_NOT_BUP);
    CHECK(sound(image + 2 * SS_AREA) && saves(image + 2 * SS_AREA).empty());

    // An area the game never formatted (all zeros, as the SAROO leaves a new one) is formatted by the first import.
    uint8_t *fresh = image + 2 * SS_AREA;
    memset(fresh, 0, SS_AREA);
    CHECK(ss_list(fresh, nullptr, 0) == 0);
    CHECK(ss_import(fresh, two, files[3].data(), files[3].size()) == SS_OK && sound(fresh) && !memcmp(fresh + 0x20, two, 16));

    // Damage: a chain that goes round, one that leaves the area, a save with fewer blocks than its size needs.
    Bytes hurt(fresh, fresh + SS_AREA);
    ss_put16(hurt.data() + 1 * SS_BLOCK + 0x3E, 1);
    CHECK(ss_list(hurt.data(), nullptr, 0) == -1 && ss_import(hurt.data(), two, small.data(), small.size()) == SS_DAMAGED);
    ss_put16(hurt.data() + 1 * SS_BLOCK + 0x3E, 600);
    CHECK(ss_list(hurt.data(), nullptr, 0) == -1);
    hurt.assign(fresh, fresh + SS_AREA);
    ss_put32(hurt.data() + 1 * SS_BLOCK + 0x0C, 4000);
    CHECK(ss_list(hurt.data(), nullptr, 0) == -1);

    // A copy back: only the games both have, by the SAROO's rule; not the area held back, not one never formatted.
    static uint8_t older[4 * SS_AREA];
    size_t older_size = ss_new(older);
    int left = -1;
    CHECK(ss_create(older, older_size, sizeof older, two) == 1 && ss_create(older, older_size, sizeof older, (const uint8_t *)"T-9527G   V1.400") == 2);
    CHECK(ss_create(older, older_size, sizeof older, one) == 3);
    CHECK(ss_import(older + SS_AREA, two, small.data(), small.size()) == SS_OK && ss_import(older + 2 * SS_AREA, two, small.data(), small.size()) == SS_OK);
    memset(older + 3 * SS_AREA, 0, SS_AREA);  // "one" was started but never saved in the older copy
    Bytes now(image, image + size);
    bool skip[3] = {false, false, true};
    CHECK(ss_restore(image, size, older, older_size, skip, left) == 0 && left == 2 && !memcmp(image, now.data(), size));  // held back, and no area here
    CHECK(ss_restore(image, size, older, older_size, nullptr, left) == 1 && left == 1);
    CHECK(!memcmp(image + 2 * SS_AREA, older + SS_AREA, SS_AREA) && !memcmp(image, now.data(), 2 * SS_AREA));
    CHECK(ss_restore(image, size, older, older_size, nullptr, left) == 0 && left == 1);  // already the same

    // Which area is the running game's: the one equal to what the console has in memory; when the console is
    // ahead of the file, the one its header names; an area whose header names nobody cannot be told then.
    Bytes memory(image + SS_AREA, image + 2 * SS_AREA);
    CHECK(ss_running(image, size, memory.data(), SS_AREA) == 1 && ss_running(image, size, memory.data(), SS_BLOCK) == 1);
    CHECK(ss_import(memory.data(), one, small.data(), small.size()) == SS_FULL);
    CHECK(ss_delete(memory.data(), ss_find(memory.data(), "WHOLE")) && ss_running(image, size, memory.data(), SS_AREA) == 1);
    memset(memory.data() + 0x20, 0, 16);
    CHECK(ss_running(image, size, memory.data(), SS_AREA) == 0);
    memset(memory.data(), 0, SS_AREA);
    CHECK(ss_running(image, size, memory.data(), SS_AREA) == 0);

    char text[40];
    ss_text((const uint8_t *)"\xC4\xDE\xD7\xB7\xAD\xD7X\0junk", 10, text);  // Dracula X's comment on a real card
    CHECK(!strcmp(text, "\xEF\xBE\x84\xEF\xBE\x9E\xEF\xBE\x97\xEF\xBD\xB7\xEF\xBD\xAD\xEF\xBE\x97X"));
    ss_text((const uint8_t *)"A\x01\x83\x65z", 5, text);
    CHECK(!strcmp(text, "A??ez"));
}

// A real file: every save out as a .BUP and into an image that starts empty; the two must list the same saves
// with the same bytes.
static void real(const Bytes &file) {
    int games = ss_games(file.data(), file.size()), total = 0, same = 0;
    CHECK(games > 0 && ss_intact(file.data(), file.size()));
    Bytes copy(file.size());
    size_t size = ss_new(copy.data());
    for (int slot = 1; slot <= games; slot++) {
        const uint8_t *area = file.data() + slot * SS_AREA, *id = file.data() + slot * 16;
        CHECK(ss_list(area, nullptr, 0) >= 0 && (!ss_formatted(area) || sound(area)));
        CHECK(ss_create(copy.data(), size, copy.size(), id) == slot);
        uint8_t *twin = copy.data() + slot * SS_AREA;
        std::vector<SsSave> list = saves(area);
        for (const SsSave &save : list) {
            Bytes one = out(area, save);
            CHECK(ss_import(twin, id, one.data(), one.size()) == SS_OK);
        }
        std::vector<SsSave> back = saves(twin);
        CHECK(back.size() == list.size() && sound(twin));
        for (size_t i = 0; i < back.size() && i < list.size(); i++) {
            CHECK(!strcmp(back[i].name, list[i].name) && back[i].size == list[i].size && back[i].date == list[i].date && back[i].blocks == list[i].blocks);
            CHECK(!memcmp(back[i].comment, list[i].comment, 11) && back[i].language == list[i].language && out(twin, back[i]) == out(area, list[i]));
        }
        char name[17] = {};
        memcpy(name, id, 16);
        printf("  slot %d [%s] %s, %d save(s), %u free blocks\n", slot, name, ss_formatted(area) ? "formatted" : "never used", (int)list.size(), (unsigned)ss_be16(area + 0x0E));
        for (const SsSave &save : list) {
            char comment[40];
            ss_text(save.comment, 10, comment);
            printf("    %-11s  %5u bytes  %3u blocks  lang %u  date %u  \"%s\"\n", save.name, (unsigned)save.size, save.blocks, save.language, (unsigned)save.date, comment);
        }
        total += list.size();
        // The area's header keeps the id only in some real areas, so compare from the chain on (0x3E).
        same += !memcmp(twin + 0x3E, area + 0x3E, SS_AREA - 0x3E);
    }
    CHECK(size == file.size() && !memcmp(copy.data(), file.data(), SS_AREA));  // the index comes out the same
    printf("  %d games, %d saves; %d area(s) rebuilt byte for byte\n", games, total, same);
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "export")) {
        Bytes file = load(argv[2]);
        for (int slot = 1, games = ss_games(file.data(), file.size()); slot <= games; slot++) {
            const uint8_t *area = file.data() + slot * SS_AREA;
            for (const SsSave &save : saves(area)) {
                std::string folder = std::string(argv[3]) + "/" + std::to_string(slot);
                if (system(("mkdir -p '" + folder + "'").c_str())) return 2;
                Bytes one = out(area, save);
                store(folder + "/" + save.name + ".BUP", one.data(), one.size());
            }
        }
        return failed != 0;
    }
    if (argc == 6 && !strcmp(argv[1], "import")) {
        Bytes file = load(argv[2]), one = load(argv[4]);
        int slot = atoi(argv[3]);
        if (slot < 1 || slot > ss_games(file.data(), file.size())) return puts("no such slot"), 2;
        int result = ss_import(file.data() + slot * SS_AREA, file.data() + slot * 16, one.data(), one.size());
        if (result != SS_OK) return printf("refused (%d)\n", result), 1;
        store(argv[5], file.data(), file.size());
        return 0;
    }
    made_here();
    if (argc == 2) {
        Bytes file = load(argv[1]);
        if (file.empty()) return 2;
        real(file);
    }
    puts(failed ? "saves: FAILED" : "saves: ok");
    return failed != 0;
}
