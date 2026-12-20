# 墨 (Mo) 语言 —— 构建
#
# 注意：本机（Procursus iOS）上未签名的二进制会被系统以 exit 137 杀掉，
# 因此链接后会用 ldid 打上 entitlements 再使用。若环境无 ldid，则跳过。

CXX      ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Isrc
LDFLAGS  ?=

BIN      := mo
BUILD    := build
SRCS     := $(wildcard src/*.cpp)
OBJS     := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SRCS))

LDDID    ?= $(shell command -v ldid 2>/dev/null)
ENTITLE  ?= $(HOME)/workspace/share/entitlements.plist

all: $(BIN)

$(BIN): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)
	@if [ -n "$(LDDID)" ] && [ -f "$(ENTITLE)" ]; then \
		$(LDDID) -S"$(ENTITLE)" $@ && echo "  signed: $@"; \
	fi

$(BUILD)/%.o: src/%.cpp src/mo.hpp src/vm.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD) $(BIN)

test: $(BIN)
	./run-tests.sh

.PHONY: all clean test
