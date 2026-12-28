.DEFAULT_GOAL := build
TARGET := main
TARGET_MCU := CH32V003
EXTRA_ELF_DEPENDENCIES := funconfig.h config.h
include ch32fun/ch32fun/ch32fun.mk

ifeq ($(LOG),1)
EXTRA_CFLAGS += -DLOG_ENABLED=1
endif

.PHONY: flash clean size

flash: cv_flash
clean: cv_clean

size: $(TARGET).elf
	$(PREFIX)-size -B $(TARGET).elf
