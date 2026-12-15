################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (13.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Libraries/SimA7670C/SimA7670C.c 

OBJS += \
./Core/Libraries/SimA7670C/SimA7670C.o 

C_DEPS += \
./Core/Libraries/SimA7670C/SimA7670C.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Libraries/SimA7670C/%.o Core/Libraries/SimA7670C/%.su Core/Libraries/SimA7670C/%.cyclo: ../Core/Libraries/SimA7670C/%.c Core/Libraries/SimA7670C/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m3 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F103xE -c -I../Core/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F1xx/Include -I../Drivers/CMSIS/Include -I../FATFS/Target -I../FATFS/App -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM3 -I../Middlewares/Third_Party/FatFs/src -Os -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfloat-abi=soft -mthumb -o "$@"

clean: clean-Core-2f-Libraries-2f-SimA7670C

clean-Core-2f-Libraries-2f-SimA7670C:
	-$(RM) ./Core/Libraries/SimA7670C/SimA7670C.cyclo ./Core/Libraries/SimA7670C/SimA7670C.d ./Core/Libraries/SimA7670C/SimA7670C.o ./Core/Libraries/SimA7670C/SimA7670C.su

.PHONY: clean-Core-2f-Libraries-2f-SimA7670C

