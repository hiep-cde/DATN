################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (13.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Libraries/app_data/app_data.c 

OBJS += \
./Core/Libraries/app_data/app_data.o 

C_DEPS += \
./Core/Libraries/app_data/app_data.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Libraries/app_data/%.o Core/Libraries/app_data/%.su Core/Libraries/app_data/%.cyclo: ../Core/Libraries/app_data/%.c Core/Libraries/app_data/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m3 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F103xE -c -I../Core/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F1xx/Include -I../Drivers/CMSIS/Include -I../FATFS/Target -I../FATFS/App -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM3 -I../Middlewares/Third_Party/FatFs/src -Os -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfloat-abi=soft -mthumb -o "$@"

clean: clean-Core-2f-Libraries-2f-app_data

clean-Core-2f-Libraries-2f-app_data:
	-$(RM) ./Core/Libraries/app_data/app_data.cyclo ./Core/Libraries/app_data/app_data.d ./Core/Libraries/app_data/app_data.o ./Core/Libraries/app_data/app_data.su

.PHONY: clean-Core-2f-Libraries-2f-app_data

