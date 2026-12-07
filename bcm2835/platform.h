#pragma once

#include <stdint.h>
#include <stddef.h>
#include <pup/protocol.h>

#define CONCAT_IMPL(a, b) a##b
#define CONCAT(a, b) CONCAT_IMPL(a, b)
#define REG(off, ty, name)                                       \
  struct                                                         \
  {                                                              \
    uint32_t CONCAT(__pad, __COUNTER__)[off / sizeof(uint32_t)]; \
    ty name;                                                     \
  }
#define PAD(from, to) uint8_t CONCAT(__pad, __COUNTER__)[(to) - (from)]

volatile uint32_t typedef io32;

/*-------------------------------------------------------------------------------------------------
 * GENERAL
 */

enum
{
  SYSTMR_BASE = 0x2000'3000,
  DMA0_BASE = 0x2000'7000,
  MBOX_BASE = 0x2000'B880,
  PWRMAN_BASE = 0x2010'0000,
  GPIO_BASE = 0x2020'0000,
  PL011_UART_BASE = 0x20201000,
  AUX_BASE = 0x2021'5000,
  AUX_UART_BASE = 0x2021'5040,
  DMA15_BASE = 0x20e0'5000,
};

/*-------------------------------------------------------------------------------------------------
 * SYSTEM TIMER
 */

typedef struct
{
  io32 cs;
  io32 clo;
  io32 chi;
  io32 cmp[4];
} hw_systmr_t;
[[maybe_unused]]
static hw_systmr_t *const systmr = (hw_systmr_t *)SYSTMR_BASE;

uint64_t
systmr_read_raw(void);
void
systmr_delay_us(uint64_t us);
static inline void
systmr_delay_ms(uint32_t ms)
{
  systmr_delay_us(ms * 1000);
}

/*-------------------------------------------------------------------------------------------------
 * MAILBOX
 */

enum
{
  MBOX_FULL = (1 << 31),
  MBOX_EMPTY = (1 << 30),
};
typedef union
{
  REG(0x00, io32, read0);
  REG(0x18, io32, status0);
  REG(0x20, io32, write1);
  REG(0x28, io32, status1);
} hw_mbox_t;
[[maybe_unused]]
static hw_mbox_t *const mbox = (hw_mbox_t *)MBOX_BASE;


/*-------------------------------------------------------------------------------------------------
 * POWER MANAGEMENT
 */

enum
{
  PWRMAN_COOKIE = 0x5a00'0000,
  PWRMAN_RESET_FULL = (1 << 5),
};
typedef union
{
  REG(0x1C, io32, rstc);
  REG(0x24, io32, wdog);
} hw_pwrman_t;
[[maybe_unused]]
static hw_pwrman_t *const pwrman = (hw_pwrman_t *)PWRMAN_BASE;

[[noreturn]]
void
pwrman_reset(void);

/*-------------------------------------------------------------------------------------------------
 * GPIO
 */

typedef enum
{
  FSEL_INPT = 0,
  FSEL_OUTP = 1,
  FSEL_ALT0 = 4,
  FSEL_ALT1 = 5,
  FSEL_ALT2 = 6,
  FSEL_ALT3 = 7,
  FSEL_ALT4 = 3,
  FSEL_ALT5 = 2,
} fsel_t;
typedef union
{
  REG(0x00, io32, gpfsel[6]);
  REG(0x1C, io32, gpset[2]);
  REG(0x28, io32, gpclr[2]);
  REG(0x34, io32, gplev[2]);
  REG(0x40, io32, gpeds[2]);
  REG(0x4C, io32, gpren[2]);
  REG(0x58, io32, gpfen[2]);
  REG(0x64, io32, gphen[2]);
  REG(0x70, io32, gplen[2]);
  REG(0x7C, io32, gparen[2]);
  REG(0x88, io32, gpafen[2]);
  REG(0x94, io32, gppud);
  REG(0x98, io32, gppudclk[2]);
} hw_gpio_t;
[[maybe_unused]]
static hw_gpio_t *const gpio = (hw_gpio_t *)GPIO_BASE;

void
gpio_pin_set_function(uint8_t pin, fsel_t fsel);

void
gpio_pin_write(uint8_t pin, bool lev);

/*-------------------------------------------------------------------------------------------------
 * AUXILIARY CONTROLLER
 */

enum
{
  AUX_ENABLE_UART = (1 << 0),
};
typedef union
{
  REG(0x00, io32, irq);
  REG(0x04, io32, enables);
} hw_aux_t;
[[maybe_unused]]
static hw_aux_t *const aux = (hw_aux_t *)AUX_BASE;

enum
{
  AUX_UART_IIR_CLEAR_BOTH = (3 << 1),
  AUX_UART_LCR_8BIT = (3 << 0),
  AUX_UART_CNTL_TX_ENABLE = (1 << 1),
  AUX_UART_CNTL_RX_ENABLE = (1 << 0),
  AUX_UART_STAT_TX_DONE = (1 << 9),
  AUX_UART_STAT_TX_SPACE = (1 << 1),
  AUX_UART_STAT_RX_DATA = (1 << 0),
};
typedef struct
{
  io32 io;
  io32 ier;
  io32 iir;
  io32 lcr;
  io32 mcr;
  io32 lsr;
  io32 msr;
  io32 scratch;
  io32 cntl;
  io32 stat;
  io32 baud;
} hw_aux_uart_t;
static_assert(offsetof(hw_aux_uart_t, baud) == (0x68 - 0x40), "hw_uax_uart_t has wrong layout");
[[maybe_unused]]
static hw_aux_uart_t *const aux_uart = (hw_aux_uart_t *)AUX_UART_BASE;

void
aux_uart_init(uint32_t baud_rate);

void
aux_uart_clear_fifos();

// Note that this flushes the TX FIFO, and does not touch the RX FIFO.
void
aux_uart_set_baud_rate(uint32_t baud_rate);

bool
aux_uart_tx_idle(void);

void
aux_uart_flush_tx_fifo(void);

void
aux_uart_put(uint8_t b);

bool
aux_uart_can_read(void);

uint8_t
aux_uart_read(void);

/*--------------------------------------------------------------------------------------------------
 * PL011 UART
 */

enum
{
  PL011_UART_G_OE = 1 << 11, // Overrun Error
  PL011_UART_G_BE = 1 << 10, // Break Error
  PL011_UART_G_PE = 1 << 9,  // Parity Error
  PL011_UART_G_FE = 1 << 8,  // Framing Error

  PL011_UART_FR_TXFE = 1 << 7,
  PL011_UART_FR_RXFF = 1 << 6,
  PL011_UART_FR_TXFF = 1 << 5,
  PL011_UART_FR_RXFE = 1 << 4,
  PL011_UART_FR_BUSY = 1 << 3,
  PL011_UART_FR_CTS = 1 << 0,

  PL011_UART_LCRH_SPS = 1 << 7,
  PL011_UART_LCRH_WLEN_MASK = 3 << 5,
  PL011_UART_LCRH_WLEN_8 = 3 << 5,
  PL011_UART_LCRH_FEN = 1 << 4,
  PL011_UART_LCRH_STP2 = 1 << 3,
  PL011_UART_LCRH_EPS = 1 << 2,
  PL011_UART_LCRH_PEN = 1 << 1,
  PL011_UART_LCRH_BRK = 1 << 0,

  PL011_UART_CR_CTSEN = 1 << 15,
  PL011_UART_CR_RTSEN = 1 << 14,
  PL011_UART_CR_RTS = 1 << 11,
  PL011_UART_CR_RXE = 1 << 9,
  PL011_UART_CR_TXE = 1 << 8,
  PL011_UART_CR_LBE = 1 << 7,
  PL011_UART_CR_UARTEN = 1 << 0,
};
typedef union
{
  REG(0x00, io32, dr);
  REG(0x04, io32, rsrecr);
  REG(0x18, io32, fr);
  REG(0x20, io32, ilpr);
  REG(0x24, io32, ibrd);
  REG(0x28, io32, fbrd);
  REG(0x2c, io32, lcrh);
  REG(0x30, io32, cr);
  REG(0x34, io32, ifls);
  REG(0x38, io32, imsc);
  REG(0x3c, io32, ris);
  REG(0x40, io32, mis);
  REG(0x44, io32, icr);
  REG(0x48, io32, dmacr);
  REG(0x80, io32, itcr);
  REG(0x84, io32, itip);
  REG(0x88, io32, itop);
  REG(0x8c, io32, tdr);
} hw_pl011_uart_t;
[[maybe_unused]]
static hw_pl011_uart_t *const pl011_uart = (hw_pl011_uart_t *)PL011_UART_BASE;

/*--------------------------------------------------------------------------------------------------
 * PROGRAM EXECUTION
 */
