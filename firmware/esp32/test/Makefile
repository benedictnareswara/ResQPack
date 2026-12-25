# Host tests for the gateway firmware: make -C firmware/esp32/test
CXX ?= g++
CXXFLAGS ?= -O1 -g
CXXFLAGS += -std=gnu++17 -Wall -Wextra -Werror -MMD -MP
VECTORS := $(abspath ../../protocol-vectors.txt)
MODULES := bridge_line event_queue payload
OBJECTS := $(MODULES:%=build/%.o)

.PHONY: test clean
test: build/test_modules build/test_gateway
	./build/test_modules $(VECTORS)
	./build/test_gateway

build/test_modules: build/test_modules.o $(OBJECTS)
	$(CXX) $(LDFLAGS) $^ -o $@

build/test_gateway: build/test_gateway.o build/fake_board.o $(OBJECTS)
	$(CXX) $(LDFLAGS) $^ -o $@

build/%.o: ../src/%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/%.o: %.cpp | build
	$(CXX) $(CXXFLAGS) -I../src -Ifakes -c $< -o $@

build/%.o: fakes/%.cpp | build
	$(CXX) $(CXXFLAGS) -Ifakes -c $< -o $@

build:
	mkdir -p $@

clean:
	rm -rf build

-include $(wildcard build/*.d)
