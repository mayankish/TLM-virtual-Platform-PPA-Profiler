# Makefile for SystemC TLM-2.0 AHB-to-APB Virtual Platform
#
# Requires:
#   - SystemC 2.3.3+ with TLM-2.0 headers (libsystemc-dev on Ubuntu/Debian,
#     or built from source: https://www.accellera.org/downloads/standards/systemc)
#   - g++ with C++17 support
#
# Override SYSTEMC_HOME if SystemC is installed somewhere non-standard, e.g.:
#   make SYSTEMC_HOME=/opt/systemc-2.3.3
#
# On Ubuntu 22.04+, `sudo apt-get install libsystemc-dev` installs headers to
# /usr/include and the shared library to /usr/lib/x86_64-linux-gnu, which are
# already on the default search path -- no SYSTEMC_HOME override needed.

SYSTEMC_HOME ?=
CXX      := g++
CXXSTD   := -std=c++17
BUILD    := build

ifneq ($(SYSTEMC_HOME),)
  SC_INC := -I$(SYSTEMC_HOME)/include
  SC_LIB := -L$(SYSTEMC_HOME)/lib -Wl,-rpath,$(SYSTEMC_HOME)/lib
else
  SC_INC :=
  SC_LIB :=
endif

CXXFLAGS := $(CXXSTD) -O2 -Wall -Wextra -Iinclude $(SC_INC)
LDFLAGS  := $(SC_LIB) -lsystemc -lm

SRCS := $(wildcard src/*.cpp)
OBJS := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SRCS))

TARGET := $(BUILD)/platform

.PHONY: all clean run sweep test

all: $(TARGET)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS)

run: $(TARGET)
	./$(TARGET) --scenario mixed --dma-burst 8 --out results/transactions.csv --util-out results/utilization.csv

sweep: $(TARGET)
	bash scripts/run_sweep.sh

test: $(TARGET)
	./$(TARGET) --scenario selftest

clean:
	rm -rf $(BUILD)
