CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++20 -Wall -Wextra
PREFIX   ?= $(HOME)/.local
CURL_LIBS ?= -lcurl
BIN      := build/yike
HDRS     := $(wildcard src/*.hpp)

all: $(BIN)

$(BIN): src/main.cpp $(HDRS) Makefile
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -isystem third_party $(CURL_CFLAGS) src/main.cpp $(EXTRA_OBJS) -o $@ $(LDFLAGS) $(CURL_LIBS)

test: $(BIN)
	./tests/offline.sh $(BIN)

install: $(BIN)
	@mkdir -p "$(PREFIX)/bin"
	install -m 755 $(BIN) "$(PREFIX)/bin/yike"

clean:
	rm -rf build

.PHONY: all test install clean
