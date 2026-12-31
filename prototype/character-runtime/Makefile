CXX := g++
CXXFLAGS := -O2 -std=c++17 -Wall -Wextra
BIN := character_runtime

all: $(BIN)

$(BIN): main.cpp
	timeout 120 $(CXX) $(CXXFLAGS) -o $@ $<

test: $(BIN)
	timeout 30 ./$(BIN) test

bench: $(BIN)
	timeout 60 ./$(BIN) bench

clean:
	rm -f $(BIN) character_runtime.blob

.PHONY: all test bench clean
