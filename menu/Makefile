# The SAROO Link's menu: the SAROO's own Saturn menu (tpunix/SAROO, Firm_Saturn at SAROO_REV), fetched here and
# patched (patches/link-menu.patch), with src/ and ui/ built in. Nothing of the SAROO's code is kept in this repo.
# Needs git and docker (menu/Dockerfile: gcc 13.2 for the SH-2, no C library).
#   make                build/ssfirm.bin, for /SAROO/ssfirm.bin on the card
#   make preview        build/preview/<lang>/*.png: the screens, drawn on this computer by the same code
#   make texts          the texts in the other languages, from tr/*.json
#   SAROO_GIT=~/Github/SAROO make    fetch from a local clone instead of GitHub
SAROO_REV = c31bf6192eff59533d7268dfdf6c791f11a1f7c9
SAROO_GIT ?= https://github.com/tpunix/SAROO
SRC = build/Firm_Saturn
RUN = docker run --rm -v $(CURDIR):/w -w /w/$(SRC) saroo-menu-gcc
OURS = src/link_menu.c src/link_mail.h src/mem.c src/stdio.h ui/ui.c ui/ui.h ui/screens.c ui/art.h
# The stock objects (the SAROO's Makefile's OBJ) and ours.
OBJ = obj/crt0.o obj/main.o obj/sysid.o obj/conio.o obj/sci_shell.o obj/ubr_debug.o obj/cdblock.o obj/game_load.o \
      obj/game_patch.o obj/game_save.o obj/language.o obj/crc32.o obj/string.o obj/printk.o obj/tiny_xm.o obj/version.o \
      obj/mem.o obj/link_menu.o obj/ui.o obj/screens.o

all: build/ssfirm.bin

image:
	docker build -q -t saroo-menu-gcc . >/dev/null

$(SRC)/.patched: patches/link-menu.patch
	rm -rf build/saroo $(SRC)
	git clone -q --no-checkout $(SAROO_GIT) build/saroo
	git -C build/saroo checkout -q $(SAROO_REV) -- Firm_Saturn
	mv build/saroo/Firm_Saturn $(SRC) && rm -rf build/saroo
	cd $(SRC) && patch -p1 -s < ../../patches/link-menu.patch
	touch $@

# ss-agent's blobs as C arrays (as fw-link takes them): the agent's code and control block, control's code.
build/agent_blob.h: ../ss-agent/build/agent.bin
	head -c 1376 $< | xxd -i -n agent_blob | sed 's/^unsigned/static const unsigned/' > $@
build/control_blob.h: ../ss-agent/build/control.bin
	head -c 256 $< | xxd -i -n control_blob | sed 's/^unsigned/static const unsigned/' > $@
../ss-agent/build/%.bin:
	$(MAKE) -C ../ss-agent build/$*.bin

build/ssfirm.bin: $(SRC)/.patched $(OURS) build/agent_blob.h build/control_blob.h | image
	cp $(OURS) build/agent_blob.h build/control_blob.h $(SRC)/
	# the stock FLAGS plus ours; mem.c (memcpy and memset, which newlib gave the stock build) on its own, so gcc
	# does not turn its loops back into calls to itself
	$(RUN) sh -c 'mkdir -p obj && sh-elf-gcc -c mem.c -o obj/mem.o -Wall -m2 -Os -ffreestanding -fno-builtin && \
		make -s FLAGS="-Wall -m2 -Os -fomit-frame-pointer -std=c99 -DLINK_MENU -I." \
		LDFLAGS="-nostartfiles -nostdlib -T ldscript" OBJ="$(OBJ)"'
	python3 check.py $(SRC)/ssfirm.elf $(SRC)/ssfirm.bin
	cp $(SRC)/ssfirm.bin $@

# The Link's texts in the SAROO's other languages (tr/*.json): ../firmware/src/menu_tr.h, which the Link sends to the
# menu, and build/tr/ for the preview. After a text of the menu changes. Checks that each fits the screen, which
# needs the SAROO's fonts: after make.
texts:
	python3 tr/build.py

# make preview LANGS="2 5": the screens in those languages (the SAROO's lang_id), each in build/preview/<id>/
LANGS ?= 2
preview: ui/preview.c ui/ui.c ui/screens.c ui/ui.h ui/art.h
	mkdir -p build/preview
	cc -O2 -Wall -o build/preview/run ui/preview.c ui/ui.c ui/screens.c -lz
	for l in $(LANGS); do mkdir -p build/preview/$$l && build/preview/run build/preview/$$l $$l || exit 1; done

clean:
	rm -rf build

.PHONY: all image texts preview clean
