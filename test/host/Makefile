# Test unitari su PC del componente "protocols" (nessuna dipendenza ESP-IDF).
#   make -C test/host
CXX ?= g++
CXXFLAGS ?= -std=c++17 -O1 -g -Wall -Wextra -I../../components/protocols/include
SRCS := $(wildcard ../../components/protocols/src/*.cpp) $(wildcard *.cpp)

all: build/tests
	./build/tests

build/tests: $(SRCS) $(wildcard ../../components/protocols/include/protocols/*.h) test.h fanlamp_vectors.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ $(SRCS)

clean:
	rm -rf build
.PHONY: all clean
