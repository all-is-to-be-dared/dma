#include "bcm2835/platform.h"
#include <string.h>

#include <bcm2835/dma/private.h>
#include <bcm2835/dma/emit.h>

#include <generic/printf.h>
#include <generic/math.h>

void
run_initializers(void)
{
  extern struct initializer __inittab_start[];
  extern struct initializer __inittab_end[];

  static bool did_run_initializers = false;
  struct initializer* init;

  assert(!did_run_initializers, "initializers already ran!");
  did_run_initializers = true;

  init = __inittab_start;

  printf("Running initializers:\n");
  while (init < __inittab_end) {
    printf("\t[%s]", init->name);
    uint64_t start = systmr_read_raw();
    init->func();
    uint64_t end = systmr_read_raw();
    printf(" - %lldμs\n", end-start);
    init++;
  }
  printf("Finished running initializers.\n");
}




struct mono
{
  void* key;
  void* val;
  struct mono* next;
};

enum
{
  MAX_MONO = 4096,
  // MAX_CONTEXT = 256,
};
static struct mono MONOS[MAX_MONO];
// static struct mono_ctx CONTEXTS[MAX_CONTEXT];
static size_t curr_mono = 0;
// static size_t curr_context = 0;

// struct mono_ctx* mono_root = NULL;

void
_mono_get_or_init_ctx(struct mono_ctx *c, size_t ks, size_t vs)
{
  // struct mono_ctx* c;

  // printf("[%s:%ld,%zu,%zu]\n", __PRETTY_FUNCTION__, i, ks, vs);

  // c = mono_root;
  // while (c) {
  //   if (c->instance == i)
  //     return c;
  //   c = c->next;
  // }
  if(c->inited)
    return;

  c->inited = true;

  // printf("!context not found!\n");
  // assert(curr_context < MAX_CONTEXT);
  // c = CONTEXTS + curr_context++;
  // c->instance = i;
  c->keysz = ks;
  c->valsz = vs;
  c->monos = NULL;
  // c->next = mono_root;
  // mono_root = c;

  // return c;
}

bool
_mono_get(struct mono_ctx* c, void* k, void* d)
{
  struct mono* m;

  m = c->monos;
  while (m) {
    if (!memcmp(m->key, k, c->keysz)) {
      memcpy(d, m->val, c->valsz);
      // printf("!found\n");
      return true;
    }
    m = m->next;
  }
  // printf("!not found\n");
  return false;
}

void
_mono_set(struct mono_ctx* c, void* k, void* d)
{
  struct mono* m;

  // printf("!set\n");

  assert(c->keysz <= 8 && c->valsz <= 8, "KSZ=%zu VSZ=%zu\n", c->keysz, c->valsz);

  assert(curr_mono < MAX_MONO);
  m = MONOS + curr_mono++;
  m->key = arena_alloc(&ARENA, c->keysz, 4); // arbitrary align
  m->val = arena_alloc(&ARENA, c->valsz, 4); // arbitrary align
  memcpy(m->key, k, c->keysz);
  memcpy(m->val, d, c->valsz);
  m->next = c->monos;

  c->monos = m;
}




// enum {
//   ARENA_SIZE = 1 << 20,
// };
// static uint8_t alignas(ARENA_SIZE) ARENA_BACKING[ARENA_SIZE];
// arena ARENA = {
//   .start = ARENA_BACKING,
//   .p = ARENA_BACKING,
//   .end = ARENA_BACKING + (ARENA_SIZE),
//   .util = 0,
// };



enum
{
  PROBE_MAX = 64
};
struct probe probes[PROBE_MAX] = {};
size_t probecnt = 0;

void
_Probe(const char* func, const char* name, volatile void* data, size_t width)
{
  if (probecnt >= PROBE_MAX)
    panic("no more probe slots to allocate (%zu>%d)\n", probecnt, PROBE_MAX);

  printf("Attaching probe #%zu: %s:%s to %p:<%zu>\n", probecnt, func, name, data, width);

  probes[probecnt] = (struct probe){ func, {}, data, width };
  // strncpy(probes[probecnt].name, name, sizeof probes[probecnt].name);
  memcpy(probes[probecnt].name, name, min(sizeof probes[probecnt].name, strlen(name) + 1));
  probecnt += 1;
}

void
ReportProbeInfo(void)
{
  int i, j;
  struct probe* p;

  if (!probecnt)
    return;

  printf("Probe count: %d\n", probecnt);
  for (i = 0; i < probecnt; i++) {
    p = probes + i;
    printf("%s:%s (%p:<%zu>): ", p->func, p->name, p->data, p->size);
    for (j = 0; j < p->size; j++) {
      printf("%02hhx", *(volatile uint8_t*)(p->data + p->size - 1 - j));
    }
    printf("\n");
  }
}

void
ClearProbes(void)
{
  probecnt = 0;
}




#include <bcm2835/ptags.h>

uint64_t dma_run_info_get_time_ns(struct dma_run_info info)
{
  // cycle_start, cycle_end gives 10^9 / ARMFREQ units (mod 2^32)
  // us_start, us_end gives microseconds (mod 2^64)
  // we only worry about the modulus on the first one

  // note: want measured for this and not nominal

  // kinda stupid but it works (?)
  // assumption: clock is multiple of 1MHz
  (void)ptag_get_measured_clock_rate(PCID_ARM);
  (void)ptag_get_measured_clock_rate(PCID_ARM);
  (void)ptag_get_measured_clock_rate(PCID_ARM);
  (void)ptag_get_measured_clock_rate(PCID_ARM);
  (void)ptag_get_measured_clock_rate(PCID_ARM);
  uint32_t arm_freq = (ptag_get_measured_clock_rate(PCID_ARM) + 999'999) / 1'000'000 * 1'000'000;

  uint64_t k, T, DC, dm;

  DC = info.cycle_end - info.cycle_start;
  dm = info.us_end - info.us_start;
  if(dm) {
    k = dm * arm_freq / 1'000'000 - DC;
    k >>= 31;
    k = (k >> 1) + (k & 1);
  } else {
    k = 0;
  }

  // TODO: bad numerical stability
  T = DC + (k << 32);
  T *= 1'000'000;
  T /= arm_freq;
  T *= 1'000;

  return T;
}





uint64_t dma_get_launch_overhead(emit_ctx *ctx, struct dmakit_reservation rsv)
{
  enum {
    TIMING_COUNT = 256,
  };
  uint64_t oh_3x, oh_6x, overhead;
  struct dma_run_info runinfo;

  cblk *start = Here(ctx);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  End(ctx);
  (void)dmakit_timed_run(rsv, start, 0);
  (void)dmakit_timed_run(rsv, start, 0);
  (void)dmakit_timed_run(rsv, start, 0);
  oh_3x = 0;
  for (int i = 0; i < TIMING_COUNT; i++) {
    runinfo = dmakit_timed_run(rsv, start,0);
    oh_3x += dma_run_info_get_time_ns(runinfo);
  }
  oh_3x /= TIMING_COUNT;
  start = Here(ctx);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  EmitWith(ctx, TI_DST_IGN, bus(0), bus(0), 0);
  End(ctx);
  (void)dmakit_timed_run(rsv, start, 0);
  (void)dmakit_timed_run(rsv, start, 0);
  (void)dmakit_timed_run(rsv, start, 0);
  oh_6x = 0;
  for (int i = 0; i < TIMING_COUNT; i++) {
    runinfo = dmakit_timed_run(rsv, start, 0);
    oh_6x += dma_run_info_get_time_ns(runinfo);
  }
  oh_6x /= TIMING_COUNT;

  overhead = oh_3x - (oh_6x - oh_3x);

  return overhead;
}
