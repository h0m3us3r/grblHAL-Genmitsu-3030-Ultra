/*
  genmitsu_3030_ultra.c - board specific init for the Genmitsu 3030-PROVer Ultra (RYC-GC4D3-V7.1, GD32F103RCT6)

  Part of grblHAL

  grblHAL is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  grblHAL is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with grblHAL. If not, see <http://www.gnu.org/licenses/>.

  Adds $BL: hand the MCU to the GD32 ROM serial bootloader on USART1 (the CH340 USB port) so the board can be
  reflashed over USB with stm32flash, without SWD, BOOT0 or the offline Controller's SD card:

      stm32flash -b 115200 -S 0x08006800 -w firmware.bin -v -g 0x08006800 /dev/ttyUSBx

  The vendor SD bootloader at 0x08000000-0x080067FF is never touched; if a USB flash goes wrong, the SD path
  (firmware.bin on the Controller's card) still recovers the board.
*/

#include "driver.h"

#if defined(BOARD_GENMITSU_3030_ULTRA)

#include "grbl/hal.h"
#include "grbl/core_handlers.h"

// GD32F103 (and STM32F103) system memory: ROM bootloader vector table. Read from the chip:
// SP 0x200013FC, reset 0x1FFFF015.
#define ROM_BOOTLOADER_BASE 0x1FFFF000UL

static void enter_rom_bootloader (void *data)
{
    const uint32_t sp = *(volatile uint32_t *)ROM_BOOTLOADER_BASE;
    const uint32_t entry = *(volatile uint32_t *)(ROM_BOOTLOADER_BASE + 4);

    __disable_irq();

    for(uint_fast8_t i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); i++) {
        NVIC->ICER[i] = 0xFFFFFFFF;     // disable all IRQs
        NVIC->ICPR[i] = 0xFFFFFFFF;     // and clear pending ones
    }

    // Recreate (nearly) the reset state the ROM expects. Measured on the chip: after a plain RCC de-init the ROM's
    // USART autobaud locked onto ~2.8 kBd instead of 115200 (BRR 0x21B5) with FLASH_ACR still at 2 wait states.
    // Reset every peripheral except GPIOC: PC9 keeps the stepper drivers enabled (holding) during the update.
    EXTI->IMR = 0;
    EXTI->PR = 0xFFFFFFFF;
    RCC->APB1RSTR = 0xFFFFFFFF; RCC->APB1RSTR = 0;
    RCC->APB2RSTR = ~RCC_APB2RSTR_IOPCRST; RCC->APB2RSTR = 0;

    HAL_RCC_DeInit();                   // HSI 8 MHz, PLL off, prescalers reset
    RCC->APB1ENR = 0;                   // peripheral clocks to reset values, keep GPIOC clocked
    RCC->APB2ENR = RCC_APB2ENR_IOPCEN;
    RCC->AHBENR  = 0x14;                // reset value (SRAM + FLITF)
    FLASH->ACR   = 0x30;                // reset value: prefetch on, 0 wait states

    // SysTick LAST: HAL_RCC_DeInit() re-arms it for the HAL tick. The ROM's autobaud (0x1FFFF3BC..) loads LOAD=0x80000,
    // enables SysTick between two edges of the 0x7F sync and takes BRR = (0x80000 - VAL) / 7 - it never clears VAL,
    // so a running/leftover VAL makes it lock onto a nonsense baud rate (seen: BRR 0x21B5 = ~2.8 kBd).
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL  = 0;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;

    SCB->VTOR = ROM_BOOTLOADER_BASE;
    __DSB();
    __ISB();

    __set_MSP(sp);
    __enable_irq();                     // NVIC is fully disabled; restore PRIMASK to its reset value
    ((void (*)(void))entry)();

    while(true);
}

static status_code_t cmd_bootloader (sys_state_t state, char *args)
{
    // Safety gate: only with the E-stop tripped (input asserted right now), so the machine cannot be in motion
    // and a sender cannot drop it into the bootloader by accident.
    if(!hal.control.get_state().e_stop) {
        hal.stream.write("[MSG:$BL refused - press (trip) the E-stop first]" ASCII_EOL);
        return Status_InvalidStatement;
    }

    hal.stream.write("[MSG:Entering ROM bootloader in 1 s - reflash with stm32flash, power-cycle to abort]" ASCII_EOL);

    // Wait before handing over: the ROM autobauds on the FIRST edge it sees on RX, and the host reconfiguring or
    // reopening the CH340 (e.g. switching to 8E1 for the bootloader) glitches the line. Glitches during this window
    // land on grblHAL instead. The host must send the 0x7F sync only after >1 s.
    uint32_t ms = hal.get_elapsed_ticks();
    while(hal.get_elapsed_ticks() - ms < 1000);

    enter_rom_bootloader(NULL);

    return Status_OK; // never reached
}

#if GENMITSU_DISPLAY_ENABLE
void genmitsu_display_init (void);
#endif

#ifndef GENMITSU_FW_VERSION
#define GENMITSU_FW_VERSION "dev"
#endif

static on_report_options_ptr on_report_options;

// $I shows which Genmitsu board-support build is installed: [PLUGIN:Genmitsu 3030 Ultra <version>]
static void onReportOptions (bool newopt)
{
    on_report_options(newopt);

    if(!newopt)
        hal.stream.write("[PLUGIN:Genmitsu 3030 Ultra " GENMITSU_FW_VERSION "]" ASCII_EOL);
}

void board_init (void)
{
#if GENMITSU_DISPLAY_ENABLE
    genmitsu_display_init();
#endif

    static const sys_command_t bl_command_list[] = {
        { "BL", cmd_bootloader, { .noargs = On, .allow_blocking = On }, { .str = "with E-stop tripped: enter the ROM serial bootloader (reflash over USB)" } }
    };

    static sys_commands_t bl_commands = {
        .n_commands = sizeof(bl_command_list) / sizeof(sys_command_t),
        .commands = bl_command_list
    };

    system_register_commands(&bl_commands);

    on_report_options = grbl.on_report_options;
    grbl.on_report_options = onReportOptions;
}

#endif // BOARD_GENMITSU_3030_ULTRA
