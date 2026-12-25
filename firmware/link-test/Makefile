# Both firmwares joined by a bad cable: make -C firmware/link-test
MEGA = ../mega
ESP32 = ../esp32
CXXFLAGS = -std=gnu++20 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers

# Each board is a shared object, so that their symbols do not clash and a reset can be
# played by loading it afresh. Unique symbols would keep an object loaded for good.
BOARD_FLAGS = $(CXXFLAGS) -fPIC -shared -fno-gnu-unique
MEGA_FLAGS = -I$(MEGA)/test/stubs -I$(MEGA)/test -DSERIAL_TX_BUFFER_SIZE=256 -DENABLE_SERIAL_TEST_COMMANDS=1
ESP32_FLAGS = -I$(ESP32)/test/fakes -I$(ESP32)/src
MEGA_SOURCES = mega_board.cpp $(MEGA)/test/rig.cpp $(filter-out %/i2c_bitbang.cpp,$(wildcard $(MEGA)/src/*.cpp))
ESP32_SOURCES = esp32_board.cpp $(ESP32)/test/fakes/fake_board.cpp $(wildcard $(ESP32)/src/*.cpp)
HEADERS = board.hpp $(wildcard $(MEGA)/src/*.hpp $(MEGA)/test/*.hpp $(MEGA)/test/stubs/*.h \
            $(ESP32)/src/*.hpp $(ESP32)/test/fakes/*.h*)

.PHONY: test clean
test: build/test_link build/mega.so build/esp32.so
	./build/test_link build/mega.so build/esp32.so

build/mega.so: $(MEGA_SOURCES) $(HEADERS) Makefile | build
	$(CXX) $(BOARD_FLAGS) $(MEGA_FLAGS) $(MEGA_SOURCES) -o $@

build/esp32.so: $(ESP32_SOURCES) $(HEADERS) Makefile | build
	$(CXX) $(BOARD_FLAGS) $(ESP32_FLAGS) $(ESP32_SOURCES) -o $@

build/test_link: test_link.cpp board.hpp Makefile | build
	$(CXX) $(CXXFLAGS) $< -ldl -o $@

build:
	mkdir -p $@

clean:
	rm -rf build
