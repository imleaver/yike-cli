CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++20 -Wall -Wextra
PREFIX   ?= $(HOME)/.local
BIN      := build/yike
HDRS     := $(wildcard src/*.hpp)

all: $(BIN)

$(BIN): src/main.cpp $(HDRS) Makefile
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -isystem third_party src/main.cpp -o $@ -lcurl

test: $(BIN)
	./tests/offline.sh $(BIN)

install: $(BIN)
	@mkdir -p "$(PREFIX)/bin"
	install -m 755 $(BIN) "$(PREFIX)/bin/yike"

clean:
	rm -rf build

.PHONY: all test install clean
