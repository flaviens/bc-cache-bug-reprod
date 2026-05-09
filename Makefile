VERILATOR ?= verilator
VFLAGS    := --cc --exe --build -Wall --Wno-UNUSED --Wno-UNDRIVEN

OBJ_BUGGY := sim/obj_buggy
OBJ_FIXED := sim/obj_fixed

SIM_BUGGY := $(OBJ_BUGGY)/sim_buggy
SIM_FIXED := $(OBJ_FIXED)/sim_fixed

.PHONY: all buggy fixed clean

all: buggy fixed
	@echo ""
	@echo "========================================"
	@echo "Running BUGGY variant"
	@echo "========================================"
	-@$(SIM_BUGGY); true
	@echo ""
	@echo "========================================"
	@echo "Running FIXED variant"
	@echo "========================================"
	@$(SIM_FIXED)

buggy: $(SIM_BUGGY)

fixed: $(SIM_FIXED)

$(SIM_BUGGY): rtl/dcache_fill_flush_buggy.sv sim/tb.cpp
	$(VERILATOR) $(VFLAGS) \
	    -DBUGGY \
	    -CFLAGS "-DBUGGY" \
	    --Mdir $(OBJ_BUGGY) \
	    rtl/dcache_fill_flush_buggy.sv sim/tb.cpp \
	    -o sim_buggy

$(SIM_FIXED): rtl/dcache_fill_flush_fixed.sv sim/tb.cpp
	$(VERILATOR) $(VFLAGS) \
	    --Mdir $(OBJ_FIXED) \
	    rtl/dcache_fill_flush_fixed.sv sim/tb.cpp \
	    -o sim_fixed

clean:
	rm -rf $(OBJ_BUGGY) $(OBJ_FIXED)
