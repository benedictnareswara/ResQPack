# Builds the firmware for the PC and runs it in a simulated world: make -C firmware/mega/test
CXXFLAGS = -std=gnu++20 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
           -Istubs -DSERIAL_TX_BUFFER_SIZE=256 -DVECTORS_PATH='"../../protocol-vectors.txt"'

# i2c_bitbang.cpp drives AVR registers, so rig.cpp takes its place. test_i2c.cpp runs it
# against a sensor modelled at pin level.
SOURCES = $(filter-out ../src/i2c_bitbang.cpp,$(wildcard ../src/*.cpp)) rig.cpp test_firmware.cpp
I2C_SOURCES = ../src/i2c_bitbang.cpp test_i2c.cpp
HEADERS = $(wildcard ../src/*.hpp stubs/*.h stubs/*/*.h *.hpp)

.PHONY: test clean
test: build/vest build/bench build/i2c
	./build/i2c
	./build/vest
	./build/bench

build/vest: CXXFLAGS += -DENABLE_SERIAL_TEST_COMMANDS=0
build/bench: CXXFLAGS += -DENABLE_SERIAL_TEST_COMMANDS=1
build/vest build/bench: $(SOURCES) $(HEADERS) Makefile
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

build/i2c: $(I2C_SOURCES) $(HEADERS) Makefile
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(I2C_SOURCES) -o $@

clean:
	rm -rf build
