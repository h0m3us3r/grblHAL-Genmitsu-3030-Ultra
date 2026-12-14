/*
  genmitsu_3030_ultra_defaults.h - setting defaults for the Genmitsu 3030-PROVer Ultra (RYC-GC4D3-V7.1).
  Force-included by the Makefile (-include) so it takes precedence over grbl/config.h's #ifndef defaults.

  Part of grblHAL - GPLv3, see genmitsu_3030_ultra_map.h.

  Values: the stock Grbl settings page read from a shipped board (0x08032000, fw ARM32 V3.9.20250926),
  plus polarities measured on the bench with a logic analyzer.
*/
#pragma once

// Shared stepper enable PC9: LOW = drivers enabled (SainSmart st_wake_up/st_go_idle with their stored $4=0:
// ResetBits(PC9) enables, SetBits(PC9) disables). grblHAL drives pin = enable ^ $4, so the grblHAL default
// $4 = AXES_BITMASK is already correct - do NOT override it. (On the LA the shared enable-opto cathode net
// reads as the inverse of PC9: PC9 switches it through a buffer.)

// E-stop on PC12 (ESTOP_ENABLE -> control bit e_stop): stock firmware reports "Estop is activated!" while PC12
// is LOW, i.e. the machine needs a closed (NC) E-stop loop. Fail-safe: invert so LOW = asserted.
#define DEFAULT_CONTROL_SIGNALS_INVERT_MASK (1 << 6)   // control_signals_t.e_stop
#define DEFAULT_STEPPER_IDLE_LOCK_TIME     255     // keep motors energised at idle (stock behaviour, holds Z)
// ...and also through alarms / E-stop / boot (grblHAL otherwise drops to $37 there). The one shared enable
// (PC9) follows the X bit, so keep all axes: the stock fw likewise left PC9 low (held) while in E-stop.
#define DEFAULT_STEPPER_DEENERGIZE_MASK    AXES_BITMASK

#define DEFAULT_X_STEPS_PER_MM   800.0f
#define DEFAULT_Y_STEPS_PER_MM   800.0f
#define DEFAULT_Z_STEPS_PER_MM   800.0f
#define DEFAULT_X_MAX_RATE      2000.0f            // mm/min
#define DEFAULT_Y_MAX_RATE      2000.0f
#define DEFAULT_Z_MAX_RATE      2000.0f
#define DEFAULT_X_ACCELERATION    20.0f            // mm/s^2
#define DEFAULT_Y_ACCELERATION    20.0f
#define DEFAULT_Z_ACCELERATION    20.0f
#define DEFAULT_X_MAX_TRAVEL     300.0f            // mm
#define DEFAULT_Y_MAX_TRAVEL     300.0f
#define DEFAULT_Z_MAX_TRAVEL      80.0f

// Limits/probe: opto inputs, a contact closing signal->GND drives the MCU pin HIGH = triggered, which is grblHAL's
// non-inverted sense: $5=0 / $6=0 (grblHAL defaults) verified on the bench for X/Y/Z/probe.
// Direction and homing: SainSmart's own values, read live from the stock V3.9 firmware on this machine ($$ dump):
// $3=3, $23=3, $24=100, $25=500, $26=250, $27=1 (same meaning in grblHAL; DIR convention checked on the LA).
// Deviation from stock (owner's choice): Y homes to its MAX end, so the bed comes forward for loading -> $23=1.
#define DEFAULT_DIR_SIGNALS_INVERT_MASK  3          // invert X and Y
#define DEFAULT_HOMING_DIR_MASK          1          // X -> min (left), Y -> max (bed toward the operator), Z -> top
#define DEFAULT_HOMING_FEED_RATE         100.0f     // mm/min
#define DEFAULT_HOMING_SEEK_RATE         500.0f     // mm/min
#define DEFAULT_HOMING_DEBOUNCE_DELAY    250        // ms
#define DEFAULT_HOMING_PULLOFF           1.0f       // mm
// Verified on the machine 2026-12-14: both switches per axis share one input; homing Z->top, X/Y->min works; soft limits
// reject out-of-envelope jogs (error:15). Stock: $21=1 $22=1 $20=0 - we also enable soft limits.
#define DEFAULT_HARD_LIMIT_ENABLE        On
#define DEFAULT_HOMING_ENABLE            On
#define DEFAULT_SOFT_LIMIT_ENABLE        On
