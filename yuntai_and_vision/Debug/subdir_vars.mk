################################################################################
# Automatically-generated file. Do not edit!
################################################################################

SHELL = cmd.exe

# Add inputs and outputs from these tool invocations to the build variables 
SYSCFG_SRCS += \
../empty.syscfg 

C_SRCS += \
../clock.c \
./ti_msp_dl_config.c \
C:/ti/mspm0_sdk_2_10_00_04/source/ti/devices/msp/m0p/startup_system_files/ticlang/startup_mspm0g350x_ticlang.c \
../interrupt.c \
../main.c \
../oled.c \
../uart.c 

GEN_CMDS += \
./device_linker.cmd 

GEN_FILES += \
./device_linker.cmd \
./device.opt \
./ti_msp_dl_config.c 

C_DEPS += \
./clock.d \
./ti_msp_dl_config.d \
./startup_mspm0g350x_ticlang.d \
./interrupt.d \
./main.d \
./oled.d \
./uart.d 

GEN_OPTS += \
./device.opt 

OBJS += \
./clock.o \
./ti_msp_dl_config.o \
./startup_mspm0g350x_ticlang.o \
./interrupt.o \
./main.o \
./oled.o \
./uart.o 

GEN_MISC_FILES += \
./device.cmd.genlibs \
./ti_msp_dl_config.h 

OBJS__QUOTED += \
"clock.o" \
"ti_msp_dl_config.o" \
"startup_mspm0g350x_ticlang.o" \
"interrupt.o" \
"main.o" \
"oled.o" \
"uart.o" 

GEN_MISC_FILES__QUOTED += \
"device.cmd.genlibs" \
"ti_msp_dl_config.h" 

C_DEPS__QUOTED += \
"clock.d" \
"ti_msp_dl_config.d" \
"startup_mspm0g350x_ticlang.d" \
"interrupt.d" \
"main.d" \
"oled.d" \
"uart.d" 

GEN_FILES__QUOTED += \
"device_linker.cmd" \
"device.opt" \
"ti_msp_dl_config.c" 

C_SRCS__QUOTED += \
"../clock.c" \
"./ti_msp_dl_config.c" \
"C:/ti/mspm0_sdk_2_10_00_04/source/ti/devices/msp/m0p/startup_system_files/ticlang/startup_mspm0g350x_ticlang.c" \
"../interrupt.c" \
"../main.c" \
"../oled.c" \
"../uart.c" 

SYSCFG_SRCS__QUOTED += \
"../empty.syscfg" 


