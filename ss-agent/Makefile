# Needs only docker: `make` builds the tools image, assembles the agent and runs its self-test.
RUN = docker run --rm -v $(CURDIR):/w -w /w saroo-sh2

all: build/agent.bin test

image:
	docker build -q -t saroo-sh2 . >/dev/null

build/agent.bin: agent.S agent.ld | image
	mkdir -p build
	$(RUN) sh -c 'sh-elf-as --big --isa=sh2 -o build/agent.o agent.S && sh-elf-ld -EB -T agent.ld -o build/agent.elf build/agent.o && sh-elf-objcopy -O binary build/agent.elf build/agent.bin && sh-elf-nm build/agent.elf | sort > build/agent.sym'
	@wc -c build/agent.bin

test: build/agent.bin agent.S test.S test.ld
	$(RUN) sh -c 'cd build && sh-elf-as --big --isa=sh2 --defsym THROUGH=0 -o agent_t.o ../agent.S && sh-elf-as --big --isa=sh2 -o test.o ../test.S && sh-elf-ld -EB -z max-page-size=4096 --no-warn-rwx-segments -T ../test.ld -o test.elf test.o && qemu-sh4eb test.elf; r=$$?; [ $$r = 0 ] && echo "agent self-test: pass" || { echo "agent self-test: FAILED at check $$r"; exit 1; }'
