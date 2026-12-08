#include "generic/bits.h"
#include <inttypes.h>

#include <bcm2835/arch.h>
#include <bcm2835/platform.h>
#include <generic/assert.h>
#include <bcm2835/ptags.h>

#include <bcm2835/dma/private.h>
#include <bcm2835/dma/emit.h>
#include <bcm2835/dma/arith.h>
#include <bcm2835/dma/rv_emu.h>

#include <generic/math.h>
#include <generic/printf.h>




arena ARENA;
uint64_t OVERHEAD;




static inline void
channeldump(void)
{
  dmakit_dump_channel_reservations();
  // uint16_t chanmask;
  // int i;

  // chanmask = ptag_get_dma_channel_mask();
  // printf("Channel mask: %08x\n", chanmask);
  // printf("Available DMA channels:");
  // for (i = 0; i < 16; i++)
  //   if (chanmask & (1 << i))
  //     printf(" \x1b[1m\x1b[32m[%d]\x1b[0m", i);
  //   else
  //     printf(" %d", i);
  // printf("\n\n");
}


void
DoTheThing(uint64_t *times, int kchan, int nsamp)
{
  printf("doing %d runs with %d channels active:\n", nsamp, kchan);
  for (int i = 0; i < nsamp; i++) {
    uint64_t start = systmr_read_raw(), end;
    dsb();
    memcpy((void *)0x1400'0000, (void *)0x1500'0000, 0x100'0000);
    dsb();
    end = systmr_read_raw();
    times[i] = end - start;
    printf("\t%lldus\n", times[i]);
  }
  printf("%d channels active: memcpy() ran in %fus stdev=%fus\n",
         kchan,
         meanlf(times, nsamp),
         stdevlf(times, nsamp));
}


void
main()
{
  gpio_pin_set_function(14, FSEL_ALT5);
  gpio_pin_set_function(15, FSEL_ALT5);
  aux_uart_init(1152000);
  systmr_delay_ms(1000);
  printf(__FILE__ ": starting\n");

  pmu_enable();

  dmakit_init_channels();

  dmakit_dump_channel_reservations();
  printf("\n");

  HYPER = (void *)0x10000000;
  QHAT = (void *)0x1100'0000;
  RHAT = (void *)0x1200'0000;
  volatile uint8_t *ARENA_BACKING = (void *)0x1300'0000;
  enum
  {
    ARENA_SIZE = 1 << 24,
  };
  ARENA = (arena){
    .start = (void *)ARENA_BACKING,
    .p = (void *)ARENA_BACKING,
    .end = (void *)ARENA_BACKING + (ARENA_SIZE),
    .util = 0,
  };

  uint64_t init_start = systmr_read_raw(), init_end;
  run_initializers();
  init_end = systmr_read_raw();
  printf("initializers ran in %lldμs\n", init_end - init_start);

  enum
  {
    BLOCK_CNT = 1 << 19,
  };
  static cblk blocks[BLOCK_CNT];
  emit_ctx ctx[1] = { { .base = blocks, .p = blocks, .cap = BLOCK_CNT } };

  enum
  {
    NEMU = 4,
  };
  volatile RVState states[NEMU];

  uint8_t *guest = (void *)0x1800'0000;
  ptrdiff_t guest_step = 0x1000;

  // TEST 1: CPU PERFORMANCE UNDER LOAD

  static const uint32_t program[] = {
    // 00: addi x1, x1, 8
    // 04: sll x1, x1, 1
    // 08: mul x1, x1, x1
    // 0c: wfi
    // 10: j 0

    0x00808093, 0x00109093, 0x021080b3, 0x10500073, 0xff1ff06f,
  };


  printf("DMA Enable Mask: %08x\n", *(volatile uint32_t *)0x2000'7ff0);

  for (int i = 0; i < 16; i++)
    printf("channel %d: cs=%08x\n", i, __dma_channel(i)->cs);

  printf("IGNORE:");
  uint64_t ignore[16];
  DoTheThing(ignore, 0, 16);

  printf("\n\n------------ RUNNING ------------\n\n\n");

  enum {
    CPU_MEMCPY_SAMPLES = 16,
    DMA_MULTCH_SAMPLES = 16,
    DMA_MULTCH_WAIT = 100'000, // 100ms
  };
    
  uint64_t cpu_memcpy_durations[NEMU][CPU_MEMCPY_SAMPLES] = {};
  
  uint64_t dma_cycle_counts[DMA_MULTCH_SAMPLES][NEMU][NEMU] = {};

  uint64_t dma_duration_with_cpu[DMA_MULTCH_SAMPLES][NEMU] = {};
  uint64_t dma_cycle_counts_with_cpu[DMA_MULTCH_SAMPLES][NEMU][NEMU] = {};

  DoTheThing(cpu_memcpy_durations[0], 0, CPU_MEMCPY_SAMPLES);

  for (int i = 0; i < NEMU; i++) {
    cblk *entry = Here(ctx);
    riscv_build_emulator(&states[i], ctx);

    memset((void *)&states[i], 0, offsetof(RVState, CSR_SRC_MAP));
    uint8_t *this_guest = guest + i * guest_step;
    memcpy(this_guest, program, sizeof program);

    states[i].PC = bus(this_guest)._0;
    states[i].PRIV = 3;
    states[i].AMO_RESERVED = 0xffff'ffff;
    states[i].MTIMECMP64 = UINT64_MAX;
    states[i].MARK = 0;

    struct dmakit_reservation rsv;
    char myname[128];
    sprintf(myname, "EMU", rsv.chan);
    assert(dmakit_channel_acquire(&rsv, false, myname));
    // channeldump();
    // printf("launching EMU-%d\n", rsv.chan);
    dmakit_launch(rsv, entry);

    systmr_delay_ms(100);

    // Measure effect on CPU when CPU is doing memory-intensive work at different levels of DMA
    // utilization.
    DoTheThing(cpu_memcpy_durations[i], i + 1, CPU_MEMCPY_SAMPLES);

    // Measure effect on DMA performance when at different levels of DMA utilization.
    for(int j = 0;j < DMA_MULTCH_SAMPLES;j++) {
      uint64_t start_cnts[i+1], end_cnts[i+1];

      for(int k = 0;k <= i;k++)
        start_cnts[k] = states[k].CYCLE64;
      dsb();
      systmr_delay_us(DMA_MULTCH_WAIT);
      dsb();
      for(int k = 0;k <= i;k++)
        end_cnts[k] = states[k].CYCLE64;
      dsb();
      for(int k = 0;k <= i;k++)
        dma_cycle_counts[j][i][k] = end_cnts[k] - start_cnts[k];
    }

    // Measure effect on DMA performance when at different levels of DMA utilization, with the CPU
    // running memory-intensive work in the background.
    for(int j = 0;j < DMA_MULTCH_SAMPLES;j++) {
      uint64_t start_cnts[i+1], end_cnts[i+1];

      for(int k = 0;k <= i;k++)
        start_cnts[k] = states[k].CYCLE64;
      dsb();
      uint64_t memcpy_start = systmr_read_raw();
      memcpy((void *)0x1400'0000, (void *)0x1500'0000, 0x100'0000);
      dma_duration_with_cpu[j][i] = systmr_read_raw() - memcpy_start;
      dsb();
      for(int k = 0;k <= i;k++)
        end_cnts[k] = states[k].CYCLE64;
      dsb();
      for(int k = 0;k <= i;k++)
        dma_cycle_counts_with_cpu[j][i][k] = end_cnts[k] - start_cnts[k];
    }
  }

  printf("\n=== CPU MEMCPY SPEED WITH k CHANNELS RUNNING ===\n");
  printf("Run #");
  for(int i = 0;i<NEMU;i++)
    printf("\t%d CHAN", i);
  printf("\n");
  for(int j = 0;j<CPU_MEMCPY_SAMPLES;j++) {
    printf("%i", j);
    for(int i =0;i<NEMU;i++)
      printf("\t%lld", cpu_memcpy_durations[i][j]);
    printf("\n");
  }

  printf("\n=== DMA k CHANNELS PARALLELISM BENCH ===\n");
  printf("Run #");
  for(int i = 0;i < NEMU;i++)
    for(int j = 0;j < NEMU;j++)
      printf("\t(%d,%d)", i, j);
  printf("\n");
  for(int i = 0;i < DMA_MULTCH_SAMPLES;i++) {
    printf("%d", i);
    for(int j = 0;j < NEMU;j++)
      for(int k = 0;k < NEMU;k++)
        printf("\t%lld", dma_cycle_counts[i][j][k]);
    printf("\n");
  }

  printf("\n=== DMA k CHANNELS CONTENDED PARALLELISM BENCH ===\n");
  printf("Run #");
  for(int i = 0;i < NEMU;i++) {
    printf("\tTime %d", i);
    for(int j = 0;j < NEMU;j++)
      printf("\t(%d,%d)", i, j);
  }
  printf("\n");
  for(int i = 0;i < DMA_MULTCH_SAMPLES;i++) {
    printf("%d", i);
    for(int j = 0;j < NEMU;j++) {
      printf("\t%lld", dma_duration_with_cpu[i][j]);
      for(int k = 0;k < NEMU;k++)
        printf("\t%lld", dma_cycle_counts_with_cpu[i][j][k]);
    }
    printf("\n");
  }
  
  printf("\nFinished.\n");
  aux_uart_flush_tx_fifo();
}
