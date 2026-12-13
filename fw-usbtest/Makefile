TC   ?= $(HOME)/toolchains/arm-gnu-toolchain-14.3.rel1-darwin-arm64-arm-none-eabi/bin/arm-none-eabi-
TP   := ../third_party
TUSB := $(TP)/tinyusb/src

SRC := src/startup.c src/main.c src/monitor.c src/usb_descriptors.c \
       $(TUSB)/tusb.c $(TUSB)/common/tusb_fifo.c \
       $(TUSB)/device/usbd.c \
       $(TUSB)/class/cdc/cdc_device.c \
       $(TUSB)/portable/synopsys/dwc2/dcd_dwc2.c $(TUSB)/portable/synopsys/dwc2/dwc2_common.c

CFLAGS := -mcpu=cortex-m7 -mthumb -mfloat-abi=soft -Os -g -std=gnu11 -Wall \
          -ffunction-sections -fdata-sections -fno-common \
          -DSTM32H750xx -Isrc -I$(TUSB) \
          -I$(TP)/CMSIS_6/CMSIS/Core/Include -I$(TP)/cmsis_device_h7/Include
LDFLAGS := -T link.ld -nostartfiles -Wl,--gc-sections -Wl,--print-memory-usage \
           --specs=nano.specs --specs=nosys.specs

build/mcuapp.bin: build/mcuapp.elf
	$(TC)objcopy -O binary $< $@
	@ls -l $@ | awk '{print "mcuapp.bin:", $$5, "bytes (limite 65536)"}'
	@test $$(stat -f%z $@) -le 65536

build/mcuapp.elf: $(SRC) src/tusb_config.h src/monitor.h link.ld
	@mkdir -p build
	$(TC)gcc $(CFLAGS) $(SRC) $(LDFLAGS) -o $@

clean:
	rm -rf build
.PHONY: clean
