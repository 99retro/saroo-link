// USB bring-up + serial monitor shared by the standalone test app (main.c) and the link module (fw-link).
#ifndef MONITOR_H_
#define MONITOR_H_
#include <stddef.h>
#include <stdint.h>

void mon_usb_hw_init(void);      // clocks, PHY supply, pins for OTG_FS; call before tusb_init()
void mon_puts(const char *s);    // CDC write; gives up if the host stops reading
void mon_write(const char *s, size_t n);
uint32_t mon_crc32(uint32_t crc, const uint8_t *p, uint32_t n);  // incremental, start with 0
void mon_poll(void);             // read the CDC port and run commands

// The app provides:
uint32_t mon_ms(void);           // free-running milliseconds
void mon_pump(void);             // keep USB moving while the monitor waits
int mon_cmd(char *line);         // optional (weak): app-specific commands, 1 = handled
void mon_info_more(void);        // optional (weak): extra "info" lines
#endif
