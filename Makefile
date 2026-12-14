# Standalone build for the Genmitsu 3030-PROVer Ultra (RYC-GC4D3-V7.1, GD32F103RCT6) grblHAL port.
# Needs arm-none-eabi-gcc (tested: xPack 15.2.1-1.1) on PATH, or TOOLCHAIN=/path/to/bin/arm-none-eabi-
#
#   make                -> build/firmware.bin (linked at 0x08006800, behind the vendor bootloader)
#   make release        -> dist/firmware.bin + dist/SHA256SUMS (the file for SD-card or USB flashing)
#   make flash          -> program build/firmware.bin at 0x08006800 over SWD with OpenOCD (CMSIS-DAP probe)
#   make flash-image IMAGE=file.bin  -> same for any app image (e.g. a vendor firmware.bin)
#   make clean
#
# Options: GENMITSU_DISPLAY_ENABLE=0 (no Controller screen), N_AXIS=4 (A axis on the external driver header, untested)

TOOLCHAIN ?= arm-none-eabi-
CC      := $(TOOLCHAIN)gcc
OBJCOPY := $(TOOLCHAIN)objcopy
SIZE    := $(TOOLCHAIN)size

BUILD   ?= build
APP_OFFSET ?= 0x6800

N_AXIS ?= 3
GENMITSU_DISPLAY_ENABLE ?= 1
VERSION ?= $(shell git describe --tags --match 'genmitsu-v*' --always --dirty 2>/dev/null || echo unknown)

BOARD_DEFS ?= -DBOARD_GENMITSU_3030_ULTRA= -DUSB_SERIAL_CDC=0 -DN_AXIS=$(N_AXIS) -DSPINDLE0_ENABLE=0 \
              -DGENMITSU_DISPLAY_ENABLE=$(GENMITSU_DISPLAY_ENABLE) -DGENMITSU_FW_VERSION=\"$(VERSION)\"

DEFS := -DSTM32F103xE -DUSE_HAL_DRIVER -DOVERRIDE_MY_MACHINE \
        -DVECT_TAB_OFFSET=$(APP_OFFSET) -DRX_BUFFER_SIZE=512 -DNVS_SIZE=1536 \
        $(BOARD_DEFS) $(EXTRA_DEFS) -include boards/genmitsu_3030_ultra_defaults.h

SRC_DIRS := Src boards grbl keypad motors odometer plugins spindle eeprom
INC_DIRS := . Inc boards grbl \
            Drivers/STM32F1xx_HAL_Driver/Inc Drivers/STM32F1xx_HAL_Driver/Inc/Legacy \
            Drivers/CMSIS/Device/ST/STM32F1xx/Include Drivers/CMSIS/Include \
            FatFs Middlewares/ST/STM32_USB_Device_Library/Core/Inc \
            Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc USB_DEVICE/App USB_DEVICE/Target

C_SRCS := $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.c)) \
          $(filter-out %_template.c,$(wildcard Drivers/STM32F1xx_HAL_Driver/Src/*.c))
ASM_SRCS := StartupRC/startup_stm32f103rctx.s
LDSCRIPT := STM32F103RCTX_FLASH.ld

CPU    := -mcpu=cortex-m3 -mthumb -mfloat-abi=soft
CFLAGS := $(CPU) -std=gnu11 -Os -g3 -Wall -Wno-unused-function -ffunction-sections -fdata-sections \
          -fno-strict-aliasing $(DEFS) $(addprefix -I,$(INC_DIRS)) -MMD -MP
LDFLAGS := $(CPU) -T$(LDSCRIPT) -Wl,--defsym=LD_VECT_TAB_OFFSET=$(APP_OFFSET) -Wl,--gc-sections \
           -Wl,-Map=$(BUILD)/firmware.map -Wl,--print-memory-usage --specs=nano.specs --specs=nosys.specs \
           -Wl,--start-group -lc -lm -Wl,--end-group

OBJS := $(addprefix $(BUILD)/,$(C_SRCS:.c=.o) $(ASM_SRCS:.s=.o))

all: $(BUILD)/firmware.bin

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.s
	@mkdir -p $(dir $@)
	@$(CC) $(CPU) -x assembler-with-cpp -c $< -o $@

$(BUILD)/firmware.elf: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(BUILD)/firmware.bin: $(BUILD)/firmware.elf
	$(OBJCOPY) -O binary $< $@
	@python3 -I scripts/check_app_image.py $@ $(APP_OFFSET)

release: $(BUILD)/firmware.bin
	@mkdir -p dist
	cp $(BUILD)/firmware.bin dist/firmware.bin
	cd dist && sha256sum firmware.bin > SHA256SUMS
	@echo "dist/firmware.bin ($(VERSION)) ready - copy it to the Controller SD card root as firmware.bin"

OPENOCD ?= openocd
PROBE_SERIAL ?=
PRE_FLASH ?= true
flash: $(BUILD)/firmware.bin
	$(PRE_FLASH)
	$(OPENOCD) -f interface/cmsis-dap.cfg $(if $(PROBE_SERIAL),-c "adapter serial $(PROBE_SERIAL)") \
	  -c "transport select swd" -c "adapter speed 2000" -c "set CPUTAPID 0" -c "set FLASH_SIZE 0x40000" \
	  -f target/stm32f1x.cfg -c "init" -c "reset halt" \
	  -c "flash write_image erase $(BUILD)/firmware.bin $(shell printf '0x%x' $$((0x08000000 + $(APP_OFFSET))))" \
	  -c "verify_image $(BUILD)/firmware.bin $(shell printf '0x%x' $$((0x08000000 + $(APP_OFFSET))))" \
	  -c "reset run" -c "shutdown"

flash-image:
	$(PRE_FLASH)
	$(OPENOCD) -f interface/cmsis-dap.cfg $(if $(PROBE_SERIAL),-c "adapter serial $(PROBE_SERIAL)") \
	  -c "transport select swd" -c "adapter speed 2000" -c "set CPUTAPID 0" -c "set FLASH_SIZE 0x40000" \
	  -f target/stm32f1x.cfg -c "init" -c "reset halt" \
	  -c "flash write_image erase $(IMAGE) 0x08006800" -c "verify_image $(IMAGE) 0x08006800" \
	  -c "reset run" -c "shutdown"

clean:
	rm -rf $(BUILD) dist

$(OBJS): Makefile boards/genmitsu_3030_ultra_defaults.h

# Rebuild the file that embeds the version whenever VERSION changes (it is only a -D flag otherwise).
$(BUILD)/version.stamp: FORCE
	@mkdir -p $(BUILD)
	@echo '$(VERSION)' | cmp -s - $@ || echo '$(VERSION)' > $@
$(BUILD)/boards/genmitsu_3030_ultra.o: $(BUILD)/version.stamp
FORCE:

-include $(OBJS:.o=.d)
.PHONY: all release flash flash-image clean FORCE
