#include "ch32fun.h"
#include "config.h"
#include <stdbool.h>
#include <stdint.h>
#if LOG_ENABLED
#include <stdio.h>
#endif

#define PIN_TUBE_EN    0u
#define PIN_I2C_SDA    1u
#define PIN_I2C_SCL    2u
#define PIN_STOW_IN    3u
#define PIN_STATUS_PWM 4u
#define PIN_IR_REQ     5u
#define PIN_IR_DRIVE   6u
#define PIN_BUTTON_IN  7u

#define PIN_BAT_ADC    1u
#define PIN_LIGHT_ADC  2u
#define ADC_CH_LIGHT   0u
#define ADC_CH_BAT     1u

#define ADC_CAL_LOOPS  200000u
#define ADC_CONV_LOOPS 20000u
#define IWDG_RELOAD    1000u /* LSI ~128 kHz / 64 = 2 kHz -> ~500 ms */

#define FAULT_ADC_TIMEOUT 0x01u
#define FAULT_ADC_STALE   0x02u
#define FAULT_BAT_CUTOFF  0x04u
#define FAULT_LIGHT_TRIP  0x08u

typedef enum {
	LED_OFF = 0,
	LED_STEADY,
	LED_LOW_BAT,
	LED_FAULT,
} led_mode_t;

typedef struct {
	bool active;
	uint32_t start;
} hold_timer_t;

typedef struct {
	bool armed;
	bool active;
	hold_timer_t debounce;
} ir_src_t;

static uint32_t s_last_systick;
static uint32_t s_millis;
static uint32_t s_pwm_period;
static bool s_adc_ok;

static inline void pin_cfg(GPIO_TypeDef *port, uint32_t pin, uint32_t mode)
{
	uint32_t shift = pin * 4u;
	port->CFGLR = (port->CFGLR & ~(0x0Fu << shift)) | (mode << shift);
}

static inline void pin_write_c(uint32_t pin, bool high)
{
	GPIOC->BSHR = high ? (1u << pin) : (1u << (16u + pin));
}

static bool hold_elapsed(hold_timer_t *t, bool cond, uint32_t now, uint32_t dur)
{
	if (!cond) {
		t->active = false;
		return false;
	}
	if (!t->active) {
		t->active = true;
		t->start = now;
		return false;
	}
	return (uint32_t)(now - t->start) >= dur;
}

static uint32_t millis(void)
{
	uint32_t elapsed = SysTick->CNT - s_last_systick;
	if (elapsed >= DELAY_MS_TIME) {
		uint32_t ms = elapsed / DELAY_MS_TIME;
		s_millis += ms;
		s_last_systick += ms * DELAY_MS_TIME;
	}
	return s_millis;
}

static void gpio_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOC | RCC_APB2Periph_AFIO;

	/* Preload LOW before enabling output drivers. */
	pin_write_c(PIN_IR_DRIVE, false);
	pin_write_c(PIN_TUBE_EN, false);
	pin_cfg(GPIOC, PIN_TUBE_EN, GPIO_Speed_10MHz | GPIO_CNF_OUT_PP);
	pin_cfg(GPIOC, PIN_IR_DRIVE, GPIO_Speed_10MHz | GPIO_CNF_OUT_PP);

	pin_cfg(GPIOC, PIN_I2C_SDA, GPIO_CNF_IN_FLOATING);
	pin_cfg(GPIOC, PIN_I2C_SCL, GPIO_CNF_IN_FLOATING);
	pin_cfg(GPIOC, PIN_IR_REQ, GPIO_CNF_IN_FLOATING);

#if CFG_STOW_ENABLED && (CFG_STOW_PULL == CFG_PULL_UP)
	pin_write_c(PIN_STOW_IN, true);
	pin_cfg(GPIOC, PIN_STOW_IN, GPIO_CNF_IN_PUPD);
#elif CFG_STOW_ENABLED && (CFG_STOW_PULL == CFG_PULL_DOWN)
	pin_write_c(PIN_STOW_IN, false);
	pin_cfg(GPIOC, PIN_STOW_IN, GPIO_CNF_IN_PUPD);
#else
	pin_cfg(GPIOC, PIN_STOW_IN, GPIO_CNF_IN_FLOATING);
#endif

	pin_write_c(PIN_BUTTON_IN, true);
	pin_cfg(GPIOC, PIN_BUTTON_IN, GPIO_CNF_IN_PUPD);

	pin_cfg(GPIOA, PIN_BAT_ADC, GPIO_CNF_IN_ANALOG);
	pin_cfg(GPIOA, PIN_LIGHT_ADC, GPIO_CNF_IN_ANALOG);
}

static void pwm_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_TIM1;
	RCC->APB2PRSTR |= RCC_APB2Periph_TIM1;
	RCC->APB2PRSTR &= ~RCC_APB2Periph_TIM1;

	/* CH4 only; CH1-CH3 share pins with board inputs. */
	pin_write_c(PIN_STATUS_PWM, false);
	pin_cfg(GPIOC, PIN_STATUS_PWM, GPIO_Speed_10MHz | GPIO_CNF_OUT_PP_AF);

	uint32_t ticks = (uint32_t)FUNCONF_SYSTEM_CORE_CLOCK / CFG_LED_PWM_HZ;
	uint32_t psc = (ticks + 500u) / 1000u;
	if (!psc) psc = 1u;
	uint32_t arr1 = ticks / psc;
	if (!arr1) arr1 = 1u;
	if (arr1 > 65536u) arr1 = 65536u;
	s_pwm_period = arr1;

	TIM1->CTLR1 = TIM_ARPE;
	TIM1->PSC = (uint16_t)(psc - 1u);
	TIM1->ATRLR = (uint16_t)(arr1 - 1u);
	TIM1->CH4CVR = 0u;
	TIM1->CHCTLR2 = TIM_OC4M_2 | TIM_OC4M_1 | TIM_OC4PE;
	TIM1->CCER = TIM_CC4E;
	TIM1->SWEVGR = TIM_UG;
	TIM1->BDTR = TIM_MOE;
	TIM1->CTLR1 |= TIM_CEN;
}

static void adc_init(void)
{
	s_adc_ok = false;

	/* ADCCLK = HCLK / 8 (6 MHz) for high-Z battery divider. */
	RCC->CFGR0 = (RCC->CFGR0 & ~RCC_ADCPRE) | RCC_ADCPRE_DIV8;
	RCC->APB2PCENR |= RCC_APB2Periph_ADC1;
	RCC->APB2PRSTR |= RCC_APB2Periph_ADC1;
	RCC->APB2PRSTR &= ~RCC_APB2Periph_ADC1;

	/* CALVOL=00 introduces a -104 count offset on CH32V003. */
	ADC1->CTLR1 = ADC_CALVOL_50PERCENT;
	ADC1->RSQR1 = 0u;
	ADC1->RSQR2 = 0u;
	ADC1->RSQR3 = ADC_CH_BAT;

	/* 241-cycle sample time on CH0 & CH1. */
	uint32_t s = ADC1->SAMPTR2;
	s &= ~((ADC_SMP0 << (3u * ADC_CH_LIGHT)) | (ADC_SMP0 << (3u * ADC_CH_BAT)));
	s |= (7u << (3u * ADC_CH_LIGHT)) | (7u << (3u * ADC_CH_BAT));
	ADC1->SAMPTR2 = s;

	ADC1->CTLR2 = ADC_ADON | ADC_EXTSEL;
	Delay_Us(10);

	ADC1->CTLR2 |= ADC_RSTCAL;
	for (uint32_t n = ADC_CAL_LOOPS; ADC1->CTLR2 & ADC_RSTCAL; ) {
		if (!--n) return;
	}
	ADC1->CTLR2 |= ADC_CAL;
	for (uint32_t n = ADC_CAL_LOOPS; ADC1->CTLR2 & ADC_CAL; ) {
		if (!--n) return;
	}
	s_adc_ok = true;
}

static bool adc_read(uint8_t ch, uint16_t *out)
{
	if (!s_adc_ok) return false;

	ADC1->STATR = 0u;
	ADC1->RSQR3 = ch & 0x0Fu;
	ADC1->CTLR2 |= ADC_SWSTART;

	for (uint32_t n = ADC_CONV_LOOPS; !(ADC1->STATR & ADC_EOC); ) {
		if (!--n) {
			s_adc_ok = false;
			return false;
		}
	}
	*out = (uint16_t)(ADC1->RDATAR & 0x03FFu);
	return true;
}

static bool update_ir(ir_src_t *src, bool req, bool enabled, uint32_t now)
{
	if (!enabled) {
		src->armed = false;
		src->active = false;
		src->debounce.active = false;
		return false;
	}
	if (!req) {
		src->armed = true;
		src->active = false;
		src->debounce.active = false;
		return false;
	}
	if (!src->armed) {
		src->debounce.active = false;
		return false;
	}
	if (!src->active && hold_elapsed(&src->debounce, true, now, CFG_INPUT_MS)) {
		src->active = true;
	}
	return src->active;
}

static void apply_outputs(bool tube, bool ir, uint16_t duty)
{
	/* IR off before tube off; tube on before IR on. */
	if (!tube) {
		pin_write_c(PIN_IR_DRIVE, false);
		pin_write_c(PIN_TUBE_EN, false);
	} else if (!ir) {
		pin_write_c(PIN_IR_DRIVE, false);
		pin_write_c(PIN_TUBE_EN, true);
	} else {
		pin_write_c(PIN_TUBE_EN, true);
		pin_write_c(PIN_IR_DRIVE, true);
	}
	if (duty > 1000u) duty = 1000u;
	TIM1->CH4CVR = (uint16_t)(((uint32_t)duty * s_pwm_period + 500u) / 1000u);
}

static uint16_t led_duty(led_mode_t mode, led_mode_t *prev, uint32_t *phase_start, uint32_t now)
{
	if (mode != *prev) {
		*prev = mode;
		*phase_start = now;
	}
	uint32_t dt = now - *phase_start;

	switch (mode) {
	case LED_STEADY:
		return CFG_LED_DUTY_PERMILLE;
	case LED_LOW_BAT:
		return (dt % CFG_LED_WARN_PERIOD_MS < CFG_LED_WARN_ON_MS) ? CFG_LED_DUTY_PERMILLE : 0u;
	case LED_FAULT: {
		uint32_t p = dt % CFG_LED_FAULT_PERIOD_MS;
		uint32_t p2 = CFG_LED_FAULT_PULSE_MS + CFG_LED_FAULT_GAP_MS;
		bool on = (p < CFG_LED_FAULT_PULSE_MS) || (p >= p2 && p < p2 + CFG_LED_FAULT_PULSE_MS);
		return on ? CFG_LED_DUTY_PERMILLE : 0u;
	}
	default:
		return 0u;
	}
}

int main(void)
{
	SystemInit();
	gpio_init();
	pwm_init();
	adc_init();

	s_last_systick = SysTick->CNT;
	s_millis = 0u;

	IWDG->CTLR = 0x5555u;
	IWDG->PSCR = IWDG_Prescaler_64;
	IWDG->CTLR = 0x5555u;
	IWDG->RLDR = IWDG_RELOAD;
	IWDG->CTLR = 0xAAAAu;
	IWDG->CTLR = 0xCCCCu;

	uint32_t start_ms = millis();
	uint32_t last_tick = start_ms;
	uint32_t last_adc = start_ms;
	uint32_t last_bat_ms = start_ms;
	uint32_t last_lgt_ms = start_ms;
	uint32_t led_phase_ms = start_ms;
	bool first_tick = true;
	bool adc_started = false;

	bool has_bat = false;
	uint16_t bat_raw = 0u;
	uint32_t bat_mv = 0u;
	uint32_t bat_filt_q3 = 0u;
	bool bat_warn = false;
	hold_timer_t bat_trip = {0};

	bool has_lgt = false;
	uint16_t lgt_raw = 0u;
	bool lgt_tripped = false;
	hold_timer_t lgt_mod = {0};
	hold_timer_t lgt_ext = {0};
	hold_timer_t lgt_rec = {0};

	bool ready = false;
	hold_timer_t startup_safe = {0};
	bool deployed = !CFG_STOW_ENABLED;
#if CFG_STOW_ENABLED
	hold_timer_t deploy_t = {0};
#endif
	ir_src_t ir_sw = {0};
	ir_src_t ir_btn = {0};
	uint8_t faults = 0u;
	led_mode_t led_mode = LED_OFF;
#if LOG_ENABLED
	uint32_t last_log = start_ms;
#endif

	for (;;) {
		uint32_t now = millis();
		if (!first_tick && (uint32_t)(now - last_tick) < CFG_TICK_MS) {
			continue;
		}
		first_tick = false;
		last_tick = now;

		uint32_t portc = GPIOC->INDR;
		bool sw_req = (portc & (1u << PIN_IR_REQ)) != 0u;
#if CFG_BUTTON_IR
		bool btn_req = (portc & (1u << PIN_BUTTON_IN)) == 0u;
#else
		bool btn_req = false;
#endif
#if CFG_STOW_ENABLED
		bool stow_hi = (portc & (1u << PIN_STOW_IN)) != 0u;
		bool stowed = CFG_STOW_ACTIVE_LOW ? !stow_hi : stow_hi;
#elif LOG_ENABLED
		bool stowed = false;
#endif

		if (!s_adc_ok) faults |= FAULT_ADC_TIMEOUT;

		bool bat_fresh = false;
		bool lgt_fresh = false;
		if (!adc_started || (uint32_t)(now - last_adc) >= CFG_ADC_PERIOD_MS) {
			adc_started = true;
			last_adc = now;
			if (adc_read(ADC_CH_BAT, &bat_raw)) {
				bat_fresh = true;
			} else {
				faults |= FAULT_ADC_TIMEOUT;
			}
#if CFG_LIGHT_SENSOR_ENABLED
			if (adc_read(ADC_CH_LIGHT, &lgt_raw)) {
				lgt_fresh = true;
			} else {
				faults |= FAULT_ADC_TIMEOUT;
			}
#endif
		}

		if (bat_fresh) {
			last_bat_ms = now;
			bat_mv = ((uint32_t)bat_raw * 2u * CFG_VREG_MV + 511u) / 1023u;
			if (!has_bat) {
				has_bat = true;
				bat_filt_q3 = bat_mv << 3;
			} else {
				bat_filt_q3 = bat_filt_q3 + bat_mv - (bat_filt_q3 >> 3);
			}
			uint32_t filt_mv = bat_filt_q3 >> 3;
			if (!bat_warn && filt_mv < CFG_BAT_WARN_MV) bat_warn = true;
			else if (bat_warn && filt_mv >= CFG_BAT_CLEAR_MV) bat_warn = false;

			if (ready && hold_elapsed(&bat_trip, bat_mv < CFG_BAT_CUT_MV, now, CFG_BAT_TRIP_MS)) {
				faults |= FAULT_BAT_CUTOFF;
			}
		}

#if CFG_LIGHT_SENSOR_ENABLED
		if (lgt_fresh) {
			has_lgt = true;
			last_lgt_ms = now;
			if (ready) {
				if (!lgt_tripped) {
					bool mod_hit = hold_elapsed(&lgt_mod, lgt_raw >= CFG_LIGHT_MOD_RAW, now, CFG_LIGHT_MOD_MS);
					bool ext_hit = hold_elapsed(&lgt_ext, lgt_raw >= CFG_LIGHT_EXTREME_RAW, now, CFG_LIGHT_EXTREME_MS);
					if (mod_hit || ext_hit) {
						lgt_tripped = true;
						lgt_mod.active = false;
						lgt_ext.active = false;
						lgt_rec.active = false;
						faults |= FAULT_LIGHT_TRIP;
					}
				} else if (hold_elapsed(&lgt_rec, lgt_raw <= CFG_LIGHT_CLEAR_RAW, now, CFG_LIGHT_RECOVER_MS)) {
					lgt_tripped = false;
					lgt_rec.active = false;
					faults &= (uint8_t)~FAULT_LIGHT_TRIP;
				}
			}
		}
#endif

		if ((uint32_t)(now - last_bat_ms) >= CFG_ADC_STALE_MS) faults |= FAULT_ADC_STALE;
#if CFG_LIGHT_SENSOR_ENABLED
		if ((uint32_t)(now - last_lgt_ms) >= CFG_ADC_STALE_MS) faults |= FAULT_ADC_STALE;
#endif

#if CFG_STOW_ENABLED
		if (stowed) {
			deployed = false;
			deploy_t.active = false;
		} else if (!deployed && hold_elapsed(&deploy_t, true, now, CFG_DEPLOY_MS)) {
			deployed = true;
			deploy_t.active = false;
		}
#endif

		if (!ready && !faults) {
			bool have_req = has_bat && (!CFG_LIGHT_SENSOR_ENABLED || has_lgt);
			if (have_req && (bat_fresh || lgt_fresh)) {
				bool bat_safe = bat_mv >= CFG_BAT_CUT_MV;
				bool lgt_safe = !CFG_LIGHT_SENSOR_ENABLED || lgt_raw <= CFG_LIGHT_CLEAR_RAW;
				if (hold_elapsed(&startup_safe, bat_safe && lgt_safe, now, CFG_STARTUP_MS) &&
				    (uint32_t)(now - start_ms) >= CFG_STARTUP_MS) {
					ready = true;
				}
			}
		}

		bool tube = ready && deployed && !faults;
		bool ir_sw_on = update_ir(&ir_sw, sw_req, tube, now);
		bool ir_btn_on = update_ir(&ir_btn, btn_req, tube && CFG_BUTTON_IR, now);
		bool ir = tube && (ir_sw_on || ir_btn_on);

		led_mode_t mode = LED_OFF;
		if (ir) mode = LED_STEADY;
		else if (faults) mode = LED_FAULT;
		else if (bat_warn) mode = LED_LOW_BAT;

		apply_outputs(tube, ir, led_duty(mode, &led_mode, &led_phase_ms, now));
		IWDG->CTLR = 0xAAAAu;

#if LOG_ENABLED
		/* Wait for SWIO terminal (minichlink -T) to clear DMDATA0 bit 7. */
		if ((*DMDATA0 & 0x80u) == 0u && (uint32_t)(now - last_log) >= LOG_PERIOD_MS) {
			last_log = now;
			printf("t=%lu bat=%u(%lumV) lgt=%u sw=%u btn=%u stw=%u rdy=%u dep=%u tube=%u ir=%u wrn=%u flt=0x%02x\r\n",
			       (unsigned long)now, (unsigned)bat_raw, (unsigned long)bat_mv,
			       (unsigned)lgt_raw, sw_req, btn_req, stowed, ready, deployed,
			       tube, ir, bat_warn, faults);
		}
#endif
	}
}
