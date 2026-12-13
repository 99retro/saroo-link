#pragma once
#include "core.h"
#define LOG(...) ((void)0)
#define NETLINK_LOG(...) (getenv("NETLINK_LOG") ? fprintf(stderr, "emu: " __VA_ARGS__) : 0)
