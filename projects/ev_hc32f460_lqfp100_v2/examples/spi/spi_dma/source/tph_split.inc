/* 200RPM17-2.0. Pack ports separately before the first S edge. No reads
 * of live GPIO inputs, RMWs, or data-dependent branches in the pulse train. */
#include "printer_line_protocol.h"
typedef uint32_t TphPair; /* low half PB, upper half PA */
typedef struct { TphPair s[4]; } TphRow;
static TphRow short_rows[PL_PRESPRAY_SHORT_ADDRESSES + 1U];
static unsigned short_count;
static volatile uint32_t stamp[26][4][2];
static bool split_ok;

static void split_prepare(TphRow *rows, const uint8_t *col, unsigned first, unsigned count)
{
    const uint16_t a = CM_GPIO->PODRA & (uint16_t)~DATA_PORTA_MASK;
    const uint16_t b = CM_GPIO->PODRB & (uint16_t)~(ADDR_PORTB_MASK | GPIO_PIN_08);
    for (unsigned r=0; r<=count; ++r) {
        const unsigned i = first + (r<count ? r : count-1U);
        const uint16_t addr = b | s_AddrPortB_Set[i];
        for (unsigned k=0; k<4; ++k) {
            unsigned d = r<count ? col[4U*i+k] & 63U : 0U;
            rows[r].s[k] = addr | ((d & 1U) << 8) |
                           ((uint32_t)(a | s_DataPortA_Set[d]) << 16);
        }
    }
}

/* Same instrumented path in boot test and live use. Stamps bracket the
 * inner LOW interval; GPIO propagation and rail voltages are not measured.
 * Keep code in SRAMH on the GCC target to avoid flash line refill jitter. */
#define SPLIT_SAMPLE(K, LOW, HIGH) do { \
    uint32_t pair = rows[r].s[K]; \
    CM_GPIO->PODRB = (uint16_t)pair; \
    CM_GPIO->PODRA = (uint16_t)(pair >> 16); \
    LOW(); \
    stamp[r][K][0] = DWT->CYCCNT; \
    __asm volatile (".rept 76\n nop\n .endr" ::: "memory"); \
    stamp[r][K][1] = DWT->CYCCNT; \
    HIGH(); \
} while (0)

#define SPLIT_BODY(PAD) do { \
    for (unsigned r=0; r<n; ++r) { \
        SPLIT_SAMPLE(0,S1_LOW,S1_HIGH); \
        SPLIT_SAMPLE(1,S2_LOW,S2_HIGH); \
        SPLIT_SAMPLE(2,S3_LOW,S3_HIGH); \
        SPLIT_SAMPLE(3,S4_LOW,S4_HIGH); \
        PAD; \
    } \
} while (0)

#if PL_PRESPRAY_PAD_NOPS != 32
#error Revalidate prespray timing
#endif
#define SPLIT_RAM __attribute__((section(".ramfunc"),noinline,aligned(4)))
static SPLIT_RAM void split_normal(const TphRow *rows, unsigned n)
{
    SPLIT_BODY((void)0);
}
static SPLIT_RAM void split_spray(const TphRow *rows, unsigned n)
{
    SPLIT_BODY(__asm volatile (".rept 32\n nop\n .endr" ::: "memory"));
}
#undef SPLIT_BODY
#undef SPLIT_SAMPLE

/* Before output initialization, CE, VP and VL are held low and the address,
 * data and S pins are still inputs. Exercise the real GPIO output latches.
 * Do not acknowledge BK startup on clock/timing failure. */
static bool split_check(void)
{
    if (SystemCoreClock != 200000000U || !TPH_Start_Idle_Clock()) return false;
    TphRow rows[26];
    const uint32_t idle = ((uint32_t)(CM_GPIO->PODRA & ~DATA_PORTA_MASK) << 16) |
                          (CM_GPIO->PODRB & ~(GPIO_PIN_15 | GPIO_PIN_06 | GPIO_PIN_05 |
                                             ADDR_PORTB_MASK | GPIO_PIN_08));
    for (unsigned i=0;i<26;++i)
        for (unsigned k=0;k<4;++k) rows[i].s[k]=idle;
    bool ok = true;
    for (unsigned profile=0; profile<2; ++profile) {
        unsigned min_low=~0U, min_period=~0U, max_period=0;
        for (unsigned trial=0; trial<8; ++trial) {
            uint32_t irq=__get_PRIMASK();
            __disable_irq();
            if (profile) split_spray(rows,26); else split_normal(rows,26);
            __DSB();
            __set_PRIMASK(irq);
            for (unsigned r=0; r<26; ++r) for (unsigned k=0;k<4;++k) {
                unsigned low=stamp[r][k][1]-stamp[r][k][0];
                if (low<min_low) min_low=low;
                if (r) {
                    unsigned dt=stamp[r][k][0]-stamp[r-1][k][0];
                    if (dt<min_period) min_period=dt;
                    if (dt>max_period) max_period=dt;
                }
            }
        }
        printf("[HC32 D1_TIMING] spray=%u low_min=%u period=%u..%u cycles CE=0\r\n",
               profile,min_low,min_period,max_period);
        if (min_low<76 || min_period<304 || max_period>440) ok=false;
    }
    TPH_All_S_Low();
    return ok;
}
bool TPH_BoardReady(void) { return split_ok; }

static void split_finish(uint32_t irq)
{
    TPH_Reset_Idle_CE_High();
    s_u32StopCycle=DWT->CYCCNT;
    s_bHaveStopTime=true;
    __DSB();
    __set_PRIMASK(irq);
}
static void split_full(const uint8_t *column, bool spray)
{
    if (!split_ok || !s_bHeadPowered || !column) return;
    TphRow rows[26];
    if (s_bHaveStopTime)
        while ((uint32_t)(DWT->CYCCNT-s_u32StopCycle)<s_u32IdleCycles) {}
    uint32_t irq=__get_PRIMASK();
    __disable_irq();
    split_prepare(rows,column,0,25);
    __DMB();
    if (spray) split_spray(rows,26); else split_normal(rows,26);
    split_finish(irq);
    TPH_Column_Cooldown();
}
void TPH_FireOneColumn(const uint8_t *column) { split_full(column,false); }
void TPH_FireOneColumn_Prespray(const uint8_t *column) { split_full(column,true); }
bool TPH_PreparePresprayShort(const uint8_t *col, unsigned first, unsigned count)
{
    short_count=0;
    if (!split_ok || !s_bHeadPowered || !col || !count || first>=25 ||
        count>PL_PRESPRAY_SHORT_ADDRESSES || count>25U-first) return false;
    split_prepare(short_rows,col,first,count);
    short_count=count+1;
    return true;
}
bool TPH_FirePresprayShort(uint32_t earliest, uint32_t latest, uint32_t *started)
{
    if (!split_ok || !s_bHeadPowered || !short_count || !started) return false;
    uint32_t irq=__get_PRIMASK();
    __disable_irq();
    __DMB();
    uint32_t now;
    do { now=DWT->CYCCNT; } while ((int32_t)(now-earliest)<0);
    if ((int32_t)(now-latest)>0) { __set_PRIMASK(irq); return false; }
    *started=now;
    split_spray(short_rows,short_count);
    split_finish(irq);
    return true;
}
