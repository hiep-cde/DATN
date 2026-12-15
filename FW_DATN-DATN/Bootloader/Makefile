BUILD_DIR := Debug

TARGET := $(BUILD_DIR)/Bootloader.elf
BIN    := $(BUILD_DIR)/Bootloader.bin
LIST   := $(BUILD_DIR)/Bootloader.list
MAP    := $(BUILD_DIR)/Bootloader.map

CC   := arm-none-eabi-gcc
SIZE := arm-none-eabi-size
OBJCOPY := arm-none-eabi-objcopy
OBJDUMP := arm-none-eabi-objdump

MCU := -mcpu=cortex-m3 -mthumb -mfloat-abi=soft
DEFS := -DDEBUG -DUSE_HAL_DRIVER -DSTM32F103xE
INCS := \
  -ICore/Inc \
  -IDrivers/STM32F1xx_HAL_Driver/Inc \
  -IDrivers/STM32F1xx_HAL_Driver/Inc/Legacy \
  -IDrivers/CMSIS/Device/ST/STM32F1xx/Include \
  -IDrivers/CMSIS/Include \
  -IFATFS/Target \
  -IFATFS/App \
  -IMiddlewares/Third_Party/FatFs/src

CFLAGS := $(MCU) -std=gnu11 -g3 $(DEFS) $(INCS) -Os -ffunction-sections -fdata-sections -Wall --specs=nano.specs
ASFLAGS := $(MCU) -g3 -x assembler-with-cpp $(DEFS) $(INCS) --specs=nano.specs
LDFLAGS := $(MCU) -TSTM32F103RCTX_FLASH.ld --specs=nosys.specs -Wl,-Map=$(MAP) -Wl,--gc-sections -static --specs=nano.specs -Wl,--start-group -lc -lm -Wl,--end-group

C_SRCS := \
  Core/Src/main.c \
  Core/Src/bootloader_main.c \
  Core/Src/stm32f1xx_hal_msp.c \
  Core/Src/stm32f1xx_it.c \
  Core/Src/syscalls.c \
  Core/Src/sysmem.c \
  Core/Src/system_stm32f1xx.c \
  FATFS/App/fatfs.c \
  FATFS/Target/user_diskio.c \
  Middlewares/Third_Party/FatFs/src/diskio.c \
  Middlewares/Third_Party/FatFs/src/ff.c \
  Middlewares/Third_Party/FatFs/src/ff_gen_drv.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_cortex.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_dma.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_exti.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_flash_ex.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_gpio_ex.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_pwr.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_rcc_ex.c \
  Drivers/STM32F1xx_HAL_Driver/Src/stm32f1xx_hal_spi.c

ASM_SRCS := Core/Startup/startup_stm32f103rctx.s

OBJS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS)) $(patsubst %.s,$(BUILD_DIR)/%.o,$(ASM_SRCS))
DEPS := $(OBJS:.o=.d)

all: $(TARGET) $(BIN) $(LIST) size

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -MF"$(@:.o=.d)" -MT"$@" -c $< -o $@

$(BUILD_DIR)/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(TARGET): $(OBJS) STM32F103RCTX_FLASH.ld
	$(CC) -o $@ $(OBJS) $(LDFLAGS)

$(BIN): $(TARGET)
	$(OBJCOPY) -O binary $< $@

$(LIST): $(TARGET)
	$(OBJDUMP) -h -S $< > $@

size: $(TARGET)
	$(SIZE) $<

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)

.PHONY: all clean size
