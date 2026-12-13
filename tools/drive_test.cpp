// The text side of the Link's Google Drive (firmware/src/drive_text.h), run on a computer against answers as the
// relay and Google give them. The relay's were recorded from the real one (codes swapped for made-up ones); the
// file list is in the shape of Drive's files.list for the fields drive.cpp asks for. tools/saves_test.sh runs it.
//   c++ -std=c++17 -o tools/ra/build/drive_test tools/drive_test.cpp && tools/ra/build/drive_test
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

struct String : std::string {  // the little of Arduino's String drive_text.h uses
    using std::string::string;
    String(const std::string &s) : std::string(s) {}
    int indexOf(const String &p, int from = 0) const { return (int)find(p, from); }
    int indexOf(char c, int from = 0) const { return (int)find(c, from); }
    String substring(int from, int to) const { return String(substr(from, to - from)); }
    long toInt() const { return atol(c_str()); }
};
static String operator+(const String &a, const char *b) { return String((const std::string &)a + b); }

#include "../firmware/src/drive_text.h"

#define CHECK(x) \
    do { \
        if (!(x)) { \
            printf("FAILED line %d: %s\n", __LINE__, #x); \
            return 1; \
        } \
    } while (0)

int main() {
    // POST /drive/code, 200
    String code = "{\n  \"device_code\": \"AH-1Ng0aBcD_efGH-ijKL\",\n  \"user_code\": \"ABC-DEF-GHJ\",\n  \"expires_in\": 1800,\n  \"interval\": 5,\n  \"verification_url\": \"https://www.google.com/device\"\n}";
    CHECK(drive_value(code, "device_code") == "AH-1Ng0aBcD_efGH-ijKL" && drive_value(code, "user_code") == "ABC-DEF-GHJ");
    CHECK(drive_value(code, "expires_in").toInt() == 1800 && drive_value(code, "interval").toInt() == 5);
    CHECK(drive_value(code, "verification_url") == "https://www.google.com/device" && drive_value(code, "refresh_token") == "");
    // POST /drive/token while the owner has not typed the code yet (428), and with a code Google does not know (400)
    String pending = "{\n  \"error\": \"authorization_pending\",\n  \"error_description\": \"Precondition Required\"\n}";
    String bad = "{\n  \"error\": \"invalid_grant\",\n  \"error_description\": \"Bad Request\"\n}";
    CHECK(drive_value(pending, "error") == "authorization_pending" && drive_value(pending, "error_description") == "Precondition Required");
    CHECK(drive_value(bad, "error") == "invalid_grant" && drive_value(bad, "access_token") == "");
    // ... and once it is typed (Google's documented answer)
    String token = "{\"access_token\":\"ya29.a0-x\",\"expires_in\":3599,\"refresh_token\":\"1//0g-y\",\"scope\":\"https://www.googleapis.com/auth/drive.file\",\"token_type\":\"Bearer\"}";
    CHECK(drive_value(token, "access_token") == "ya29.a0-x" && drive_value(token, "refresh_token") == "1//0g-y" && drive_value(token, "expires_in").toInt() == 3599);
    // about?fields=user(emailAddress); a name with a quote in it
    CHECK(drive_value("{\n \"user\": {\n  \"emailAddress\": \"someone@example.com\"\n }\n}", "emailAddress") == "someone@example.com");
    CHECK(drive_value("{\"name\":\"a \\\"b\\\" c\"}", "name") == "a \"b\" c");

    // files.list, newest first; an empty folder; something that is no list at all
    String list = "{\n \"files\": [\n  {\n   \"id\": \"1AbC\",\n   \"md5Checksum\": \"0123456789abcdef0123456789abcdef\",\n   \"size\": \"393216\",\n   \"createdTime\": \"2026-12-13T06:41:02.123Z\"\n  },\n"
                  "  {\n   \"id\": \"1dEf\",\n   \"md5Checksum\": \"fedcba9876543210fedcba9876543210\",\n   \"size\": \"327680\",\n   \"createdTime\": \"2026-12-12T21:03:00.000Z\"\n  }\n ]\n}";
    std::vector<DriveFile> files = drive_files(list);
    CHECK(files.size() == 2 && files[0].id == "1AbC" && files[0].size == 393216 && files[0].time == "2026-12-13T06:41:02.123Z");
    CHECK(files[1].id == "1dEf" && files[1].md5 == "fedcba9876543210fedcba9876543210" && files[1].size == 327680);
    CHECK(drive_files("{\n \"files\": []\n}").empty() && drive_files("<html>502</html>").empty() && drive_files("").empty());
    CHECK(drive_files("{\"error\":{\"code\":401,\"message\":\"Invalid Credentials\"}}").empty());

    // The folder's query as it goes into the URL
    CHECK(drive_escaped("name='SAROO Link' and trashed=false") == "name%3D%27SAROO%20Link%27%20and%20trashed%3Dfalse");
    CHECK(drive_escaped("1//0g-y_z.~") == "1%2F%2F0g-y_z.~");
    puts("drive: ok");
    return 0;
}
