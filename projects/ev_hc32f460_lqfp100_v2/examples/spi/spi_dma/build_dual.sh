#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root=$(git rev-parse --show-toplevel)
d=$root/drivers
cms=$d/cmsis/Device/HDSC/hc32f4xx
ev=ev_hc32f460_lqfp100_v2
out=${1:-/tmp/hc-pb8}
mkdir -p "$out"
flags=(-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -O2 -ffunction-sections -fdata-sections -DHC32F460 -DUSE_DDL_DRIVER -Isource -I"$cms/Include" -I"$d/cmsis/Include" -I"$d/hc32_ll_driver/inc" -I"$d/bsp/$ev")
arm-none-eabi-gcc "${flags[@]}" "${@:2}" -std=gnu11 -Wall GCC/startup_hc32f460.S "$cms/Source/system_hc32f460.c" source/{main,tph_driver,tph_m0333n}.c "$d"/hc32_ll_driver/src/hc32_ll{,_aos,_clk,_dma,_efm,_fcg,_fcm,_gpio,_icg,_interrupts,_keyscan,_pwc,_spi,_sram,_utility,_usart}.c "$d/bsp/$ev/$ev.c" --specs=nano.specs --specs=nosys.specs -TGCC/config/linker/HC32F460xE.ld -Wl,--gc-sections,-Map="$out/hc.map" -o "$out/hc.elf"
arm-none-eabi-size "$out/hc.elf"
arm-none-eabi-objcopy -O ihex "$out/hc.elf" "$out/hc.hex"
arm-none-eabi-objcopy -O binary --gap-fill 0xff "$out/hc.elf" "$out/hc.bin"
