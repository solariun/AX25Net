# ============================================================================
#  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
#  SPDX-License-Identifier: MIT
# ----------------------------------------------------------------------------
#  make            the library (build/lib/libax25net.a) and bin/ax25net
#  make test       every tests/test_*.cpp, then check-no-render
#  make install    bin/ax25net to $(PREFIX)/bin (default /usr/local)
#  Variables: CXX, CXXFLAGS, PREFIX, AX25TK=path (default
#  external/AX25Toolkit: AX.25 and KISS), GRAPHICX=path (default
#  external/Graphicx: the TUI's widgets), UPDATE=0 (do not fetch / update the
#  git submodules first, which every make does by default)
# ============================================================================
# Submodules: `make` fetches / updates them (recursively) first; `make UPDATE=0` leaves them alone.
UPDATE ?= 1
ifeq ($(UPDATE),1)
ifneq ($(wildcard .git),)
SUBMODULES_UPDATED := $(shell git submodule sync --recursive >/dev/null 2>&1; git submodule update --init --recursive >/dev/null 2>&1 || echo "warning: git submodule update failed (offline?); building with the submodules as they are; UPDATE=0 skips this" >&2)
endif
endif

AX25TK   ?= external/AX25Toolkit
GRAPHICX ?= external/Graphicx
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++11 -Wall -Wextra -Wpedantic -MMD -MP -Isrc -I$(AX25TK)/lib -pthread
APPFLAGS := -I$(GRAPHICX)/include -isystem $(GRAPHICX)/third_party
PREFIX   ?= /usr/local

UNAME := $(shell uname -s)
ifeq ($(UNAME),Linux)
  SYSLIBS := -pthread -lutil
else
  SYSLIBS := -pthread
endif

NET_SRCS := $(wildcard src/core/*.cpp src/stack/*.cpp src/services/*.cpp src/irc/*.cpp src/ip/*.cpp)
APP_SRCS := $(filter-out src/app/main.cpp,$(wildcard src/app/*.cpp))
GFX_SRCS := $(wildcard $(GRAPHICX)/src/*.cpp)

LIB_NET := build/lib/libax25net.a
LIB_APP := build/lib/libax25net-app.a
LIB_GFX := build/lib/libgraphicx.a
AX25_OBJ := build/ax25tk/ax25lib.o

TESTS := $(patsubst tests/%.cpp,bin/%,$(wildcard tests/test_*.cpp))

.PHONY: all test install uninstall clean check-no-render
all: bin/ax25net

$(LIB_NET): $(patsubst %.cpp,build/%.o,$(NET_SRCS)) $(AX25_OBJ)
	@mkdir -p $(dir $@)
	rm -f $@ && ar rcs $@ $^

$(LIB_APP): $(patsubst %.cpp,build/%.o,$(APP_SRCS))
	@mkdir -p $(dir $@)
	rm -f $@ && ar rcs $@ $^

$(LIB_GFX): $(patsubst $(GRAPHICX)/%.cpp,build/gfx/%.o,$(GFX_SRCS))
	@mkdir -p $(dir $@)
	rm -f $@ && ar rcs $@ $^

$(AX25_OBJ): $(AX25TK)/lib/ax25lib.cpp $(AX25TK)/lib/ax25lib.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/gfx/%.o: $(GRAPHICX)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(APPFLAGS) -w -c $< -o $@

build/src/app/%.o: src/app/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(APPFLAGS) -c $< -o $@

build/tests/test_tui.o: tests/test_tui.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(APPFLAGS) -c $< -o $@

build/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

bin/ax25net: build/src/app/main.o $(LIB_APP) $(LIB_NET) $(LIB_GFX)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) $^ $(SYSLIBS) -o $@

bin/test_%: build/tests/test_%.o $(LIB_APP) $(LIB_NET) $(LIB_GFX)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) $^ $(SYSLIBS) -o $@

# test_process runs bin/ax25net itself
bin/test_process: | bin/ax25net

test: $(TESTS) check-no-render
	@mkdir -p build/logs; fail=0; for t in $(TESTS); do n=`basename $$t`; \
	  if ./$$t > build/logs/$$n.log 2>&1; then tail -1 build/logs/$$n.log; \
	  else grep FAIL build/logs/$$n.log; tail -1 build/logs/$$n.log; fail=1; fi; done; \
	  if [ $$fail = 0 ]; then echo "make test: every test passed"; else echo "make test: FAILED (see build/logs)"; exit 1; fi

# Optional: end to end over two SpeedX KISS TNCs on a simulated channel
# (needs SpeedX built: make there first).
SPEEDX ?= ../SpeedX
SPEEDX_LIBS := $(SPEEDX)/build/lib/libspeedx-link.a $(SPEEDX)/build/lib/libspeedx.a
.PHONY: test-speedx
test-speedx: $(LIB_APP) $(LIB_NET) $(LIB_GFX)
	@test -f $(SPEEDX)/build/lib/libspeedx-link.a || { echo "test-speedx: build SpeedX first (make -C $(SPEEDX)), or set SPEEDX=path"; exit 1; }
	@mkdir -p bin build/tests/speedx
	$(CXX) $(CXXFLAGS) -I$(SPEEDX)/src -c tests/speedx/test_speedx.cpp -o build/tests/speedx/test_speedx.o
	$(CXX) $(CXXFLAGS) build/tests/speedx/test_speedx.o $(LIB_APP) $(LIB_NET) $(LIB_GFX) $(SPEEDX_LIBS) $(SYSLIBS) -o bin/test_speedx
	./bin/test_speedx | tail -1

# The program draws nothing itself: every cell comes from Graphicx widgets.
check-no-render:
	@if grep -nE '\b(Painter|Canvas|Surface|DotCanvas)\b|: *public +(gfx::ui::)?Widget\b|onDrawBackground|onDrawOverlay|onLayout' src/app/*.cpp src/app/*.h 2>/dev/null; then \
	  echo "check-no-render: drawing code in src/app (use Graphicx widgets and layouts)"; exit 1; \
	else echo "check-no-render: src/app has no drawing code"; fi

install: bin/ax25net
	install -d $(PREFIX)/bin
	install -m 755 bin/ax25net $(PREFIX)/bin/ax25net

uninstall:
	rm -f $(PREFIX)/bin/ax25net

clean:
	rm -rf build bin

-include $(shell find build -name '*.d' 2>/dev/null)
