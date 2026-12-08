#pragma once

#include <stdint.h>

#include <bcm2835/dma/emit.h>

typedef struct {
  volatile alignas(256) uint32_t REGS[33];

  volatile uint32_t PC;

  volatile union {
    struct { uint32_t CYCLEL, CYCLEH; };
    uint64_t CYCLE64;
  };
  volatile union {
    struct { uint32_t TIMEL, TIMEH; };
    uint64_t TIME64;
  };
  volatile union {
    struct { uint32_t MTIMECMPLO, MTIMECMPHI; };
    uint64_t MTIMECMP64;
  };

  volatile uint32_t MSTATUS;
  volatile uint32_t MSTATUSH;

  volatile uint32_t MCOUNTEREN;
  volatile uint32_t MSCRATCH;
  volatile uint32_t MTVEC;
  volatile uint32_t MIE;
  volatile uint32_t MIP;

  volatile uint32_t MEPC;
  volatile uint32_t MTVAL;
  volatile uint32_t MCAUSE;

  volatile uint32_t PRIV;
  volatile uint32_t WFI;

  volatile uint32_t AMO_RESERVED;

  volatile uint32_t PLIC_PRIO[2];
  volatile uint32_t PLIC_PENDING[1];
  volatile uint32_t PLIC_ENABLE_0_31[1];
  volatile uint32_t PLIC_THRESHOLD[1];
  volatile uint32_t PLIC_CLAIM[1];

  volatile uint32_t UART_DR; // passthrough
  volatile uint32_t UART_RSR_ECR; // passthrough
  volatile uint32_t UART_FR; // passthrough
  volatile uint32_t UART_ILPR; // passthrough
  volatile uint32_t UART_IBRD; // passthrough
  volatile uint32_t UART_FPRD; // passthrough
  volatile uint32_t UART_LCR_H; // passthrough
  volatile uint32_t UART_CR; // passthrough
  // interrupt fifo level select
  // 000 = 1/8, 001 = 1/4, 010 = 1/2, 011 = 3/4, 100 = 7/8
  // interrupts are generated based on a transition through a level
  // 5:3 rxiflsel
  // 2:0 txiflsel
  volatile uint32_t UART_IFLS;
  // interrupt mask set/clear
  // 10 OEIM - UARTOEINTR - overrun error
  //  9 BEIM - UARTBEINTR - break error
  //  8 PEIM - UARTPEINTR - parity error
  //  7 FEIM - UARTFEINTR - frame error
  //  6 RTIM - UARTRTINTR - receive timeout interrupt
  //  5 TXIM - UARTTXINTR - transmit interrupt
  //  4 RXIM - UARTRXINTR - receive interrupt
  //  3 DSRMIM
  //  2 DCDMIM
  //  1 CTSMIM - UARTCTSINTR - nUARTCTS modem interrupt mask
  //  0 RIMIM
  volatile uint32_t UART_IMSC;
  // raw interrupt status
  // (as IMSC)
  volatile uint32_t UART_RIS;
  // masked interrupt status
  // (as IMSC)
  volatile uint32_t UART_MIS;
  // interrupt clear
  // (as IMSC)
  volatile uint32_t UART_ICR;
  // IGNORE
  volatile uint32_t UART_DMACR;
  
  volatile uint32_t UART_PERIPHID[4];
  volatile uint32_t UART_CELLID[4];

  volatile uint32_t EMU_STATE;
  volatile uint32_t EMU_FUEL;
  volatile uint32_t MARK;

  volatile busad alignas(256) CSR_SRC_MAP[64];
  volatile busad alignas(256) CSR_DST_MAP[64];
} RVState;

enum {
  MARK_FST = 100,
  MARK_LUI = 200,
  MARK_AUIPC = 300,
  MARK_JAL = 400,
  MARK_JALR = 500,
  MARK_BCC = 600,
  MARK_LOAD = 700,
  MARK_STORE = 800,
  MARK_IMM = 900,
  MARK_REG = 1000,
  MARK_FENCE = 1100,
  MARK_ENV = 1200,
  MARK_ATOMIC = 1300,
  MARK_CUSTOM = 1400,
  MARK_COMPRESSED = 1500,
};

enum {
  EMU_STATE_RUNNING = 0,
  EMU_STATE_DONE = 1,
  // EMU_STATE_FAIL = 2,
  EMU_STATE_DEBUG_TIMEOUT = 3,
  EMU_STATE_DEBUG_TRAP = 4,
};

enum {
  EMU_CUSTOM_0 = 0x0000'000b, // pass
  EMU_CUSTOM_1 = 0x0000'002b, // fail
  EMU_CUSTOM_2 = 0x0000'005b, // memcpy
  EMU_CUSTOM_3 = 0x0000'007b, // memset
};

enum {
  HYPERV_OP_A_RD = 0x84,
  HYPERV_OP_A_RD_X4 = 0x85,
  HYPERV_OP_A_FUNCT3_X4 = 0x86,
  HYPERV_OP_B_RS1_X4 = 0x87,
  HYPERV_OP_C_RS2_X4 = 0x88,
  HYPERV_OP_C_FUNCT7 = 0x89,
  HYPERV_OP_B_ZIMM = 0x8a,
  // available: 4b
  HYPERV_OP_IMM12_SEXTW = 0x8c, // 4

  // HYPERV_OP_C_CSR_SRC = 0x94, // 4
  // HYPERV_OP_C_CSR_DST = 0x98, // 4
  HYPERV_OP_C_CSR32 = 0x9c, // 4
  HYPERV_OP_C_ENV0 = 0xa4, // 1
  HYPERV_PLIC_PRIO_X4 = 0xa5, // 1
  // mstatus = 4, mie = 8, mip = 12, mtvec = 16, u-mode counters = 20, mcounteren = 24, illegal = 28
  // priv = 32,
  // else = 0
  HYPERV_OP_C_CSR_NXTSEL = 0xa6, // 1
  HYPERV_OP_C_CSR_SRC_IDX = 0xa7, // 1
  HYPERV_OP_C_CSR_DST_IDX = 0xa8, // 1
  
  // HYPERV_OP_A_S_IMM12__4_0 = 0xa6, // 1
};
enum {
  SUPERV_RegisterMapWrite = 0x80,
  SUPERV_RegisterMapRead = 0x81,
  SUPERV_OP5_MASK = 0x82,
  // Implements (x & 0x77) | (x & 0x8) << 4
  SUPERV_HandleMPIEOnTrap = 0x83,

  SUPERV_BccRead_12__10_5 = 0x84, // 4
  SUPERV_BccRead_11__4_1 = 0x88, // 2
  // Implements (x & 0xf8) >> 1
  SUPERV_Amo_Funct5x4 = 0x8a, // 1
  SUPERV_IsMmioAddrFromHiByteX4 = 0x8b, // 1
  SUPERV_HandleMPIEOnMRET = 0x8c, // 1
  // 0xfc -> 4
  // multiple of 32 -> 8
  // else -> 0
  SUPERV_MoreCadence = 0x8d, // 1
  SUPERV_ForceMStatusByte1 = 0x8e, // 1
  SUPERV_FUNCT3_X4_NotWrite_X4 = 0x8f, // 1

  // extract 11:5
  // put the upper four bits in the low position of the second byte, the lower three bits in the high
  // position of the first byte, other two bytes are SEXT
  SUPERV_OP_C_S_IMM12__11_5 = 0x90, // 4

};
enum {
  // SUPER: a0+, HYPER: c0+
  RV32IMA_SUPERV_OP7_DISPATCH_0 = 0xa0, // 4





  RV32IMAC_SUPERV_Inc2Overflows_X4 = 0xa0, // 1
  RV32IMAC_SUPERV_Inc4Overflows_X4 = 0xa1, // 1

  RV32IMAC_HYPERV_OP_A_DISPATCH_0 = 0xc4, // 4
};

enum {
  MCAUSE_INSTRUCTION_ADDRESS_MISALIGNED = 0,
  MCAUSE_INSTRUCTION_ACCESS = 1,
  MCAUSE_ILLEGAL = 2,
  MCAUSE_BREAKPOINT = 3,
  MCAUSE_LOAD_ADDRESS_MISALIGNED = 4,
  MCAUSE_LOAD_ACCESS = 5,
  MCAUSE_STORE_AMO_ADDRESS_MISALIGNED = 6,
  MCAUSE_STORE_AMO_ACCESS = 7,
};
enum {
  MCAUSE_MEI = 11 | 0x8000'0000,
  MCAUSE_MTI = 7 | 0x8000'0000,
};

void
riscv_build_emulator(volatile RVState *RV, emit_ctx *ctx);

enum {
  EMU_SYSMEM_MMIO_HIGH = 0x0100'0000,
};
