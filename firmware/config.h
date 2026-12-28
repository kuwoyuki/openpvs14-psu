#ifndef _CONFIG_H
#define _CONFIG_H

/* Optional hardware features */
#ifndef CFG_STOW_ENABLED
#define CFG_STOW_ENABLED 0
#endif
#ifndef CFG_BUTTON_IR
#define CFG_BUTTON_IR 0
#endif
#ifndef CFG_LIGHT_SENSOR_ENABLED
#define CFG_LIGHT_SENSOR_ENABLED 1
#endif

#define CFG_PULL_NONE 0
#define CFG_PULL_UP   1
#define CFG_PULL_DOWN 2
#ifndef CFG_STOW_ACTIVE_LOW
#define CFG_STOW_ACTIVE_LOW 1
#endif
#ifndef CFG_STOW_PULL
#define CFG_STOW_PULL CFG_PULL_NONE
#endif

/* Timing (ms) */
#define CFG_TICK_MS       1u
#define CFG_INPUT_MS      20u
#define CFG_DEPLOY_MS     250u
#define CFG_STARTUP_MS    150u
#define CFG_ADC_PERIOD_MS 10u
#define CFG_ADC_STALE_MS  50u
#define LOG_PERIOD_MS     250u

/* 1x AA battery (NiMH & alkaline, VFUSED/2 on PA1 against measured VREG) */
#ifndef CFG_VREG_MV
#define CFG_VREG_MV      3168u
#endif
#ifndef CFG_BAT_CUT_MV
#define CFG_BAT_CUT_MV   900u
#endif
#ifndef CFG_BAT_WARN_MV
#define CFG_BAT_WARN_MV  1100u
#endif
#ifndef CFG_BAT_CLEAR_MV
#define CFG_BAT_CLEAR_MV 1180u
#endif
#ifndef CFG_BAT_TRIP_MS
#define CFG_BAT_TRIP_MS  1000u
#endif

/* PD204-6C (PA2). Bench: dark=0, room=3..4, phone LED=40..80. */
#ifndef CFG_LIGHT_CLEAR_RAW
#define CFG_LIGHT_CLEAR_RAW   15u
#endif
#ifndef CFG_LIGHT_MOD_RAW
#define CFG_LIGHT_MOD_RAW     35u
#endif
#ifndef CFG_LIGHT_MOD_MS
#define CFG_LIGHT_MOD_MS      20000u
#endif
#ifndef CFG_LIGHT_EXTREME_RAW
#define CFG_LIGHT_EXTREME_RAW 200u
#endif
#ifndef CFG_LIGHT_EXTREME_MS
#define CFG_LIGHT_EXTREME_MS  500u
#endif
#ifndef CFG_LIGHT_RECOVER_MS
#define CFG_LIGHT_RECOVER_MS  1000u
#endif

/* Status LED D2 (PC4 / TIM1_CH4) */
#define CFG_LED_PWM_HZ          5000u
#define CFG_LED_DUTY_PERMILLE   500u
#define CFG_LED_WARN_PERIOD_MS  2000u
#define CFG_LED_WARN_ON_MS      100u
#define CFG_LED_FAULT_PERIOD_MS 1000u
#define CFG_LED_FAULT_PULSE_MS  80u
#define CFG_LED_FAULT_GAP_MS    120u

_Static_assert(CFG_ADC_STALE_MS > CFG_ADC_PERIOD_MS, "ADC stale must exceed period");
_Static_assert(CFG_BAT_CUT_MV < CFG_BAT_WARN_MV && CFG_BAT_WARN_MV < CFG_BAT_CLEAR_MV,
               "Require CUT < WARN < CLEAR");
_Static_assert(CFG_LIGHT_CLEAR_RAW < CFG_LIGHT_MOD_RAW &&
               CFG_LIGHT_MOD_RAW < CFG_LIGHT_EXTREME_RAW &&
               CFG_LIGHT_EXTREME_RAW <= 1023u,
               "Require CLEAR < MOD < EXTREME <= 1023");
_Static_assert(CFG_LIGHT_EXTREME_MS > 0u && CFG_LIGHT_EXTREME_MS < CFG_LIGHT_MOD_MS,
               "Require 0 < EXTREME_MS < MOD_MS");

#endif
