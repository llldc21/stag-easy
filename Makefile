CXX ?= clang++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra -Wpedantic -Wshadow

JSON_CFLAGS := $(patsubst -I%,-isystem %,$(shell pkg-config --cflags json-c))
JSON_LIBS := $(shell pkg-config --libs json-c)
CPPFLAGS += -Isrc $(JSON_CFLAGS)

BUILD := build
SRC := $(wildcard src/*/*.cpp)
OBJ := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SRC))
TEST_SRC := $(wildcard tests/*.cpp)
TEST_BIN := $(BUILD)/tests

.PHONY: all test clean
all: test

$(BUILD)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c $< -o $@

$(TEST_BIN): $(OBJ) $(TEST_SRC)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ $(OBJ) $(TEST_SRC) $(JSON_LIBS) -pthread

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -rf $(BUILD)
