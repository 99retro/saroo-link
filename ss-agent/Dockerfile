# SH-2 assembler/linker + a user-mode SH emulator to run the agent's self-test.
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends binutils-sh-elf qemu-user make && rm -rf /var/lib/apt/lists/*
