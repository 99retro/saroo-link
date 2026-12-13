TC   ?= $(HOME)/toolchains/arm-gnu-toolchain-14.3.rel1-darwin-arm64-arm-none-eabi/bin/arm-none-eabi-
TP   := ../third_party
TUSB := $(TP)/tinyusb/src
COM  := ../fw-usbtest/src

SRC := src/link.c $(COM)/monitor.c $(COM)/usb_descriptors.c \
       $(TUSB)/tusb.c $(TUSB)/common/tusb_fifo.c \
       $(TUSB)/device/usbd.c \
       $(TUSB)/class/cdc/cdc_device.c \
       $(TUSB)/portable/synopsys/dwc2/dcd_dwc2.c $(TUSB)/portable/synopsys/dwc2/dwc2_common.c

CFLAGS := -mcpu=cortex-m7 -mthumb -mfloat-abi=soft -Os -g -std=gnu11 -Wall -Wno-array-bounds \
          -ffunction-sections -fdata-sections -fno-common \
          -DSTM32H750xx -Ibuild -I$(COM) -I$(TUSB) \
          -I$(TP)/CMSIS_6/CMSIS/Core/Include -I$(TP)/cmsis_device_h7/Include
LDFLAGS := -T link.ld -nostartfiles -Wl,--gc-sections -Wl,--print-memory-usage \
           --specs=nano.specs --specs=nosys.specs

all: build/mculink.bin build/hook.bin

build/hook.bin: hook.S
	@mkdir -p build
	$(TC)as -o build/hook.o $<
	$(TC)objcopy -O binary build/hook.o $@

build/mculink.bin: build/mculink.elf
	$(TC)objcopy -O binary $< $@
	@ls -l $@ | awk '{print "mculink.bin:", $$5, "bytes"}'

# The Saturn-side agent (ss-agent: `make -C ../ss-agent`, needs docker), code + control block, as a C array.
build/agent_blob.h: ../ss-agent/build/agent.bin
	@mkdir -p build
	head -c 1088 $< | xxd -i -n agent_blob > $@

# control.S's code (up to its buttons word at 0x100).
build/control_blob.h: ../ss-agent/build/control.bin
	@mkdir -p build
	head -c 256 $< | xxd -i -n control_blob > $@

build/mculink.elf: $(SRC) $(COM)/tusb_config.h $(COM)/monitor.h link.ld build/agent_blob.h build/control_blob.h
	@mkdir -p build
	$(TC)gcc $(CFLAGS) $(SRC) $(LDFLAGS) -o $@

clean:
	rm -rf build
.PHONY: all clean
