################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (13.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Libraries/Battery/Battery.c 

OBJS += \
./Core/Libraries/Battery/Battery.o 

C_DEPS += \
./Core/Libraries/Battery/Battery.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Libraries/Battery/%.o Core/Libraries/Battery/%.su Core/Libraries/Battery/%.cyclo: ../Core/Libraries/Battery/%.c Core/Libraries/Battery/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m3 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F103xE -c -I../Core/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F1xx/Include -I../Drivers/CMSIS/Include -I../FATFS/Target -I../FATFS/App -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM3 -I../Middlewares/Third_Party/FatFs/src -Os -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfloat-abi=soft -mthumb -o "$@"

clean: clean-Core-2f-Libraries-2f-Battery

clean-Core-2f-Libraries-2f-Battery:
	-$(RM) ./Core/Libraries/Battery/Battery.cyclo ./Core/Libraries/Battery/Battery.d ./Core/Libraries/Battery/Battery.o ./Core/Libraries/Battery/Battery.su

.PHONY: clean-Core-2f-Libraries-2f-Battery

