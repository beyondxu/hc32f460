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
#define SPLIT_SAMPLE(K, LOW, HIGH, BASE, EXTRA) do { \
    uint32_t pair = rows[r].s[K]; \
    CM_GPIO->PODRB = (uint16_t)pair; \
    CM_GPIO->PODRA = (uint16_t)(pair >> 16); \
    LOW(); \
    stamp[r][K][0] = DWT->CYCCNT; \
    __asm volatile (".rept " #BASE "\n nop\n .endr\n.rept " #EXTRA "\n nop\n .endr" ::: "memory"); \
    stamp[r][K][1] = DWT->CYCCNT; \
    HIGH(); \
} while (0)

/* Keep the 32 prespray NOPs within the four measured LOW windows,
 * eight each. The total LOW budget is selected separately per profile.
 * All candidates use static code; no live delay loops or runtime patching. */
#if PL_PRESPRAY_PAD_NOPS != 32
#error Revalidate prespray timing
#endif
typedef void (*Train)(const TphRow *, unsigned);
typedef struct { unsigned base; Train run; } Candidate;
static Train selected[2];
#define TRAIN(NAME, BASE, EXTRA) \
static __attribute__((section(".ramfunc"),noinline,aligned(4))) \
void NAME(const TphRow *rows, unsigned n) { \
    for (unsigned r=0; r<n; ++r) { \
        SPLIT_SAMPLE(0,S1_LOW,S1_HIGH,BASE,EXTRA); \
        SPLIT_SAMPLE(1,S2_LOW,S2_HIGH,BASE,EXTRA); \
        SPLIT_SAMPLE(2,S3_LOW,S3_HIGH,BASE,EXTRA); \
        SPLIT_SAMPLE(3,S4_LOW,S4_HIGH,BASE,EXTRA); \
    } \
}
#define OPTIONS(X) X(48,40) X(50,42) X(52,44) X(54,46) X(56,48) X(58,50) \
                   X(60,52) X(62,54) X(64,56) X(66,58) X(68,60) X(70,62) \
                   X(72,64) X(74,66) X(76,68) X(78,70) X(80,72)
#define DEF(A,B) TRAIN(normal_##A,A,0) TRAIN(spray_##B,B,8)
OPTIONS(DEF)
#define NORMAL(A,B) {A,normal_##A},
#define SPRAY(A,B) {B,spray_##B},
static const Candidate options[][17]={{OPTIONS(NORMAL)},{OPTIONS(SPRAY)}};
#undef NORMAL
#undef SPRAY
#undef DEF
#undef OPTIONS
#undef TRAIN
#undef SPLIT_SAMPLE

typedef struct { unsigned low, min, max; } Timing;
static Timing measure(Train run, const TphRow *rows, unsigned trials)
{
    Timing t={~0U,~0U,0};
    for (unsigned trial=0;trial<trials;++trial) {
        uint32_t irq=__get_PRIMASK();
        __disable_irq();
        run(rows,26);
        __DSB();
        __set_PRIMASK(irq);
        for (unsigned r=0;r<26;++r) for (unsigned k=0;k<4;++k) {
            unsigned low=stamp[r][k][1]-stamp[r][k][0];
            if (low<t.low) t.low=low;
            if (r) {
                unsigned dt=stamp[r][k][0]-stamp[r-1][k][0];
                if (dt<t.min) t.min=dt;
                if (dt>t.max) t.max=dt;
            }
        }
    }
    return t;
}
static bool valid(Timing t)
{
    return t.low>=76 && t.min>=304 && t.max<=440;
}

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
        const unsigned target=profile ? 420U : 400U;
        unsigned score=~0U,base=0,nearest=~0U;
        Timing best={0,0,0};
        selected[profile]=NULL;
        for (unsigned i=0;i<sizeof(options[0])/sizeof(options[0][0]);++i) {
            Candidate c=options[profile][i];
            Timing t=measure(c.run,rows,2);
            unsigned delta=t.max>target ? t.max-target : target-t.max;
            if (!selected[profile] && delta<nearest) {
                nearest=delta; best=t; base=c.base;
            }
            if (!valid(t)) continue;
            unsigned rank=delta+(t.max-t.min)+(t.low<78 ? 16U : 0U);
            if (rank>=score) continue;
            t=measure(c.run,rows,8);
            if (!valid(t)) continue;
            score=rank; best=t; base=c.base; selected[profile]=c.run;
        }
        printf("[HC32 D1_TIMING] spray=%u low_min=%u period=%u..%u cycles CE=0 base=%u pad_per_S=%u pass=%u\r\n",
               profile,best.low,best.min,best.max,base,profile?8U:0U,selected[profile]!=NULL);
        if (!selected[profile]) ok=false;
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
    selected[spray ? 1 : 0](rows,26);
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
    selected[1](short_rows,short_count);
    split_finish(irq);
    return true;
}
