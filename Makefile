# Standalone build for the Genmitsu 3030-PROVer Ultra (RYC-GC4D3-V7.1, GD32F103RCT6) grblHAL port.
# Toolchain: xPack arm-none-eabi-gcc (../tools/arm-gcc, or any arm-none-eabi-gcc on PATH).
#
#   make            -> build/firmware.elf, build/firmware.bin (linked at 0x08006800, behind the vendor bootloader)
#   make flash      -> program build/firmware.bin at 0x08006800 over SWD (Pi Debug Probe); bootloader untouched
#   make clean
#
# firmware.bin is also the file the vendor bootloader takes from the offline Controller's SD card.

TOOLCHAIN ?= $(abspath ../tools/arm-gcc/bin)/arm-none-eabi-
ifeq ($(wildcard $(TOOLCHAIN)gcc),)
TOOLCHAIN := arm-none-eabi-
endif
CC      := $(TOOLCHAIN)gcc
OBJCOPY := $(TOOLCHAIN)objcopy
SIZE    := $(TOOLCHAIN)size

BUILD   ?= build
APP_OFFSET ?= 0x6800

BOARD_DEFS ?= -DBOARD_GENMITSU_3030_ULTRA= -DUSB_SERIAL_CDC=0 -DN_AXIS=3 -DSPINDLE0_ENABLE=0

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
	@python3 -I ../tools/check_app_image.py $@ $(APP_OFFSET)

OPENOCD ?= ../tools/openocd/bin/openocd
PROBE_SERIAL ?=
flash: $(BUILD)/firmware.bin
	../tools/probe_free.sh
	$(OPENOCD) -f interface/cmsis-dap.cfg $(if $(PROBE_SERIAL),-c "adapter serial $(PROBE_SERIAL)") \
	  -c "transport select swd" -c "adapter speed 2000" -c "set CPUTAPID 0" -c "set FLASH_SIZE 0x40000" \
	  -f target/stm32f1x.cfg -c "init" -c "reset halt" \
	  -c "flash write_image erase $(BUILD)/firmware.bin $(shell printf '0x%x' $$((0x08000000 + $(APP_OFFSET))))" \
	  -c "verify_image $(BUILD)/firmware.bin $(shell printf '0x%x' $$((0x08000000 + $(APP_OFFSET))))" \
	  -c "reset run" -c "shutdown"

# Put the shipped stock app (V3.9, read from this board) back. Bootloader untouched either way.
STOCK_APP ?= ../readout/stock-ultra-v3.9-app_firmware.bin
restore-stock:
	$(MAKE) flash-image IMAGE=$(STOCK_APP)

flash-image:
	../tools/probe_free.sh
	$(OPENOCD) -f interface/cmsis-dap.cfg $(if $(PROBE_SERIAL),-c "adapter serial $(PROBE_SERIAL)") \
	  -c "transport select swd" -c "adapter speed 2000" -c "set CPUTAPID 0" -c "set FLASH_SIZE 0x40000" \
	  -f target/stm32f1x.cfg -c "init" -c "reset halt" \
	  -c "flash write_image erase $(IMAGE) 0x08006800" -c "verify_image $(IMAGE) 0x08006800" \
	  -c "reset run" -c "shutdown"

clean:
	rm -rf $(BUILD)

$(OBJS): Makefile boards/genmitsu_3030_ultra_defaults.h

-include $(OBJS:.o=.d)
.PHONY: all flash flash-image restore-stock clean
