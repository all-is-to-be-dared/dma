#include <inttypes.h>

#include <bcm2835/arch.h>
#include <bcm2835/platform.h>
#include <bcm2835/ptags.h>

#include <bcm2835/dma/private.h>
#include <bcm2835/dma/emit.h>
#include <bcm2835/dma/arith.h>
// #include <bcm2835/dma/rv_emu.h>

#include <generic/assert.h>
#include <generic/math.h>
#include <generic/printf.h>

arena ARENA;




// // Test whether advanced DMA tr1xx actually works
// void
// test_dmamod(emit_ctx *ctx, enum dma_channel_no dmachanno, volatile uint32_t *result)
// {
//   static volatile uint32_t RES_TAKEN = 0x12345678;
//   static volatile uint32_t RES_MISS = 0x9abcdef0;
//   busad $0 = Label(ctx);
//   static volatile uint32_t AD;
//   AD = bus_rel_cb($0, +2)._0;
//   EmitWith(ctx, 1 << 3, bus(&__dma_channel(dmachanno)->_nextconbk), bus(&AD), 4);
//   Emit(ctx, bus(result), bus(&RES_MISS), 4);
//   End(ctx);
//   Emit(ctx, bus(result), bus(&RES_TAKEN), 4);
//   End(ctx);
// }




#define CACHE_ALIGN alignas(32)

typedef struct
{
  CACHE_ALIGN
  void *start, *end;
  size_t cap;

  CACHE_ALIGN
  volatile uint8_t *h_dma;

  CACHE_ALIGN
  volatile uint8_t *t_cpu;

  CACHE_ALIGN
  volatile uint32_t DROP;
} SimpleRingBuf;

// Artificial FIFO with drop-on-overrun behavior.
cblk *
uart_simpleringbuf_make(emit_ctx *ctx,
                        SimpleRingBuf volatile *volatile ring,
                        enum dma_channel_no dmachan)
{
  // if not UARTRBR.RXFE,
  //   if h_dma != t_cpu (up to circularity)
  //     *h_dma = UARTDR (1)
  //     h_dma++ (up to circularity)
  //   else
  //     (void)UARTDR (4)
  //
  // if <size> = 0, then h_dma = t_cpu
  // if <size> = <truecap>, then h_dma + 1 = t_cpu (mod cap)

  static uint8_t alignas(256) table_rxfe_x64[256];
  for (int i = 0; i < 256; i++)
    table_rxfe_x64[i] = (i & PL011_UART_FR_RXFE) ? 0 : 96;
  static uint8_t alignas(256) table_inc_1[256];
  for (int i = 0; i < 256; i++)
    table_inc_1[i] = (i + 1) & 0xff;
  // TODO: Is there a way I can reduce memory usage of this?
  static uint8_t alignas(1 << 16) table_fullish[1 << 16];
  for (int i = 0; i < 256; i++)
    for (int j = 0; j < 256; j++)
      table_fullish[i << 8 | j] = ((j + 1) & 0xff) == i ? 160 : 192;

  SkipToAlign(ctx, 256, false);
  cblk *start = Here(ctx);
  busad $read = Label(ctx);
  Emit(ctx, bus_rel_fld($read, +1, FLD_SRC, 0), bus(&pl011_uart->fr), 1); // +0
  Emit(ctx, bus_rel_fld($read, +2, FLD_NXT, 0), bus(table_rxfe_x64), 1);  // +32

  // If h_dma + 1 != t_cpu (modulus)
  // For this particular case, we require cap=256, start&0xff=0
  assert(0 == (0xff & (uintptr_t)ring->start));
  assert(ring->end == ring->start + ring->cap);
  assert(256 == ring->cap);

  busad $poscheck = Label(ctx);
  EmitStrided(ctx,
              bus_rel_fld($poscheck, +1, FLD_SRC, 0),
              bus(&ring->h_dma),
              2,
              1,
              0,
              (uintptr_t)&ring->t_cpu - (uintptr_t)&ring->h_dma - 1);       // +64
  Emit(ctx, bus_rel_fld($poscheck, +2, FLD_NXT, 0), bus(table_fullish), 1); // +96
  busad $write = Label(ctx);
  EmitStridedWith(ctx,
                  TI_DST_INC | TI_2DMODE,
                  bus_rel_fld($write, +2, FLD_DST, 0),
                  // DST:0 to +32:SRC:0
                  bus(&ring->h_dma),
                  2,
                  1,
                  32 - 1 - offsetof(cblk, dst_addr) + offsetof(cblk, src_addr),
                  0);                                   // +128
  Emit(ctx, bus(&ring->DROP), bus(&pl011_uart->dr), 4); // +160
  Branch(ctx, $read);
  Emit(ctx, bus(ring->h_dma), bus(&pl011_uart->dr), 1); // +192
  [[maybe_unused]] busad $inc = Label(ctx);
  Emit(ctx, bus(&ring->h_dma), bus(table_inc_1), 1); // +224
  Branch(ctx, $read);
  return start;
}




// TODO: something like io_uring




void
main(void)
{
  gpio_pin_set_function(14, FSEL_ALT5);
  gpio_pin_set_function(15, FSEL_ALT5);
  aux_uart_init(1152000);
  systmr_delay_ms(1000);
  printf(__FILE__ ": starting\n");

  pmu_enable();

  dmakit_init_channels();
  struct dmakit_reservation rsv;

  assert(dmakit_channel_acquire(&rsv, false, "UartOffload"));
  dmakit_dump_channel_reservations();
  printf("\n");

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

  // uint64_t init_start = systmr_read_raw(), init_end;
  // run_initializers();
  // init_end = systmr_read_raw();
  // printf("initializers ran in %lldμs\n", init_end - init_start);

  enum
  {
    BLOCK_CNT = 1 << 8,
  };
  static cblk blocks[BLOCK_CNT];
  emit_ctx ctx[1] = { { .base = blocks, .p = blocks, .cap = BLOCK_CNT } };

  // // First: test that writing _nextconbk_ad actually works
  // {
  //   volatile uint32_t test_result = 0;
  //   cblk *prog = Here(ctx);
  //   test_dmamod(ctx, rsv.chan, &test_result);
  //   dmakit_timed_run(rsv, prog, 0);
  //   assert(test_result == 0x12345678,
  //          "DMA _nextconbk_ad write misbehaved (test result: %08x)\n",
  //          test_result);
  // }

  enum {
    UART_OVER = 5,
  };
  uint32_t uart_min_clock, uart_max_clock;
  ptag_get_clock_rate_limits(PCID_UART, &uart_min_clock, &uart_max_clock);
  printf("uart clock limits: min=%dHz max=%dHz\n", uart_min_clock, uart_max_clock);
  ptag_set_clock_rate(PCID_UART, UART_OVER * 48'000'000);
  printf("new uart clock rate: %dHz (nominal) %dHz (measured)\n",
         ptag_get_nominal_clock_rate(PCID_UART),
         ptag_get_measured_clock_rate(PCID_UART));

  uint32_t baud = UART_OVER * 3'000'000;
  uint32_t div = (4 * ptag_get_nominal_clock_rate(PCID_UART) + baud / 2) / baud;
  dsb();
  pl011_uart->cr = 0;
  assert(!((div >> 6) & 0xffff0000), "div=%08x\n", div);
  pl011_uart->ibrd = div >> 6;
  pl011_uart->fbrd = div & 63;
  pl011_uart->lcrh = PL011_UART_LCRH_WLEN_8 | PL011_UART_LCRH_FEN;
  pl011_uart->cr = PL011_UART_CR_UARTEN | PL011_UART_CR_TXE | PL011_UART_CR_RXE | PL011_UART_CR_LBE;
  pl011_uart->rsrecr = 0;
  dsb();
  systmr_delay_ms(1);
  dsb();

  while (!(pl011_uart->fr & PL011_UART_FR_RXFE))
    (void)pl011_uart->dr;

  {
    volatile uint8_t alignas(256) buf[256];
    volatile SimpleRingBuf ringbuf = {
      .start = (void *)buf,
      .end = (void *)buf + 256,
      .h_dma = buf,
      .t_cpu = buf,
      .cap = 256,
      .DROP = 0,
    };
    cblk *prog = uart_simpleringbuf_make(ctx, &ringbuf, rsv.chan);
    printf("prog = %p\n", prog);
    dmakit_launch(rsv, prog);

    printf("launching!\n");

    dsb();

    uint8_t s = 0;
    uint64_t start = systmr_read_raw(), end;
    uint32_t cnt = 0;
    enum
    {
      NCHAR = 1'000'000
    };

    while (cnt != NCHAR) {
      // 86.80[5]
      // if((systmr_read_raw() - tmr) < 87)
      //   continue;
      // tmr = systmr_read_raw();
      dsb();
      pl011_uart->dr = s;
      dsb();

      assert(!(pl011_uart->rsrecr & (PL011_UART_G_OE >> 8)));

      // advance t_cpu
      // while (ringbuf.t_cpu == ringbuf.h_dma) {
      // if (!dmakit_channel_is_active(rsv.chan) || !__dma_channel(rsv.chan)->conblk_ad._0) {
      //   printf("oof dead");
      //   goto done;
      // }
      // printf("%08x\n", __dma_channel(rsv.chan)->conblk_ad._0);
      // }


      assert(!ringbuf.DROP, "%08x after %d\n", ringbuf.DROP, cnt);

      // assert(*ringbuf.t_cpu == s, ":%d:%d\n", *ringbuf.t_cpu, s);
      if (ringbuf.t_cpu != ringbuf.h_dma) {
        cnt++;

        ringbuf.t_cpu++;
        if (ringbuf.t_cpu == ringbuf.end)
          ringbuf.t_cpu = ringbuf.start;
      }

      s++;
    }

    end = systmr_read_raw();
    printf("%d in %lldus (%fMHz)\n", NCHAR, end - start, (double)NCHAR / (double)(end - start));

    dsb();
  }

done:
  printf("\nFinished.\n");
  aux_uart_flush_tx_fifo();
}
