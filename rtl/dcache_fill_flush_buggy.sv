// Excerpt from bp_be_dcache.sv — original code, no fix applied.
//
// fill_restart_tv drives v_tv_r (the TV-stage valid register) directly through
// an OR.  tv_we is correctly gated by ~flush_tv, but fill_restart_tv has no
// such gate.  When a flush fires while a miss is in flight, the state machine
// stays in e_primary and the MSHR retains the flushed load's decode.  When
// critical_recv fires later (with flush_i already low), fill_restart_tv=1
// re-validates the TV stage with stale MSHR decode, producing a phantom
// write-back.
module dcache_fill_flush_buggy
  (input  logic clk_i
  ,input  logic reset_i
  ,input  logic flush_i
  ,input  logic blocking_sent_i
  ,input  logic critical_recv_i
  ,input  logic complete_recv_i
  ,output logic v_tv_r_o
  ,output logic fill_restart_tv_o
  ,output logic is_ready_o
  );

  typedef enum logic [1:0] {e_ready, e_primary, e_serial} state_e;
  state_e state_n, state_r;

  wire is_ready = (state_r == e_ready);

  // State machine: no flush_i -> e_ready transition.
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

  // BUG: no flush gate on fill_restart_tv.
  logic fill_restart_tv;
  assign fill_restart_tv = critical_recv_i;

  // v_tv_r: tv_we is tied 0 here; the test isolates the fill_restart path.
  logic v_tv_r;
  always_ff @(posedge clk_i)
    if (reset_i)
      v_tv_r <= '0;
    else
      v_tv_r <= fill_restart_tv;  // tv_we tied 0

  assign v_tv_r_o        = v_tv_r;
  assign fill_restart_tv_o = fill_restart_tv;
  assign is_ready_o      = is_ready;

endmodule
