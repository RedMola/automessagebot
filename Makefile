CXX ?= g++
CXXFLAGS ?= -O2 -std=c++11 -Wall -Wextra -Isrc
BUILD := build
CORE := src/machine.cpp src/rom.cpp

.PHONY: all test clean

all: $(BUILD)/arduboy-emu

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/arduboy-emu: $(CORE) src/host.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ $(CORE) src/host.cpp

$(BUILD)/tests: $(CORE) tests/tests.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ $(CORE) tests/tests.cpp

test: $(BUILD)/tests
	$(BUILD)/tests

clean:
	rm -rf $(BUILD)
