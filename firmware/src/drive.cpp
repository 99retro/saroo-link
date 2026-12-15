// Copies of the saves in the owner's Google Drive: SC64 Link's drive.cpp, with the way back it left for later.
//
// The Link keeps a copy of the card's save file in its own flash (/saves/SS_SAVE.BIN). Here every new copy also
// goes to a folder "SAROO Link" in a Google Drive, each one a file of its own: the folder is the history, its
// newest KEPT files. Any of them can be put back onto the card from the page, by the rules of saves.cpp.
// ponytail: SS_MEMS.BIN (the saves of the "extended memory cartridge") is not copied by the Link at all: 8 MiB,
// more than its flash holds. Copy its header and the blocks in use when someone keeps saves there.
//
// Signing in is Google's way for devices with no keyboard: the Link asks for a code, the owner types it at
// google.com/device on any phone or computer, and the Link is handed a token to keep. It asks for the narrowest
// permission there is (drive.file): the files this app itself makes, nothing else in the Drive. The app's secret
// is not in this firmware: codes and tokens are asked for through SC64 Link's relay (its relay/worker.js, POST
// /drive/code and /drive/token, which have nothing of the N64 in them), so Google's page names the app that is
// registered there. The saves go straight to Google.
//
// One task, started when there is something to do; every call to Google is made from it and may take seconds.
#include "drive.h"

#include <MD5Builder.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>

#include "cart.h"
#include "drive_text.h"
#include "json.h"
#include "saves.h"

static const char *const RELAY = "https://sc64-link-relay.udemyfreecourses.workers.dev";
static const char *const FOLDER = "SAROO Link", *const NAME = "SS_SAVE.BIN";
static const char *const API = "https://www.googleapis.com/drive/v3/files";
static const char *const UPLOAD = "https://www.googleapis.com/upload/drive/v3/files";
static const size_t KEPT = 30;  // copies left in the folder; a copy is made when a game starts with saves that changed

enum State { OFF, ASKING, CODE, ON, FAILED };
static volatile State state;
static volatile bool want_login, want_logout, want_sync;
static const char *volatile busy = "";
static String refresh, pass, folder, sent;                                                          // (the task's own)
static String user_code, verify_url, account, last, problem, restore_id, versions = "[]", result = "null", folder_shown;  // (shown: behind the lock)
static uint32_t access_until, code_until, retry_at;
static SemaphoreHandle_t lock;
static TaskHandle_t task;

static void show(String &what, const String &value) {
    xSemaphoreTake(lock, portMAX_DELAY);
    what = value;
    xSemaphoreGive(lock);
}

// ---------------------------------------------------------------- calls

struct Body {
    char *data;
    size_t length;
};

static esp_err_t on_http(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
    int status = esp_http_client_get_status_code(event->client);
    if (status >= 300 && status < 400) return ESP_OK;  // the note that comes with a redirect is not the answer
    Body *body = (Body *)event->user_data;
    // In PSRAM: an answer may be a whole save file. ponytail: grown a piece at a time, fine for half a megabyte.
    char *grown = (char *)ps_realloc(body->data, body->length + event->data_len + 1);
    if (!grown) return ESP_FAIL;
    memcpy(grown + body->length, event->data, event->data_len);
    body->data = grown;
    body->length += event->data_len;
    body->data[body->length] = 0;
    return ESP_OK;
}

// One HTTPS request: the status (0: it did not get there) and what came back, which the caller frees.
static int call(esp_http_client_method_t method, const String &url, const char *type, const void *data, size_t length, Body &body, bool signed_in = true) {
    body = {};
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 30000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_http;
    config.user_data = &body;
    config.buffer_size_tx = 2048;  // the token in the header is long
    esp_http_client_handle_t http = esp_http_client_init(&config);
    esp_http_client_set_method(http, method);
    String bearer = "Bearer " + pass;
    if (signed_in) esp_http_client_set_header(http, "Authorization", bearer.c_str());
    if (type) esp_http_client_set_header(http, "Content-Type", type);
    if (data) esp_http_client_set_post_field(http, (const char *)data, length);
    int status = esp_http_client_perform(http) == ESP_OK ? esp_http_client_get_status_code(http) : 0;
    esp_http_client_cleanup(http);
    return status;
}

// The same for an answer that is text.
static int ask(esp_http_client_method_t method, const String &url, const char *type, const void *data, size_t length, String &answer, bool signed_in = true) {
    Body body;
    int status = call(method, url, type, data, length, body, signed_in);
    answer = body.data ? String(body.data) : String();
    free(body.data);
    return status;
}

static int form(const char *door, const String &fields, String &answer) {
    return ask(HTTP_METHOD_POST, String(RELAY) + door, "application/x-www-form-urlencoded", fields.c_str(), fields.length(), answer, false);
}

static void keep() {
    Preferences prefs;
    prefs.begin("drive", false);
    prefs.putString("refresh", refresh);
    prefs.putString("account", account);
}

static void forget(const char *why) {
    refresh = pass = sent = "";
    show(account, "");
    show(versions, "[]");
    show(last, "");
    show(problem, why);
    keep();
    state = *why ? FAILED : OFF;
}

// ---------------------------------------------------------------- signing in

static bool token() {  // an access token that is still good
    if (pass.length() && (int32_t)(millis() - access_until) < 0) return true;
    String answer;
    int status = form("/drive/token", "refresh_token=" + drive_escaped(refresh), answer);
    if (status == 200 && drive_value(answer, "access_token").length()) {
        pass = drive_value(answer, "access_token");
        access_until = millis() + (max(drive_value(answer, "expires_in").toInt(), 120L) - 60) * 1000;
        return true;
    }
    logf("drive: no token (%d %s: %s)", status, drive_value(answer, "error").c_str(), drive_value(answer, "error_description").c_str());
    if (status == 400 || status == 401) forget("Google no longer lets the Link in: connect again");  // the owner took the access back
    return false;
}

static void login() {
    want_login = false;
    state = ASKING;
    show(problem, "");
    String answer;
    int status = form("/drive/code", "", answer);
    String device = drive_value(answer, "device_code");
    if (status != 200 || !device.length()) {
        logf("drive: no code (%d %s)", status, drive_value(answer, "error").c_str());
        show(problem, status == 501 ? "this relay has no Google sign-in" : "could not ask Google for a code");
        state = refresh.length() ? ON : FAILED;
        return;
    }
    show(user_code, drive_value(answer, "user_code"));
    show(verify_url, drive_value(answer, "verification_url"));
    uint32_t every = max(drive_value(answer, "interval").toInt(), 5L) * 1000, life = max(drive_value(answer, "expires_in").toInt(), 60L) * 1000;
    code_until = millis() + life;
    state = CODE;
    for (uint32_t began = millis(); millis() - began < life && !want_logout && !want_login;) {
        for (uint32_t waited = 0; waited < every && !want_logout && !want_login; waited += 250) delay(250);
        status = form("/drive/token", "device_code=" + drive_escaped(device), answer);
        String error = drive_value(answer, "error");
        if (status == 200 && drive_value(answer, "refresh_token").length()) {
            refresh = drive_value(answer, "refresh_token");
            pass = drive_value(answer, "access_token");
            access_until = millis() + (max(drive_value(answer, "expires_in").toInt(), 120L) - 60) * 1000;
            String who;
            if (ask(HTTP_METHOD_GET, "https://www.googleapis.com/drive/v3/about?fields=user(emailAddress)", nullptr, nullptr, 0, who) == 200) {
                show(account, drive_value(who, "emailAddress"));
            }
            keep();
            logf("drive: connected");
            state = ON;
            want_sync = true;
            return;
        }
        if (error == "slow_down") every += 5000;
        else if (error != "authorization_pending" && status) {
            logf("drive: sign-in ended (%d %s)", status, error.c_str());
            show(problem, error == "access_denied" ? "the access was refused at Google's page" : "Google did not accept the sign-in");
            state = refresh.length() ? ON : FAILED;
            return;
        }
    }
    if (!want_login) show(problem, want_logout ? "" : "the code ran out: connect again");
    state = refresh.length() ? ON : want_logout ? OFF : FAILED;
}

// ---------------------------------------------------------------- the copies

// The folder is looked for every time: one the owner threw away is simply made again.
static bool find_folder() {
    String answer, query = String("name='") + FOLDER + "' and mimeType='application/vnd.google-apps.folder' and trashed=false";
    if (ask(HTTP_METHOD_GET, String(API) + "?fields=files(id)&q=" + drive_escaped(query), nullptr, nullptr, 0, answer) != 200) return false;
    folder = drive_value(answer, "id");
    if (!folder.length()) {
        String make = String("{\"name\":") + json(FOLDER) + ",\"mimeType\":\"application/vnd.google-apps.folder\"}";
        if (ask(HTTP_METHOD_POST, String(API) + "?fields=id", "application/json", make.c_str(), make.length(), answer) != 200) return false;
        folder = drive_value(answer, "id");
    }
    show(folder_shown, folder);
    return folder.length() > 0;
}

// The copies in the folder, newest first, also as the page's list.
static bool list(std::vector<DriveFile> &files) {
    String answer, query = "'" + folder + "' in parents and name='" + NAME + "' and trashed=false";
    String url = String(API) + "?pageSize=100&orderBy=createdTime%20desc&fields=files(id,md5Checksum,size,createdTime)&q=" + drive_escaped(query);
    if (ask(HTTP_METHOD_GET, url, nullptr, nullptr, 0, answer) != 200) return false;
    files = drive_files(answer);
    String text = "[";
    for (size_t i = 0; i < files.size(); i++) text += String(i ? "," : "") + "{\"id\":" + json(files[i].id) + ",\"time\":" + json(files[i].time) + ",\"size\":" + files[i].size + "}";
    show(versions, text + "]");
    show(last, files.empty() ? String() : files[0].time);
    return true;
}

static int create(const uint8_t *data, size_t size) {
    String head = String("--saroolink\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n{\"name\":") + json(NAME) + ",\"parents\":[" + json(folder) +
                  "]}\r\n--saroolink\r\nContent-Type: application/octet-stream\r\n\r\n", answer;
    const char *tail = "\r\n--saroolink--";
    uint8_t *whole = (uint8_t *)ps_malloc(head.length() + size + strlen(tail));
    if (!whole) return 0;
    memcpy(whole, head.c_str(), head.length());
    memcpy(whole + head.length(), data, size);
    memcpy(whole + head.length() + size, tail, strlen(tail));
    int status = ask(HTTP_METHOD_POST, String(UPLOAD) + "?uploadType=multipart&fields=id", "multipart/related; boundary=saroolink", whole, head.length() + size + strlen(tail), answer);
    free(whole);
    return status;
}

// The Link's copy goes up unless the newest in the folder is the same; the ones beyond KEPT are deleted.
// False: try again later.
static bool send_copy() {
    String now = saves_md5();
    std::vector<DriveFile> files;
    uint8_t *data;
    size_t size;
    busy = "listing";
    if (!token() || !find_folder() || !list(files)) return false;
    if (now.length() && saves_copy(data, size)) {
        MD5Builder md5;
        md5.begin();
        md5.add(data, size);
        md5.calculate();
        int status = 200;
        if (files.empty() || files[0].md5 != md5.toString()) {
            busy = "sending";
            status = create(data, size);
            logf(status == 200 ? "drive: copy sent (%u bytes)" : "drive: the copy did not go up (%u bytes, %d)", (unsigned)size, status);
        }
        free(data);
        if (status != 200 || !list(files)) return false;
    }
    sent = now;
    for (size_t i = KEPT; i < files.size(); i++) {
        String gone;
        ask(HTTP_METHOD_DELETE, String(API) + "/" + files[i].id, nullptr, nullptr, 0, gone);
    }
    return files.size() <= KEPT || list(files);
}

// One copy of the folder back onto the card.
static void bring_back(const String &id) {
    busy = "restoring";
    Body body = {};
    int status = token() ? call(HTTP_METHOD_GET, String(API) + "/" + drive_escaped(id) + "?alt=media", nullptr, nullptr, 0, body) : 0;
    if (status != 200) logf("drive: the copy did not come down (%d)", status);
    show(result, status == 200 ? saves_restore((const uint8_t *)body.data, body.length) : String("{\"ok\":false,\"why\":\"no-download\",\"n\":0,\"left\":0}"));
    free(body.data);
}

// ---------------------------------------------------------------- the task

static void run(void *) {
    for (;; delay(1000)) {
        busy = "";
        if (want_logout) {
            want_logout = false;
            forget("");
        }
        if (WiFi.status() != WL_CONNECTED) continue;
        if (want_login) login();
        if (state != ON) continue;
        xSemaphoreTake(lock, portMAX_DELAY);
        String id = restore_id;
        restore_id = "";
        xSemaphoreGive(lock);
        if (id.length()) bring_back(id);
        if (!want_sync && ((int32_t)(millis() - retry_at) < 0 || saves_md5() == sent)) continue;
        want_sync = false;
        retry_at = millis() + (send_copy() ? 0 : 300000);  // what did not go up is tried again in five minutes
    }
}

static void wake() {
    if (!task) xTaskCreate(run, "drive", 12288, nullptr, 1, &task);  // room for a TLS handshake
}

void drive_begin() {
    lock = xSemaphoreCreateMutex();
    Preferences prefs;
    prefs.begin("drive", true);
    refresh = prefs.getString("refresh", "");
    account = prefs.getString("account", "");
    if (!refresh.length()) return;
    state = ON;
    wake();
}

void drive_connect() {
    want_login = true;
    wake();
}

void drive_disconnect() {
    want_logout = true;
    wake();
}

void drive_sync() { want_sync = true; }

void drive_restore(const String &id) {
    show(result, "null");
    show(restore_id, id);
}

DriveView drive_view() {
    DriveView v;
    v.state = state;
    v.busy = busy;
    xSemaphoreTake(lock, portMAX_DELAY);
    v.code = state == CODE ? user_code : String();
    v.account = account, v.last = last, v.error = problem, v.folder = state == ON ? folder_shown : String();
    v.copies = 0;
    for (int i = versions.indexOf("\"id\""); i >= 0; i = versions.indexOf("\"id\"", i + 1)) v.copies++;
    xSemaphoreGive(lock);
    return v;
}

String drive_json() {
    static const char *const names[] = {"off", "asking", "code", "on", "error"};
    State now = state;
    xSemaphoreTake(lock, portMAX_DELAY);
    String text = String("{\"state\":\"") + names[now] + "\",\"code\":" + json(now == CODE ? user_code : String()) + ",\"url\":" + json(now == CODE ? verify_url : String()) +
                  ",\"expires\":" + (now == CODE ? max((int32_t)(code_until - millis()) / 1000, (int32_t)0) : 0) + ",\"account\":" + json(account) + ",\"folder\":" + json(FOLDER) +
                  ",\"busy\":" + json(busy) + ",\"last\":" + json(last) + ",\"error\":" + json(problem) + ",\"versions\":" + versions + ",\"result\":" + result + "}";
    xSemaphoreGive(lock);
    return text;
}
