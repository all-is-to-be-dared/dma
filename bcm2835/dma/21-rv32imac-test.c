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

double
meanlf(const uint64_t *d, size_t n)
{
  uint64_t tot;
  size_t i;

  if (!n)
    return 0.;

  tot = 0;
  for (i = 0; i < n; i++)
    tot += d[i];
  return (double)tot / (double)n;
}
double
stdevlf(const uint64_t *d, size_t n)
{
  double mean;
  uint64_t acc;
  size_t i;

  if (!n)
    return 0;

  mean = meanlf(d, n);

  acc = 0;
  for (i = 0; i < n; i++)
    acc += d[i] * d[i];

  return __builtin_sqrt((double)acc / (double)n - mean * mean);
}

arena ARENA;
uint64_t OVERHEAD;

cblk *RVT_RVVM_ENTRY;
uint64_t RVT_TIMEOUT;




enum rvt_result {
  RVT_Pass = 0,
  RVT_Fail = 1,
  RVT_Timeout = 2,
};




// riscv-tests




#include "rv32_imac_zicsr_zifencei_tests.inc"

enum rvt_result
run_riscv_test(const uint8_t *prog, size_t proglen, const char *name, struct dmakit_reservation rsv)
{
  assert(0 == (3 & (uintptr_t)prog));
  assert(proglen % 4 == 0);
  struct dma_run_info runinfo;
  enum
  {
    GUEST_START = 0x0800'0000,
  };
  uint8_t *guest = (void *)GUEST_START;
  memset(guest, 0, 1 << 20);
  memcpy(guest, prog, proglen);
  memset((void *)RV, 0, sizeof *RV);




  RV->PC = bus(guest)._0;
  RV->PRIV = 3;
  RV->AMO_RESERVED = 0xffff'ffff;
  RV->MTIMECMP64 = UINT64_MAX;
  mark = 0;




  runinfo = dmakit_timed_run(rsv, RVT_RVVM_ENTRY, RVT_TIMEOUT);
  uint64_t rtns = dma_run_info_get_time_ns(runinfo) - OVERHEAD;
  double khz = (double)RV->CYCLE64 * 1'000'000 / (double)rtns;

  uint32_t gp = RV->REGS[3];
  bool ok = RV->EMU_STATE == EMU_STATE_DONE && gp == 1;
  bool timed_out = (bool) (runinfo.status & DMA_TIMED_OUT);
  bool error_free = !(runinfo.status & DMA_ERROR_ANY);
  printf("%-30s %llu/%lluns (%.3fkHz) %s%s", name, RV->CYCLE64, rtns, khz, timed_out ? "TIMEOUT" : ok ? "OK" : "FAIL", error_free ? "" : " +ERROR");
  if(!ok)
    printf(" gp=%08x case=%u pc=%08x mcause=%08x mepc=%08x mtval=%08x mark=%u sta=%x",
       gp, gp >> 1, RV->PC, RV->MCAUSE, RV->MEPC, RV->MTVAL, mark, runinfo.status);
  printf("\n");

  return ok ? RVT_Pass : timed_out ? RVT_Timeout : RVT_Fail;
}

void run_riscv_tests(struct dmakit_reservation rsv)
{
  int test_count, results[3];
  test_count = 0;
  memset(results, 0, sizeof results);

#define RUN_RISCV_TEST(x, y) test_count++;results[run_riscv_test(x, sizeof x, y, rsv)]++;
  RVTESTS_FOREACH(RUN_RISCV_TEST);
#undef RUN_RISCV_TEST

  printf("\n");
  printf("\n");
  printf("====\n");
  printf("==== REPORT: riscv-tests\n");
  printf("====\n");
  printf("==== REPORT: \x1b[32mPASSED\x1b[0m %d/%d\n", results[RVT_Pass], test_count);
  printf("==== REPORT: \x1b[31mFAILED\x1b[0m %d/%d\n", results[RVT_Fail], test_count);
  printf("==== REPORT: \x1b[33mTIMED OUT\x1b[0m %d/%d\n", results[RVT_Timeout], test_count);
  printf("====\n");
  printf("\n");
  printf("\n");
}
#undef RVTESTS_FOREACH
#undef RVTESTS_COUNT




#include "rv32_imac_zicsr_zifencei_arch_tests.inc"

enum rvt_result
run_riscv_arch_test(const uint8_t *prog, size_t proglen, const char *name, struct dmakit_reservation rsv)
{
  assert(0 == (3 & (uintptr_t)prog));
  assert(proglen % 4 == 0);
  struct dma_run_info runinfo;
  enum
  {
    GUEST_START = 0x0800'0000,
    GUEST_OUT_LEN = 0x080F'0000,
    GUEST_OUT_BUF = 0x080F'0004,
  };
  uint8_t *guest = (void *)GUEST_START;
  memset(guest, 0, 1 << 20);
  memcpy(guest, prog, proglen);
  memset((void *)RV, 0, sizeof *RV);
  volatile uint32_t *guest_out_len = (uint32_t*)GUEST_OUT_LEN;
  volatile char *guest_out_buf = (char*)GUEST_OUT_BUF;




  RV->PC = bus(guest)._0;
  RV->PRIV = 3;
  RV->AMO_RESERVED = 0xffff'ffff;
  RV->MTIMECMP64 = UINT64_MAX;
  mark = 0;




  runinfo = dmakit_timed_run(rsv, RVT_RVVM_ENTRY, RVT_TIMEOUT);
  uint64_t rtns = dma_run_info_get_time_ns(runinfo) - OVERHEAD;
  double khz = (double)RV->CYCLE64 * 1'000'000 / (double)rtns;

  uint32_t gp = RV->REGS[3];
  bool ok = RV->EMU_STATE == EMU_STATE_DONE && gp == 1;
  bool timed_out = (bool) (runinfo.status & DMA_TIMED_OUT);
  bool error_free = !(runinfo.status & DMA_ERROR_ANY);
  printf("%-30s %llu/%lluns (%.3fkHz) %s%s", name, RV->CYCLE64, rtns, khz, timed_out ? "TIMEOUT" : ok ? "OK" : "FAIL", error_free ? "" : " +ERROR");
  if(!ok)
    printf(" gp=%08x pc=%08x mcause=%08x mepc=%08x mtval=%08x mark=%u sta=%x msg:%d:%.*s",
       gp, RV->PC, RV->MCAUSE, RV->MEPC, RV->MTVAL, mark, runinfo.status,
       *guest_out_len,
       0,// *guest_out_len,
       guest_out_buf
     );
  printf("\n");

  return ok ? RVT_Pass : timed_out ? RVT_Timeout : RVT_Fail;
}

void run_riscv_arch_tests(struct dmakit_reservation rsv)
{
  int test_count, results[3];
  test_count = 0;
  memset(results, 0, sizeof results);

#define RUN_RISCV_ARCH_TEST(x,y) test_count++;results[run_riscv_arch_test(x,sizeof x, y, rsv)]++;
  RVTESTS_FOREACH(RUN_RISCV_ARCH_TEST);
#undef RUN_RISCV_ARCH_TEST

    printf("\n");
  printf("\n");
  printf("====\n");
  printf("==== REPORT: riscv-arch-tests\n");
  printf("====\n");
  printf("==== REPORT: \x1b[32mPASSED\x1b[0m %d/%d\n", results[RVT_Pass], test_count);
  printf("==== REPORT: \x1b[31mFAILED\x1b[0m %d/%d\n", results[RVT_Fail], test_count);
  printf("==== REPORT: \x1b[33mTIMED OUT\x1b[0m %d/%d\n", results[RVT_Timeout], test_count);
  printf("====\n");
  printf("\n");
  printf("\n");
}
#undef RUN_RISCV_ARCH_TEST
#undef RVTESTS_FOREACH
#undef RVTESTS_COUNT




void
main(void)
{
  struct ptag_mem_region arm_mem, vc_mem;
  uint32_t i;
  uint16_t chanmask;

  gpio_pin_set_function(14, FSEL_ALT5);
  gpio_pin_set_function(15, FSEL_ALT5);

  aux_uart_init(1152000);

  systmr_delay_ms(1000);
  printf(__FILE__ ": starting\n");

  arm_mem = ptag_get_arm_memory();
  vc_mem = ptag_get_vc_memory();

  printf("Memory regions:\n");
  printf("\t\x1b[3mName\tBase    \tSize    \x1b[0m\n");
  printf("\tARM\t%08x\t%08x\n", arm_mem.base, arm_mem.size);
  printf("\tVC\t%08x\t%08x\n", vc_mem.base, vc_mem.size);
  printf("\n");

  chanmask = ptag_get_dma_channel_mask();
  printf("Channel mask: %08x\n", chanmask);
  printf("Available DMA channels:");
  for (i = 0; i < 16; i++)
    if (chanmask & (1 << i))
      printf(" \x1b[1m\x1b[32m[%d]\x1b[0m", i);
    else
      printf(" %d", i);
  printf("\n\n");

  HYPER = (void *)0x10000000;
  QHAT = HYPER + (1 << 24);
  RHAT = QHAT + (1 << 24);
  volatile uint8_t *ARENA_BACKING = RHAT + (1 << 24);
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

  dmakit_init_channels();
  struct dmakit_reservation rsv;

  pmu_enable(); // enable cycle_count_read/write

  assert(dmakit_channel_acquire(&rsv, false, "ArithTest")); // Reserve a channel and dump RSVs
  dmakit_dump_channel_reservations();
  printf("\n");

  uint32_t init_start = cycle_count_read(), init_end;
  run_initializers(); // run all the magic INITIALIZERs
  init_end = cycle_count_read();
  printf("initializers ran in %dcy\n", init_end - init_start);

  // --- THING ---

  enum
  {
    BLOCK_CNT = 1 << 17,
  };
  static cblk blocks[BLOCK_CNT];
  emit_ctx ctx = { .base = blocks, .p = blocks, .cap = BLOCK_CNT };

  OVERHEAD = dma_get_launch_overhead(&ctx, rsv);

  printf("Basal overhead (1xDST_IGN): %lldns\n", OVERHEAD);

  RVT_RVVM_ENTRY = Here(&ctx);
  riscv_build_emulator(&ctx);

  RVT_TIMEOUT = 1'000'000; // 1sec
  run_riscv_tests(rsv);

  RVT_TIMEOUT = 2'000'000; // 10sec
  run_riscv_arch_tests(rsv);

  printf("Finished.\n");

  aux_uart_flush_tx_fifo();
}
