# sh-elf-gcc (C only, libgcc, no libc) for the SAROO's menu: the menu brings its own string.c and printk.
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends binutils-sh-elf build-essential wget ca-certificates \
      libgmp-dev libmpfr-dev libmpc-dev xz-utils make python3 && rm -rf /var/lib/apt/lists/*
RUN wget -q https://ftp.gnu.org/gnu/gcc/gcc-13.2.0/gcc-13.2.0.tar.xz && tar xf gcc-13.2.0.tar.xz && mkdir b && cd b && \
    ../gcc-13.2.0/configure --target=sh-elf --prefix=/usr --enable-languages=c --without-headers --with-newlib \
      --disable-nls --disable-libssp --disable-shared --disable-threads --with-multilib-list=m2 && \
    make -j"$(nproc)" all-gcc all-target-libgcc && make install-gcc install-target-libgcc && cd / && rm -rf b gcc-13.2.0*
