# Builds the firmware for the PC and runs it in a simulated world: make -C firmware/mega/test
CXXFLAGS = -std=gnu++20 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
           -Istubs -DSERIAL_TX_BUFFER_SIZE=256 -DVECTORS_PATH='"../../protocol-vectors.txt"'

# i2c_bitbang.cpp drives AVR registers, so rig.cpp takes its place.
SOURCES = $(filter-out ../src/i2c_bitbang.cpp,$(wildcard ../src/*.cpp)) rig.cpp test_firmware.cpp
HEADERS = $(wildcard ../src/*.hpp stubs/*.h stubs/avr/*.h *.hpp)

.PHONY: test clean
test: build/vest build/bench
	./build/vest
	./build/bench

build/vest: CXXFLAGS += -DENABLE_SERIAL_TEST_COMMANDS=0
build/bench: CXXFLAGS += -DENABLE_SERIAL_TEST_COMMANDS=1
build/vest build/bench: $(SOURCES) $(HEADERS) Makefile
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

clean:
	rm -rf build
