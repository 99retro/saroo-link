# Needs only docker: `make` builds the tools image, assembles the agent and runs its self-test.
RUN = docker run --rm -v $(CURDIR):/w -w /w saroo-sh2

all: build/agent.bin test build/popup.bin test-popup build/control.bin test-control

image:
	docker build -q -t saroo-sh2 . >/dev/null

build/agent.bin: agent.S agent.ld | image
	mkdir -p build
	$(RUN) sh -c 'sh-elf-as --big --isa=sh2 -o build/agent.o agent.S && sh-elf-ld -EB -T agent.ld -o build/agent.elf build/agent.o && sh-elf-objcopy -O binary build/agent.elf build/agent.bin && sh-elf-nm build/agent.elf | sort > build/agent.sym'
	@wc -c build/agent.bin

test: build/agent.bin agent.S test.S test.ld
	$(RUN) sh -c 'cd build && sh-elf-as --big --isa=sh2 --defsym THROUGH=0 --defsym FAKE_SR=1 -o agent_t.o ../agent.S && sh-elf-as --big --isa=sh2 -o test.o ../test.S && sh-elf-ld -EB -z max-page-size=4096 --no-warn-rwx-segments -T ../test.ld -o test.elf test.o && timeout 20 qemu-sh4eb test.elf; r=$$?; [ $$r = 0 ] && echo "agent self-test: pass" || { echo "agent self-test: FAILED at check $$r"; exit 1; }'

# The pop-up painter (popup.S): its own blob, written by the Link beside the agent.
build/popup.bin: popup.S agent.ld | image
	mkdir -p build
	$(RUN) sh -c 'sh-elf-as --big --isa=sh2 -o build/popup.o popup.S && sh-elf-ld -EB -Ttext=0x02f10000 -o build/popup.elf build/popup.o && sh-elf-objcopy -O binary -j .text build/popup.elf build/popup.bin'
	@wc -c build/popup.bin

test-popup: build/popup.bin popup_test.S popup_test.ld
	$(RUN) sh -c 'cd build && sh-elf-as --big --isa=sh2 --defsym THROUGH=0 -o popup_t.o ../popup.S && sh-elf-as --big --isa=sh2 -o popup_test.o ../popup_test.S && sh-elf-ld -EB -z max-page-size=4096 --no-warn-rwx-segments -T ../popup_test.ld -o popup_test.elf popup_test.o && qemu-sh4eb popup_test.elf; r=$$?; [ $$r = 0 ] && echo "pop-up self-test: pass" || { echo "pop-up self-test: FAILED at check $$r"; exit 1; }'

# Remote reset and the menu's virtual controller (control.S), written by the Link at 0x02F20000.
build/control.bin: control.S | image
	mkdir -p build
	$(RUN) sh -c 'sh-elf-as --big --isa=sh2 -o build/control.o control.S && sh-elf-ld -EB -Ttext=0x02f20000 -o build/control.elf build/control.o && sh-elf-objcopy -O binary -j .text build/control.elf build/control.bin'
	@wc -c build/control.bin

test-control: build/control.bin control_test.S control_test.ld
	$(RUN) sh -c 'cd build && sh-elf-as --big --isa=sh2 --defsym THROUGH=0 -o control_t.o ../control.S && sh-elf-as --big --isa=sh2 -o control_test.o ../control_test.S && sh-elf-ld -EB -z max-page-size=4096 --no-warn-rwx-segments -T ../control_test.ld -o control_test.elf control_t.o control_test.o && qemu-sh4eb control_test.elf; r=$$?; [ $$r = 0 ] && echo "control self-test: pass" || { echo "control self-test: FAILED at check $$r"; exit 1; }'
