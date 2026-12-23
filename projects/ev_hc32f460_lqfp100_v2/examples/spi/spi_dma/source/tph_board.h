#ifndef TPH_BOARD_H
#define TPH_BOARD_H
/* 200RPM17-2.0 = 1. Set to 0 only on the older D1=PA0 board. */
#ifndef TPH_D1_PB8
#define TPH_D1_PB8 1
#endif
#if TPH_D1_PB8 != 0 && TPH_D1_PB8 != 1
#error Unsupported D1 wiring
#endif
#endif
