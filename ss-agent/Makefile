# Needs only docker: `make` builds the tools image, assembles the agent and runs its self-test.
RUN = docker run --rm -v $(CURDIR):/w -w /w saroo-sh2

all: build/agent.bin test build/popup.bin test-popup

image:
	docker build -q -t saroo-sh2 . >/dev/null

build/agent.bin: agent.S agent.ld | image
	mkdir -p build
	$(RUN) sh -c 'sh-elf-as --big --isa=sh2 -o build/agent.o agent.S && sh-elf-ld -EB -T agent.ld -o build/agent.elf build/agent.o && sh-elf-objcopy -O binary build/agent.elf build/agent.bin && sh-elf-nm build/agent.elf | sort > build/agent.sym'
	@wc -c build/agent.bin

test: build/agent.bin agent.S test.S test.ld
	$(RUN) sh -c 'cd build && sh-elf-as --big --isa=sh2 --defsym THROUGH=0 -o agent_t.o ../agent.S && sh-elf-as --big --isa=sh2 -o test.o ../test.S && sh-elf-ld -EB -z max-page-size=4096 --no-warn-rwx-segments -T ../test.ld -o test.elf test.o && qemu-sh4eb test.elf; r=$$?; [ $$r = 0 ] && echo "agent self-test: pass" || { echo "agent self-test: FAILED at check $$r"; exit 1; }'

# The pop-up painter (popup.S): its own blob, written by the Link beside the agent.
build/popup.bin: popup.S agent.ld | image
	mkdir -p build
	$(RUN) sh -c 'sh-elf-as --big --isa=sh2 -o build/popup.o popup.S && sh-elf-ld -EB -Ttext=0x02f10000 -o build/popup.elf build/popup.o && sh-elf-objcopy -O binary -j .text build/popup.elf build/popup.bin'
	@wc -c build/popup.bin

test-popup: build/popup.bin popup_test.S popup_test.ld
	$(RUN) sh -c 'cd build && sh-elf-as --big --isa=sh2 --defsym THROUGH=0 -o popup_t.o ../popup.S && sh-elf-as --big --isa=sh2 -o popup_test.o ../popup_test.S && sh-elf-ld -EB -z max-page-size=4096 --no-warn-rwx-segments -T ../popup_test.ld -o popup_test.elf popup_test.o && qemu-sh4eb popup_test.elf; r=$$?; [ $$r = 0 ] && echo "pop-up self-test: pass" || { echo "pop-up self-test: FAILED at check $$r"; exit 1; }'
