// Copies of the saves in the owner's Google Drive. See drive.cpp.
#pragma once
#include <Arduino.h>

void drive_begin();
void drive_connect();                    // ask Google for a code; the owner types it at the address given
void drive_disconnect();                 // forget the account (the files stay in the Drive)
void drive_sync();                       // look now: send the Link's copy if the Drive lacks it, list what is there
void drive_restore(const String &id);    // one of the listed copies back onto the card (saves_restore)
// {"state":"off|asking|code|on|error","code","url","expires","account","folder","busy","last","error",
//  "versions":[{"id","time","size"}],"result":null or what saves_restore answered}
// code, url and expires (seconds left) while the owner has to type the code; busy: "", "sending", "listing" or
// "restoring"; last: when the newest copy went up, as Google tells it (UTC).
String drive_json();
// The same for the TV's menu (menu_link.cpp): state as drive_json's names, in their order (link_mail.h DRIVE_*).
struct DriveView {
    int state, copies;
    String code, account, last, busy, error, folder;  // folder: its id in the Drive, once linked and found
};
DriveView drive_view();
