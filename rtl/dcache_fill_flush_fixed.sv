// Excerpt from bp_be_dcache.sv — complete fix applied.
//
// Two guards on fill_restart_tv:
//
//   ~flush_i        blocks the same-cycle case (flush and critical_recv
//                   arrive simultaneously; fill_flushed_r is still 0 that
//                   cycle because the FF has not clocked yet).
//
//   ~fill_flushed_r blocks the later-cycle case (flush fires on cycle T,
//                   critical_recv arrives on cycle T+N with flush_i already
//                   low; the sticky bit retains the "this miss was flushed"
//                   information until the fill completes or a new miss begins).
//
// fill_flushed_r is cleared on complete_recv (fill done, state -> e_ready)
// and on blocking_sent (new miss begins, MSHR overwritten), so it has no
// effect on subsequent legitimate fills.
module dcache_fill_flush_fixed
  (input  logic clk_i
  ,input  logic reset_i
  ,input  logic flush_i
  ,input  logic blocking_sent_i
  ,input  logic critical_recv_i
  ,input  logic complete_recv_i
  ,output logic v_tv_r_o
  ,output logic fill_flushed_r_o
  ,output logic fill_restart_tv_o
  ,output logic is_ready_o
  );

  typedef enum logic [1:0] {e_ready, e_primary, e_serial} state_e;
  state_e state_n, state_r;

  wire is_ready = (state_r == e_ready);

  always_comb
    if (~is_ready & complete_recv_i)
      state_n = e_ready;
    else if (is_ready & blocking_sent_i)
      state_n = e_primary;
    else
      state_n = state_r;

  always_ff @(posedge clk_i)
    if (reset_i)
      state_r <= e_ready;
    else
      state_r <= state_n;

  // Sticky bit: records that an in-flight miss was flushed before its
  // critical beat arrived.
  logic fill_flushed_r;
  always_ff @(posedge clk_i)
    if (reset_i | blocking_sent_i | complete_recv_i)
      fill_flushed_r <= '0;
    else if (flush_i & ~is_ready)
      fill_flushed_r <= '1;

  // FIX: both guards applied.
  logic fill_restart_tv;
  assign fill_restart_tv = critical_recv_i & ~fill_flushed_r & ~flush_i;

  logic v_tv_r;
  always_ff @(posedge clk_i)
    if (reset_i)
      v_tv_r <= '0;
    else
      v_tv_r <= fill_restart_tv;  // tv_we tied 0

  assign v_tv_r_o        = v_tv_r;
  assign fill_flushed_r_o = fill_flushed_r;
  assign fill_restart_tv_o = fill_restart_tv;
  assign is_ready_o      = is_ready;

endmodule
