#ifndef _FUNCONFIG_H
#define _FUNCONFIG_H

/* 24 MHz HSI * 2x PLL = 48 MHz (frees PA1/PA2 for ADC). */
#define FUNCONF_USE_PLL           1
#define FUNCONF_USE_HSI           1
#define FUNCONF_USE_HSE           0
#define FUNCONF_SYSTEM_CORE_CLOCK 48000000
#define FUNCONF_SYSTICK_USE_HCLK  0
#define FUNCONF_TINYVECTOR        1
#define FUNCONF_USE_UARTPRINTF    0
#define FUNCONF_DEBUG_HARDFAULT   0

/* SWIO printf telemetry (make LOG=1, read with minichlink -T). */
#ifndef LOG_ENABLED
#define LOG_ENABLED 0
#endif

#if LOG_ENABLED
#define FUNCONF_USE_DEBUGPRINTF     1
#define FUNCONF_NULL_PRINTF         0
#define FUNCONF_DEBUGPRINTF_TIMEOUT 0x40000
#else
#define FUNCONF_USE_DEBUGPRINTF     0
#define FUNCONF_NULL_PRINTF         1
#endif

#endif
