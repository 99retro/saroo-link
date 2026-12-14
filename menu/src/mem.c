// memcpy and memset for the menu: the stock build took them from newlib, this toolchain has no libc.
// Longs when both ends are aligned (VRAM copies are), bytes otherwise. Built with -ffreestanding so the
// compiler does not turn these loops back into calls to themselves.
typedef unsigned int u32;

void *memcpy(void *to, const void *from, unsigned n)
{
	unsigned char *t = to;
	const unsigned char *f = from;
	if (!(((u32)t | (u32)f) & 3)) {
		for (; n >= 4; n -= 4, t += 4, f += 4) *(u32 *)t = *(const u32 *)f;
	}
	while (n--) *t++ = *f++;
	return to;
}

void *memset(void *s, int v, unsigned n)
{
	unsigned char *p = s;
	if (!((u32)p & 3)) {
		u32 w = (v & 0xff) * 0x01010101u;
		for (; n >= 4; n -= 4, p += 4) *(u32 *)p = w;
	}
	while (n--) *p++ = v;
	return s;
}
