// menu/ui's one use of stdio, from the SAROO's own printk.c (the Saturn's build has no C library).
#pragma once
int snprintf(char *buf, int size, char *fmt, ...);
