// Testbench for the bp_be_dcache fill_restart_tv / v_tv_r bug.
//
// Compiled twice by the Makefile: once against the buggy DUT and once against
// the fixed DUT.  The same four scenarios run both times.  Scenarios 2 and 3
// fail on the buggy DUT; all four pass on the fixed DUT.
//
// v_tv_r is the TV-stage valid register.  When it is set by fill_restart_tv
// while a flush is active (or was recently active), the TV stage re-activates
// with the MSHR's stale decode, causing a phantom late write-back.

#ifdef BUGGY
#  include "Vdcache_fill_flush_buggy.h"
   using DUT = Vdcache_fill_flush_buggy;
   static const char *VARIANT = "BUGGY (no fix)";
#else
#  include "Vdcache_fill_flush_fixed.h"
   using DUT = Vdcache_fill_flush_fixed;
   static const char *VARIANT = "FIXED";
#endif

#include "verilated.h"
#include <cstdio>

static DUT        *dut;
static vluint64_t  tick_count = 0;
static int         failures   = 0;

// ---------------------------------------------------------------------------
// Clock / reset helpers
// ---------------------------------------------------------------------------

static void tick() {
    dut->clk_i = 0; dut->eval();
    dut->clk_i = 1; dut->eval();
    ++tick_count;
}

static void all_low() {
    dut->flush_i        = 0;
    dut->blocking_sent_i = 0;
    dut->critical_recv_i = 0;
    dut->complete_recv_i = 0;
}

static void reset() {
    all_low();
    dut->reset_i = 1;
    tick(); tick();
    dut->reset_i = 0;
}

// Check v_tv_r one cycle after the event that should (or should not) assert
// fill_restart_tv, since v_tv_r is registered.
static void check(const char *label, int expected) {
    tick();   // latch fill_restart_tv -> v_tv_r
    int got = (int)dut->v_tv_r_o;
    bool pass = (got == expected);
    if (!pass) ++failures;
    printf("  %-56s  v_tv_r=%-1d  %s\n", label, got, pass ? "OK" : "FAIL <--");
}

// ---------------------------------------------------------------------------
// Scenario 1: clean fill, no flush
// ---------------------------------------------------------------------------
// A miss is issued, then critical_recv fires with no flush anywhere.
// v_tv_r must be 1: the TV stage is correctly restarted with fill data.
// Verifies the fix passes legitimate fills through unchanged.
static void scenario_clean_fill() {
    printf("\n[Scenario 1] Clean fill — no flush\n");
    reset();
    dut->blocking_sent_i = 1; tick(); dut->blocking_sent_i = 0;
    tick(); tick();
    dut->critical_recv_i = 1;
    check("v_tv_r after critical_recv (expect 1: fill delivers result)", 1);
    dut->critical_recv_i = 0;
    tick();
}

// ---------------------------------------------------------------------------
// Scenario 2: flush and critical_recv arrive on the same cycle
// ---------------------------------------------------------------------------
// Both flush_i and critical_recv fire simultaneously.
// v_tv_r must remain 0: the TV stage was flushed and must not be restarted.
//
// Buggy:  fill_restart_tv = critical_recv = 1  ->  v_tv_r = 1  (phantom restart)
// Fixed:  fill_restart_tv = 1 & ~0 & ~1 = 0   ->  v_tv_r = 0
static void scenario_simultaneous() {
    printf("\n[Scenario 2] Simultaneous flush + critical_recv\n");
    printf("             (flush_i=1 and critical_recv=1 on the same cycle)\n");
    reset();
    dut->blocking_sent_i = 1; tick(); dut->blocking_sent_i = 0;
    tick(); tick();
    dut->flush_i        = 1;
    dut->critical_recv_i = 1;
    check("v_tv_r after simultaneous flush+fill (expect 0: flushed miss)", 0);
    dut->flush_i        = 0;
    dut->critical_recv_i = 0;
    tick();
}

// ---------------------------------------------------------------------------
// Scenario 3: flush fires, then critical_recv arrives later (flush_i=0 by then)
// ---------------------------------------------------------------------------
// flush_i pulses on cycle T and goes low.  critical_recv fires on cycle T+N
// with flush_i=0.  v_tv_r must remain 0.
//
// This is the case the original single-line fix (~flush_i only) did not cover:
// flush_i is 0 when critical_recv arrives, so ~flush_i=1 provides no guard.
//
// Buggy:  fill_restart_tv = critical_recv = 1       ->  v_tv_r = 1  (phantom)
// Fixed:  fill_restart_tv = 1 & ~fill_flushed_r & 1 = 0  ->  v_tv_r = 0
static void scenario_later_cycle() {
    printf("\n[Scenario 3] Flush on cycle T, critical_recv on cycle T+N (flush_i already low)\n");
    printf("             This is the case the partial fix (~flush_i alone) misses.\n");
    reset();
    dut->blocking_sent_i = 1; tick(); dut->blocking_sent_i = 0;

    // Flush fires; state machine stays in e_primary (no flush->e_ready transition).
    dut->flush_i = 1; tick(); dut->flush_i = 0;

#ifndef BUGGY
    printf("  fill_flushed_r=%d after flush tick (expect 1)\n",
           (int)dut->fill_flushed_r_o);
#endif

    // critical_recv arrives later; flush_i is 0.
    tick();
    dut->critical_recv_i = 1;
    check("v_tv_r when critical_recv fires after flush (expect 0)", 0);
    dut->critical_recv_i = 0;
    tick();
}

// ---------------------------------------------------------------------------
// Scenario 4: new miss after a flushed miss
// ---------------------------------------------------------------------------
// First miss is flushed.  The fill still completes (data written to cache
// arrays via the separate fill pipeline).  A second miss is then issued and
// its fill is not flushed.  v_tv_r must be 1 for the second fill.
// Verifies fill_flushed_r does not bleed into subsequent misses (not overkill).
static void scenario_new_miss_after_flush() {
    printf("\n[Scenario 4] New miss after flushed miss (overkill check)\n");
    reset();

    // Miss 1: issued, then flushed.
    dut->blocking_sent_i = 1; tick(); dut->blocking_sent_i = 0;
    dut->flush_i         = 1; tick(); dut->flush_i         = 0;

    // Fill for Miss 1 completes (state -> e_ready, fill_flushed_r cleared).
    dut->complete_recv_i = 1; tick(); dut->complete_recv_i = 0;

#ifndef BUGGY
    printf("  fill_flushed_r=%d after complete_recv (expect 0)\n",
           (int)dut->fill_flushed_r_o);
    printf("  is_ready=%d after complete_recv (expect 1)\n",
           (int)dut->is_ready_o);
#endif

    // Miss 2: issued, no flush.
    dut->blocking_sent_i = 1; tick(); dut->blocking_sent_i = 0;
    tick(); tick();

    // critical_recv for Miss 2 arrives; flush_i=0, fill_flushed_r=0.
    dut->critical_recv_i = 1;
    check("v_tv_r for second (unflushed) miss (expect 1: correct restart)", 1);
    dut->critical_recv_i = 0;
    tick();
}

// ---------------------------------------------------------------------------

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    dut = new DUT();

    printf("========================================\n");
    printf("Variant: %s\n", VARIANT);
    printf("========================================\n");

    scenario_clean_fill();
    scenario_simultaneous();
    scenario_later_cycle();
    scenario_new_miss_after_flush();

    dut->final();
    delete dut;

    printf("\n%s — %d failure(s)\n",
           failures == 0 ? "ALL PASS" : "FAILURES DETECTED",
           failures);
    return failures != 0 ? 1 : 0;
}
