/*
  genmitsu_3030_ultra_map.h - board map for the SainSmart Genmitsu 3030-PROVer Ultra / 3030-PROVer MAX V2
  controller "RYC-GC4D3-V7.1" (GigaDevice GD32F103RCT6, 8 MHz HSE, CH340G on USART1).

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

  Pin provenance: SainSmart's GPL source release "GRBL32 V3.7" (Inc/main.h), cross-checked against the
  live GPIO/AFIO/EXTI/TIM register state of the shipped "ARM32 V3.9.20250926" firmware read over SWD.

  The board keeps its vendor SD-card bootloader at 0x08000000-0x080067FF: build with
  VECT_TAB_OFFSET=0x6800 / LD_VECT_TAB_OFFSET=0x6800 so firmware.bin can be flashed from the
  offline Controller's SD card (or over SWD at 0x08006800) without touching the bootloader.

  Step/dir/enable go through EL817/6N137 optocouplers and per-axis NE555 one-shots that set the
  pulse width in hardware, so only the step edge matters to the drivers.
*/

#if N_ABC_MOTORS > 1 || N_AUTO_SQUARED
#error "Axis configuration is not supported!"
#endif

#if TRINAMIC_ENABLE || EEPROM_ENABLE || KEYPAD_ENABLE == 1
#error "Plugin not supported by this board!"
#endif

#if N_AXIS == 4
#define BOARD_NAME "Genmitsu 3030-PROVer Ultra 4-axis"
#else
#define BOARD_NAME "Genmitsu 3030-PROVer Ultra"
#endif

#define HAS_BOARD_INIT              // boards/genmitsu_3030_ultra.c: $BL -> ROM bootloader (USB reflash)
#ifndef GENMITSU_DISPLAY_ENABLE
#define GENMITSU_DISPLAY_ENABLE 1   // status screen on the offline Controller's TFT (display only)
#endif

#define SERIAL_PORT             1   // USART1 PA9/PA10 -> CH340G USB-serial

// Step pulse outputs (X/Y/Z on-board drivers, A on the external "EN STP DIR" header).
#define STEP_PORT               GPIOA
#define X_STEP_PIN              3
#define Y_STEP_PIN              5
#define Z_STEP_PIN              7
#define STEP_OUTMODE            GPIO_MAP

// Direction outputs.
#define DIRECTION_PORT          GPIOA
#define X_DIRECTION_PIN         2
#define Y_DIRECTION_PIN         4
#define Z_DIRECTION_PIN         6
#define DIRECTION_OUTMODE       GPIO_MAP

// Shared stepper enable for all drivers (stock firmware drives it low while running).
#define STEPPERS_ENABLE_PORT    GPIOC
#define STEPPERS_ENABLE_PIN     9

// Homing / hard limit inputs (stock fw: pull-up, polled, $5 inverted).
#define LIMIT_PORT              GPIOB
#define X_LIMIT_PIN             6
#define Y_LIMIT_PIN             7
#define Z_LIMIT_PIN             8
#define LIMIT_INMODE            GPIO_SHIFT6

// A axis -> external driver header (EN/STP/DIR/COM/GND/24V).
#if N_ABC_MOTORS > 0
#define M3_AVAILABLE
#define M3_STEP_PORT            STEP_PORT
#define M3_STEP_PIN             11
#define M3_DIRECTION_PORT       DIRECTION_PORT
#define M3_DIRECTION_PIN        12
#endif

// The router spindle is switched manually (switch on the spindle) - the board has no spindle control.
// The "12V GND PWM" header (PA8, TIM1_CH1) is the laser-module port; build with SPINDLE0_ENABLE=0
// (no driver spindle) for router use. Laser support would need an optional-enable PWM spindle.
#define AUXOUTPUT0_PORT         GPIOC // "AIR" output -> coolant flood (M8)
#define AUXOUTPUT0_PIN          2

#if DRIVER_SPINDLE_ENABLE
#error "This board has no spindle control: build with SPINDLE0_ENABLE=0"
#endif

#if COOLANT_ENABLE & COOLANT_FLOOD
#define COOLANT_FLOOD_PORT      AUXOUTPUT0_PORT
#define COOLANT_FLOOD_PIN       AUXOUTPUT0_PIN
#endif

#define AUXINPUT0_PORT          GPIOD // Probe (stock fw: pull-up, $6 inverted)
#define AUXINPUT0_PIN           2
#define AUXINPUT1_PORT          GPIOC // E-stop (stock fw: pull-down, polled; low = stop)
#define AUXINPUT1_PIN           12

#if PROBE_ENABLE
#define PROBE_PORT              AUXINPUT0_PORT
#define PROBE_PIN               AUXINPUT0_PIN
#endif

#if CONTROL_ENABLE & CONTROL_HALT
#define RESET_PORT              AUXINPUT1_PORT
#define RESET_PIN               AUXINPUT1_PIN
#endif

// Not mapped (offline Controller / MPG accessory, unused for USB operation):
//   PA8 laser PWM header (see above); PC5 output of unknown purpose (stock fw sets it low).
//   SPI2 PB13/PB14/PB15 shared by the Controller LCD (CS PB12, DC PB9), SD (CS PB1) and W25Q64.
//   MPG handwheel A/B PA0/PA1, axis select PC13/PC14/PC15/PC3, scale PB3/PB5; Controller knob PC6/PC7;
//   Controller key PB0; beeper PB4; USART3 PB10/PB11.
