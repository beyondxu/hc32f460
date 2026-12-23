# 200RPM17-2.0 HC32F460 test V1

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
