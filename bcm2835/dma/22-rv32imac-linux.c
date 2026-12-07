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

cblk *RVVM_ENTRY;




static const uint8_t alignas(4) LINUX[] = {
#embed "../../../dma-but-its-on-fire/dma-linux/images/emuc/dma-emuc.bin"
};

void
run_linux(const uint8_t *prog, size_t proglen, const char *name, struct dmakit_reservation rsv)
{
  assert(0 == (3 & (uintptr_t)prog));
  struct dma_run_info runinfo;
  enum
  {
    GUEST_START = 0x1800'0000,
  };
  uint8_t *guest = (void *)GUEST_START;
  memset(guest, 0, 1 << 24);
  printf("[6-rvimac-linux] zeroed [%p,%p)\n", guest, guest + (1<<24));
  memcpy(guest, prog, proglen);
  printf("[6-rvimac-linux] loaded kernel at %p\n", guest);
  memset((void *)RV, 0, sizeof *RV);

  printf("[6-rvimac-linux] launching\n");

  aux_uart_flush_tx_fifo();
  volatile uint32_t *pl011 = (uint32_t*)0x2020'1000;
  uint32_t baud = 115200;
  uint32_t div = (4 * 48'000'000 + baud / 2) / baud;
  enum {
    cr_uarten = 1<<0,
    cr_txe = 1<<8,
    cr_rxe=1<<9,
    lcrh_fen=1<<4,
    lcrh_wlen_8 = 3<<5,
  };
  unsigned cr_extra = 0;
  dsb();
  pl011[0x30/4] = 0;
  pl011[0x24/4] = div>>6;
  pl011[0x28/4] = div & 63;
  pl011[0x2c/4] = lcrh_wlen_8 | lcrh_fen;
  pl011[0x30/4] = cr_uarten | cr_txe | cr_rxe | cr_extra;
  dsb();
  systmr_delay_ms(1);
  dsb();

  // switch to UART0
  gpio_pin_set_function(14, FSEL_ALT0);
  gpio_pin_set_function(15, FSEL_ALT0);
  


  RV->PC = bus(guest)._0;
  RV->PRIV = 3;
  RV->AMO_RESERVED = 0xffff'ffff;
  RV->MTIMECMP64 = UINT64_MAX;
  mark = 0;




  runinfo = dmakit_timed_run(rsv, RVVM_ENTRY, 0);
  uint64_t rtns = dma_run_info_get_time_ns(runinfo) - OVERHEAD;
  double khz = (double)RV->CYCLE64 * 1'000'000. / (double)rtns;

  gpio_pin_set_function(14, FSEL_ALT5);
  gpio_pin_set_function(15, FSEL_ALT5);

  printf("\n\n\n\n\n\n\nLinux. %llu/%lluns (%.3fkHz)\n\n\n\n\n\n\n", RV->CYCLE64, rtns, khz);
}




void
main(void)
{
  struct ptag_mem_region arm_mem, vc_mem;
  uint32_t i;
  uint16_t chanmask;

  gpio_pin_set_function(14, FSEL_ALT5);
  gpio_pin_set_function(15, FSEL_ALT5);

  aux_uart_init(115200);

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

  RVVM_ENTRY = Here(&ctx);
  riscv_build_emulator(&ctx);

  run_linux(LINUX,_Countof(LINUX), "Linux", rsv);

  printf("Finished.\n");

  aux_uart_flush_tx_fifo();
}
