cmake_minimum_required(VERSION 3.22)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_OBJCOPY arm-none-eabi-objcopy)
set(CMAKE_SIZE arm-none-eabi-size)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

project(can_bench C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Build options
set(CAN_FD_MODE "0" CACHE STRING "0=Classical CAN 500 kbit/s, 1=ISO CAN FD + BRS 500k/2M")
set(FD_PAYLOAD_BYTES "64" CACHE STRING "Payload bytes when CAN_FD_MODE=1 (8 or 64)")
set(BENCH_MODE "0" CACHE STRING "0=1 Hz ping-pong bring-up, 1=Smoke + 10k RTT + 10s throughput")

# Path to STM32CubeH7 Drivers directory (contains CMSIS, STM32H7xx_HAL_Driver, and BSP/STM32H7xx_Nucleo)
set(DRIVERS_ROOT "" CACHE PATH "Path to STM32H7 Drivers directory")

if(NOT DRIVERS_ROOT)
    message(FATAL_ERROR "Set -DDRIVERS_ROOT=/path/to/STM32CubeH7/Drivers (or your CubeMX project's Drivers folder).")
endif()

if(NOT EXISTS "${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_fdcan.c")
    message(FATAL_ERROR "Could not find stm32h7xx_hal_fdcan.c under DRIVERS_ROOT='${DRIVERS_ROOT}'.")
endif()

set(CPU_FLAGS
    -mcpu=cortex-m7
    -mfpu=fpv5-d16
    -mfloat-abi=hard
    -mthumb
)

set(HAL_SOURCES
    Core/Src/system_stm32h7xx.c
    Core/Src/stm32h7xx_it.c
    Core/Src/stm32h7xx_hal_msp.c
    Core/Src/syscalls.c
    Core/Src/sysmem.c
    startup_stm32h7a3xxq.s
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_cortex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_flash.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_flash_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_gpio.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pwr.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pwr_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_exti.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_tim.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_tim_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_uart.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_uart_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_usart.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_usart_ex.c
    ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_fdcan.c
    ${DRIVERS_ROOT}/BSP/STM32H7xx_Nucleo/stm32h7xx_nucleo.c
)

function(add_can_node TARGET ROLE_VAL)
    add_executable(${TARGET}.elf Core/Src/main.c ${HAL_SOURCES})
    target_include_directories(${TARGET}.elf PRIVATE
        Core/Inc
        ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Inc
        ${DRIVERS_ROOT}/STM32H7xx_HAL_Driver/Inc/Legacy
        ${DRIVERS_ROOT}/BSP/STM32H7xx_Nucleo
        ${DRIVERS_ROOT}/CMSIS/Device/ST/STM32H7xx/Include
        ${DRIVERS_ROOT}/CMSIS/Include
    )
    target_compile_definitions(${TARGET}.elf PRIVATE
        USE_PWR_DIRECT_SMPS_SUPPLY
        USE_NUCLEO_64
        USE_HAL_DRIVER
        STM32H7A3xxQ
        NODE_ROLE=${ROLE_VAL}
        CAN_FD_MODE=${CAN_FD_MODE}
        FD_PAYLOAD_BYTES=${FD_PAYLOAD_BYTES}
        BENCH_MODE=${BENCH_MODE}
    )
    target_compile_options(${TARGET}.elf PRIVATE
        ${CPU_FLAGS}
        -O2 -g3 -Wall -Wextra -Wno-unused-parameter
        -ffunction-sections -fdata-sections
    )
    target_link_options(${TARGET}.elf PRIVATE
        ${CPU_FLAGS}
        -T${CMAKE_CURRENT_SOURCE_DIR}/STM32H7A3xx_FLASH.ld
        -specs=nano.specs
        -Wl,--gc-sections
        -Wl,-Map=${TARGET}.map
        -lc -lm
    )
    add_custom_command(TARGET ${TARGET}.elf POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET}.elf> ${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.bin
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET}.elf>
        COMMENT "Generating ${TARGET}.bin"
    )
endfunction()

add_can_node(can_bench_a 1)
add_can_node(can_bench_b 2)
