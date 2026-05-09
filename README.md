# BlackParrot dcache `fill_restart_tv` flush-race demo

Standalone Verilator simulation isolating the `fill_restart_tv` / `v_tv_r` bug
in `bp_be_dcache.sv` (BlackParrot).  The same four scenarios run against the
original code and the fixed code.  Two scenarios fail on the original;
all four pass on the fixed version.

## Background

In `bp_be_dcache.sv` the TV-stage valid register `v_tv_r` is driven by:

```systemverilog
bsg_dff_reset v_tv_reg (.data_i(tv_we | fill_restart_tv) ...);
```

`tv_we` is correctly gated by `~flush_tv` (which includes `flush_i`).
`fill_restart_tv` has no such gate in the original code:

```systemverilog
assign fill_restart_tv = critical_recv;   // BUG: no flush guard
```

`critical_recv` fires when the first beat of a cache-miss refill arrives from
memory.  In hit-under-miss mode, this restarts the TV stage so the pipeline
can pick up the fill result without waiting for the full line to arrive.

The state machine has no `flush_i -> e_ready` transition, so when an exception
or mispredict fires while a miss is in flight, the MSHR retains the flushed
load's decode.  When `critical_recv` fires — either on the same cycle as
`flush_i` or any number of cycles later with `flush_i` already low — the TV
stage is re-activated with stale MSHR data.  That propagates through `v_o` and
`late_wb_v_o` in `bp_be_pipe_mem.sv` as a phantom register write-back.

## Fix

Two guards are needed:

```systemverilog
logic fill_flushed_r;

// Sticky bit: set when flush fires while a miss is outstanding,
// cleared when the fill completes (complete_recv) or a new miss begins
// (blocking_sent).
always_ff @(posedge clk_i)
  if (reset_i | blocking_sent | complete_recv)
    fill_flushed_r <= '0;
  else if (flush_i & ~is_ready)
    fill_flushed_r <= '1;

assign fill_restart_tv = critical_recv & ~fill_flushed_r & ~flush_i;
```

`~flush_i` covers the case where both signals arrive in the same cycle
(the sticky bit has not clocked yet).  `~fill_flushed_r` covers the case
where `flush_i` has already gone low by the time `critical_recv` arrives.

The fill data is still written to the cache data array through the separate
fill pipeline in both cases; only the pipeline-stage valid bit is suppressed.

## Repository layout

```
rtl/
  dcache_fill_flush_buggy.sv   original logic, no guard on fill_restart_tv
  dcache_fill_flush_fixed.sv   complete fix with fill_flushed_r sticky bit
sim/
  tb.cpp                       shared testbench, compiled against each DUT
Makefile
```

The DUT modules capture the state machine, the `fill_flushed_r` register, the
`fill_restart_tv` assignment, and the `v_tv_r` register.  The handshake
signals (`stat_mem_pkt_v_i`, etc.) that qualify `critical_recv` in the full
dcache are elided; the testbench drives `critical_recv` and `complete_recv`
directly.  `tv_we` (the normal pipeline path) is tied to 0 so the test
isolates the fill-restart path exclusively.

## Requirements

- Verilator (tested with 5.x)
- A C++14-capable compiler

## Running

```sh
make        # build and run both variants, print a side-by-side summary
make buggy  # build only
make fixed  # build only
make clean
```

## Expected output

```
Running BUGGY variant

[Scenario 1] Clean fill — no flush
  v_tv_r after critical_recv (expect 1: fill delivers result)  v_tv_r=1  OK

[Scenario 2] Simultaneous flush + critical_recv
             (flush_i=1 and critical_recv=1 on the same cycle)
  v_tv_r after simultaneous flush+fill (expect 0: flushed miss)  v_tv_r=1  FAIL <--

[Scenario 3] Flush on cycle T, critical_recv on cycle T+N (flush_i already low)
             This is the case the partial fix (~flush_i alone) misses.
  v_tv_r when critical_recv fires after flush (expect 0)  v_tv_r=1  FAIL <--

[Scenario 4] New miss after flushed miss (overkill check)
  v_tv_r for second (unflushed) miss (expect 1: correct restart)  v_tv_r=1  OK

FAILURES DETECTED — 2 failure(s)

Running FIXED variant

[Scenario 1] Clean fill — no flush
  v_tv_r after critical_recv (expect 1: fill delivers result)  v_tv_r=1  OK

[Scenario 2] Simultaneous flush + critical_recv
  v_tv_r after simultaneous flush+fill (expect 0: flushed miss)  v_tv_r=0  OK

[Scenario 3] Flush on cycle T, critical_recv on cycle T+N (flush_i already low)
  fill_flushed_r=1 after flush tick (expect 1)
  v_tv_r when critical_recv fires after flush (expect 0)  v_tv_r=0  OK

[Scenario 4] New miss after flushed miss (overkill check)
  fill_flushed_r=0 after complete_recv (expect 0)
  is_ready=1 after complete_recv (expect 1)
  v_tv_r for second (unflushed) miss (expect 1: correct restart)  v_tv_r=1  OK

ALL PASS — 0 failure(s)
```

## Scenario notes

| Scenario | What it tests |
|----------|---------------|
| 1 | Baseline: fill with no flush sets `v_tv_r=1` (normal operation preserved) |
| 2 | `flush_i=1` and `critical_recv=1` on the same cycle — buggy: `v_tv_r=1` |
| 3 | `flush_i` pulses on cycle T; `critical_recv` arrives later with `flush_i=0` — buggy: `v_tv_r=1`; a one-line `& ~flush_i` fix would also fail this scenario |
| 4 | After a flushed miss completes, a new miss starts and its fill is not suppressed — `v_tv_r=1` on both variants (fix is not overkill) |
