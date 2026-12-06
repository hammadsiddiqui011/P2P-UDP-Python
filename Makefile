# Build with g++ or clang++ (Linux, macOS, or Windows with MinGW-w64 / MSYS2).
#
#   make            build the peer, the tools and the tests into build/
#   make test       build and run the self-tests
#   make clean

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread
LDFLAGS  ?= -pthread
BUILD    := build

ifeq ($(OS),Windows_NT)
    EXE  := .exe
    LIBS := -lws2_32
else
    EXE  :=
    LIBS :=
endif

LIB_SOURCES := \
    src/common/Json.cpp \
    src/common/Sha256.cpp \
    src/common/Base64.cpp \
    src/common/Console.cpp \
    src/net/Address.cpp \
    src/net/UdpSocket.cpp \
    src/protocol/Protocol.cpp \
    src/peer/Config.cpp \
    src/peer/Membership.cpp \
    src/peer/ChatService.cpp \
    src/peer/FileInfo.cpp \
    src/peer/FileSharing.cpp \
    src/peer/PeerNode.cpp

LIB_OBJECTS  := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(LIB_SOURCES))
TOOL_SOURCES := $(wildcard tools/*.cpp)
TEST_SOURCES := $(wildcard tests/*.cpp)

PEER  := $(BUILD)/p2p_peer$(EXE)
TOOLS := $(patsubst tools/%.cpp,$(BUILD)/%$(EXE),$(TOOL_SOURCES))
TESTS := $(patsubst tests/%.cpp,$(BUILD)/%$(EXE),$(TEST_SOURCES))

all: $(PEER) $(TOOLS) $(TESTS)

$(BUILD)/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/libp2p.a: $(LIB_OBJECTS)
	ar rcs $@ $^

$(PEER): $(BUILD)/obj/src/main.o $(BUILD)/libp2p.a
	$(CXX) $(LDFLAGS) $^ -o $@ $(LIBS)

$(BUILD)/%$(EXE): $(BUILD)/obj/tools/%.o $(BUILD)/libp2p.a
	$(CXX) $(LDFLAGS) $^ -o $@ $(LIBS)

$(BUILD)/%$(EXE): $(BUILD)/obj/tests/%.o $(BUILD)/libp2p.a
	$(CXX) $(LDFLAGS) $^ -o $@ $(LIBS)

test: $(BUILD)/protocol_test$(EXE)
	./$(BUILD)/protocol_test$(EXE)

clean:
	rm -rf $(BUILD)

.PHONY: all test clean
.SECONDARY:
