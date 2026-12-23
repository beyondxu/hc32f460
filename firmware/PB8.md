# 200RPM17-2.0 HC32F460 test V2

Only for D1 on PB8 and TSR on PA0. Flash HEX or BIN at 0x00000000.
Use a BK7258 buffered peer (435 us image, 58 us short prespray).
Read the HC32 UART at 115200. D1_BLOCKED inhibits startup if the DWT
clock or measured intervals fail. Save both D1_TIMING lines. This check
measures software timestamps, not electrical timing or actual ink delivery.
PA0 is analog input only. Temperature conversion is not implemented.

From the repository root with xPack arm-none-eabi GCC 10.3.1-2.3

    cd projects/ev_hc32f460_lqfp100_v2/examples/spi/spi_dma
    ./build_dual.sh /tmp/pb8
    python3 tests/check_pb8_elf.py /tmp/pb8/hc.elf

The ELF check requires unicorn and pyelftools. Its clock is synthetic.
For a physical PA0 D1 board only, rebuild the original pin layout with

    ./build_dual.sh /tmp/pa0 -DTPH_D1_PB8=0

The PA0 binary matched 109d37a built with the same toolchain. The legacy
test_prepared_fire.py assembly shape check fails on both with this GCC.

Use the PB8_V2 files. V1 is retained for comparison only. V2 times 17
fixed kernels per profile with CE and power off. It selects near 400 cycles
for normal printing and 420 for prespray. The 32 prespray NOPs are split
across four LOW windows within the selected time budget. They no longer
form a separate delay at the end. The BK profile byte remains 32.
Both profiles must pass (minimum LOW 76 cycles, same-S period 304 to 440
cycles). This is a startup check only. Look for two pass=1 lines followed
by D1_READY. Logs are from HC32, not the BK UART.
