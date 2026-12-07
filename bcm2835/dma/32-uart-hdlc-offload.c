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

#define CACHE_ALIGN alignas(32)

typedef struct
{
  uint8_t alignas(256) data[256];
} FrameBuf;

typedef struct
{
  FrameBuf alignas(1 << 16) buffers[256];
  uint8_t alignas(1 << 8) lens[256];

  CACHE_ALIGN
  volatile FrameBuf *volatile h_dma;
  volatile uint8_t *volatile bp_dma;

  CACHE_ALIGN
  volatile FrameBuf *volatile t_cpu;
} SimpleRingBuf;

cblk *
build_offload(emit_ctx *ctx, volatile SimpleRingBuf *ring, uint8_t *escapes, size_t escape_cnt)
{
  cblk *start;

  SkipToAlign(ctx, 256, false);
  busad $10 = Label(ctx);
  start = Here(ctx);
  // this is the INITIAL state in the FSM
  //  if RXFE -> loop to $10
  //  if DR!=0x7e -> loop to $10
  //  if (h_dma+1)==t_cpu (mod 256) -> loop to $10
  //  otherwise, load h_dma and pb_dma:=h_dma and go to $20
  static volatile uint8_t alignas(256) table_rxfe[256];
  for (int i = 0; i < 256; i++)
    table_rxfe[i] = (i & PL011_UART_FR_RXFE) ? 0 : 96;
  static volatile uint8_t alignas(256) table_inc1_mod256[256];
  for (int i = 0; i < 256; i++)
    table_inc1_mod256[i] = (i + 1) % 256;
  cblk *_hdma_loader;
  {
    Emit(ctx, bus_rel_fld($10, +1, FLD_SRC, 0), bus(&pl011_uart->fr), 1); // +0
    Emit(ctx, bus_rel_fld($10, +2, FLD_NXT, 0), bus(table_rxfe), 1);      // +32

    static volatile uint8_t alignas(256) table_dr[256];
    for (int i = 0; i < 256; i++)
      table_dr[i] = (i == 0x7e) ? 192 : 0;
    EmitStrided(ctx,
                bus_rel_fld($10, +5, FLD_SRC, 0),
                bus_(&ring->h_dma, 1),
                2,
                1,
                0,
                (uintptr_t)&ring->t_cpu - (uintptr_t)&ring->h_dma - 1);   // +64
    Emit(ctx, bus_rel_fld($10, +4, FLD_SRC, 0), bus(&pl011_uart->dr), 1); // +96
    Emit(ctx, bus_rel_fld($10, +5, FLD_NXT, 0), bus(table_dr), 1);        // +128

    static volatile uint8_t alignas(1 << 16) table_bufavail[1 << 16];
    for (int i = 0; i < 256; i++)
      for (int j = 0; j < 256; j++)
        table_bufavail[i << 8 | j] = ((j + 1) & 0xff) == i ? 0 : 224;
    // note that there's a couple places that jump to this; its FLD_NXT is correct, but only because
    // when coming from $20 or $30, it is necessarily the case that at some point in the past
    // $10+128 wrote 192 to the low byte of $10+160's FLD_NXT, and control will not have returned
    // to $10 proper since. Hence, jumps to $10+160 are in fact correct.
    Emit(ctx, bus_rel_fld($10, +6, FLD_NXT, 0), bus(table_bufavail), 1); // +160

    _hdma_loader = Emit(ctx, bus_null(), bus_(&ring->h_dma, 1), 1); // +192
    Emit(ctx, bus(&ring->bp_dma), bus(&ring->h_dma), 4);            // +224
  }

  busad $20 = Label(ctx);
  uint32_t volatile *_7d;
  busad $emit;
  {
    assert($20._0 % 256 == 0);

    Emit(ctx, bus_rel_fld($20, +1, FLD_SRC, 0), bus(&pl011_uart->fr), 1); // +0
    Emit(ctx, bus_rel_fld($20, +2, FLD_NXT, 0), bus(table_rxfe), 1);      // +32

    static volatile uint8_t alignas(256) remapper[256];
    for (int i = 0; i < 256; i++)
      if (i == 0x7e)
        remapper[i] = 4;
      else if (i == 0x7d)
        remapper[i] = 8;
      else
        remapper[i] = 12;
    for (int i = 0; i < escape_cnt; i++)
      remapper[escapes[i]] = 0;

    static volatile uint32_t alignas(256) dr_dispatch[4];
    dr_dispatch[0] = $20._0;
    _7d = &dr_dispatch[2];

    // write to ring->buffers:0
    cblk *_emit_bpdma_loader = Emit(ctx, bus_null(), bus(&ring->bp_dma), 1); // RXFE dispatch
    Emit(ctx, bus_rel_fld($20, +4, FLD_SRC, 0), bus(&pl011_uart->dr), 1);
    Emit(ctx, bus_rel_fld($20, +5, FLD_SRC, 0), bus(remapper), 1);
    Emit(ctx, bus_rel_fld($20, +6, FLD_NXT, 0), bus(dr_dispatch), 4);
    // write to 7e_valid's bufempty
    cblk *_7e_bpdma_loader = Emit(ctx, bus_null(), bus(&ring->bp_dma), 1);


    SkipToAlign(ctx, 256, false);

    // if dr==0x7e, then if bp_dma==h_dma, do ABORT
    // else increment h_dma:+1 and go to $20
    busad $7e_valid = Label(ctx);
    dr_dispatch[1] = $7e_valid._0;
    static volatile uint8_t alignas(256) table_bufempty[256];
    for (int i = 0; i < 256; i++)
      table_bufempty[i] = i ? 64 : 192;
    _7e_bpdma_loader->dst_addr = bus_rel_fld($7e_valid, +0, FLD_SRC, 0);
    Emit(ctx, bus_rel_fld($7e_valid, +1, FLD_NXT, 0), bus(table_bufempty), 1);   // +0
    Emit(ctx, bus_rel_fld($7e_valid, +4, FLD_SRC, 0), bus_(&ring->h_dma, 1), 1); // +32
    Emit(ctx, bus_rel_fld($7e_valid, +3, FLD_DST, 0), bus_(&ring->h_dma, 1), 1); // +64
    Emit(ctx, bus(ring->lens), bus(&ring->bp_dma), 1);                           // +96
    Emit(ctx, bus_(&ring->h_dma, 1), bus(table_inc1_mod256), 1);                 // +128
    EmitStrided(ctx,
                bus_rel_fld($10, +5, FLD_SRC, 0),
                bus_(&ring->h_dma, 1),
                2,
                1,
                0,                                                      //
                (uintptr_t)&ring->t_cpu - (uintptr_t)&ring->h_dma - 1); // +160
    Branch(ctx, bus_rel_cb($10, +5));
    Emit(ctx, bus_null(), bus_null(), 0); // +192
    Branch(ctx, $20);




    SkipToAlign(ctx, 256, false);
    // buffers[h_dma:+1, bp_dma:+0] <- dr
    // bp_dma++
    // if bp_dma = 0, do ABORT
    // else go to $20
    $emit = Label(ctx);
    dr_dispatch[3] = $emit._0;
    static volatile uint8_t alignas(256) table_bufempty_2[256];
    for (int i = 0; i < 256; i++)
      table_bufempty_2[i] = (i != 255) ? 160 : 192;
    _hdma_loader->dst_addr = bus_rel_fld(Label(ctx), +0, FLD_DST, 1);
    _emit_bpdma_loader->dst_addr = bus_rel_fld(Label(ctx), +0, FLD_DST, 0);
    Emit(ctx, bus(ring->buffers), bus_rel_fld($20, +4, FLD_SRC, 0), 1);      // +0
    Emit(ctx, bus_rel_fld($emit, +3, FLD_SRC, 0), bus(&ring->bp_dma), 1);    // +32
    Emit(ctx, bus_rel_fld($emit, +4, FLD_SRC, 0), bus(&ring->bp_dma), 1);    // +64
    Emit(ctx, bus_rel_fld($emit, +4, FLD_NXT, 0), bus(table_bufempty_2), 1); // +96
    Emit(ctx, bus(&ring->bp_dma), bus(table_inc1_mod256), 1);                // +128
    Emit(ctx, bus_null(), bus_null(), 0);                                    // +160
    Branch(ctx, $20);
    Emit(ctx, bus_null(), bus_null(), 0); // +192
    Branch(ctx, $10);
  }




  SkipToAlign(ctx, 256, false);
  busad $30 = Label(ctx);
  *_7d = $30._0;
  {
    Emit(ctx, bus_rel_fld($30, +1, FLD_SRC, 0), bus(&pl011_uart->fr), 1); // +0
    Emit(ctx, bus_rel_fld($30, +2, FLD_NXT, 0), bus(table_rxfe), 1);      // +32

    static volatile uint8_t alignas(256) table_dr[256];
    for (int i = 0; i < 256; i++) {
      if (i == 0x7e)
        table_dr[i] = 192; // ABORT
      else
        table_dr[i] = 224; // EMIT
    }
    for (int i = 0; i < escape_cnt; i++)
      table_dr[escapes[i]] = 0;

    Emit(ctx, bus_null(), bus_null(), 0);                                         // +64
    Emit(ctx, bus_rel_fld($30, +4, FLD_SRC, 0), bus(&pl011_uart->dr), 1);         // +96
    Emit(ctx, bus_rel_fld($30, +5, FLD_NXT, 0), bus(table_dr), 1);                // +128
    cblk *_emit_xor = Emit(ctx, bus_null(), bus_rel_fld($30, +4, FLD_SRC, 0), 1); // +160

    Emit(ctx, bus_null(), bus_null(), 0); // +192
    Branch(ctx, bus_rel_cb($10, +7));

    // emit ^ 0x20
    busad $emit_xor = Label(ctx);
    static volatile uint8_t alignas(256) table_xor0x20[256];
    for (int i = 0; i < 256; i++)
      table_xor0x20[i] = i ^ 0x20;
    _emit_xor->dst_addr = bus_rel_fld($emit_xor, +0, FLD_SRC, 0);
    Emit(ctx, bus_rel_fld($20, +4, FLD_SRC, 0), bus(table_xor0x20), 1); // +224
    Branch(ctx, $emit);
  }

  return start;
}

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

  enum
  {
    UART_OVER = 4,
  };
  uint32_t uart_min_clock, uart_max_clock;
  ptag_get_clock_rate_limits(PCID_UART, &uart_min_clock, &uart_max_clock);
  printf("uart clock limits: min=%dHz max=%dHz\n", uart_min_clock, uart_max_clock);
  ptag_set_clock_rate(PCID_UART, UART_OVER * 48'000'000);
  printf("new uart clock rate: %dHz (nominal) %dHz (measured)\n",
         ptag_get_nominal_clock_rate(PCID_UART),
         ptag_get_measured_clock_rate(PCID_UART));

  // uint32_t baud = UART_OVER * 3'000'000;
  uint32_t baud = 9'800'000;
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

  volatile SimpleRingBuf ringbuf = {};
  ringbuf.h_dma = ringbuf.buffers;
  ringbuf.t_cpu = ringbuf.buffers;
  ringbuf.bp_dma = ringbuf.h_dma->data;
  memset((void *)ringbuf.lens, 0, 256);
  memset((void *)ringbuf.buffers, 0, 1 << 16);
  uint8_t escapes[] = {
    0,
  };
  cblk *prog = build_offload(ctx, &ringbuf, escapes, _Countof(escapes));
  printf("prog = %p\n", prog);
  dmakit_launch(rsv, prog);

  printf("launching!\n");

  dsb();

  uint32_t recvd = 0, sent = 0;
  enum
  {
    NPAK = 255,
    NPAK_FAST = 100'000
  };

  uint32_t seq = 0;

  // basic idea:
  //  1. check correctness by feeding known sequence that tests the state machine
  //  2. ... and see if it can keep up

  // const uint8_t OUT[] = {
  //   0x7e, 0x00, 0x01, 0x02, 0x03, 0x04, 0x7d, 0x5e, 0x7e, 0x7e, 0x05, 0x06, 0x7d, 0x7e,
  // };
  // const uint8_t EXP[] = {
  //   0x01, 0x02, 0x03, 0x04, 0x7e,
  // };

  // Pathological worst case in terms of wire bytes / second
  const uint8_t OUT[] = {
    0x7e, 0x01
  };
  const uint8_t EXP[] = {
    0x01,
  };

  printf("Checking correctness... ");
  dsb();
  while (sent < NPAK) {
    while (pl011_uart->fr & PL011_UART_FR_TXFF)
      ;
    pl011_uart->dr = OUT[seq++ % sizeof OUT];
    if ((seq % sizeof OUT) == 0)
      sent++;
    assert(!(pl011_uart->rsrecr & (PL011_UART_G_OE >> 8)), "after %d sent\n", sent);
  }
  while(pl011_uart->fr & PL011_UART_FR_TXFF)
    ;
  pl011_uart->dr = 0x7e;
  dsb();

  while (recvd < NPAK) {
    // if (ringbuf.t_cpu != ringbuf.h_dma) {
    recvd++;

    uint8_t len = ringbuf.lens[0xff & ((uintptr_t)ringbuf.t_cpu >> 8)];
    // printf("t_cpu=%p len[x]=%hhu\n", ringbuf.t_cpu, len);
    // for (int i = 0; i < len; i++) {
    //   printf("%02hhx ", ringbuf.t_cpu->data[i]);
    // }
    // printf("\n");

    assert(len == sizeof EXP, "got length %d expected %d\n", len, sizeof EXP);
    assert(!memcmp((void *)ringbuf.t_cpu->data, EXP, sizeof EXP));

    ringbuf.t_cpu++;
    if (ringbuf.t_cpu == (ringbuf.buffers + 256))
      ringbuf.t_cpu = ringbuf.buffers;
    // }
  }
  printf("done\n");

  printf("Benching (%d)... ", NPAK_FAST);
  uint64_t start = systmr_read_raw(), end;
  recvd = sent = 0;
  while(recvd < NPAK_FAST) {
    dsb();
    while (pl011_uart->fr & PL011_UART_FR_TXFF)
      ;
    pl011_uart->dr = OUT[seq++ % sizeof OUT];
    dsb();
    // if ((seq % sizeof OUT) == 0)
    //   sent++;

    if (ringbuf.t_cpu != ringbuf.h_dma) {
      ringbuf.t_cpu++;
      if (ringbuf.t_cpu == (ringbuf.buffers + 256))
        ringbuf.t_cpu = ringbuf.buffers;
      recvd++;
    }
  }
  end = systmr_read_raw();

  printf("%d in %lldus (%fkpps, %fMB/s)\n",
         NPAK,
         end - start,
         (double)NPAK_FAST * 1000 / (double)(end - start),
         (double)NPAK_FAST * sizeof(OUT) / (double)(end - start));

  dsb();

done:
  printf("\nFinished.\n");
  aux_uart_flush_tx_fifo();
}
