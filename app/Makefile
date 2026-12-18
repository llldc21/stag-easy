# StagEasy: native macOS app
ROOT := ..

CXX := clang++
CXXFLAGS := -std=c++20 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter \
            -Isrc -I$(ROOT)/src -I/opt/homebrew/include
OBJCXXFLAGS := $(CXXFLAGS) -fobjc-arc
LDFLAGS := -framework Cocoa -framework WebKit -framework AudioToolbox -framework CoreAudio \
           -framework CoreMIDI -framework UniformTypeIdentifiers -L/opt/homebrew/lib \
           -lfluidsynth -ljson-c

APP := build/StagEasy.app
BIN := $(APP)/Contents/MacOS/StagEasy
BUILD := build/obj

CORE_SRC := $(wildcard $(ROOT)/src/core/*.cpp) $(wildcard $(ROOT)/src/io/*.cpp)
APP_CPP := $(wildcard src/*.cpp)
APP_MM := $(wildcard src/*.mm)
OBJ := $(patsubst $(ROOT)/src/%.cpp,$(BUILD)/core/%.o,$(CORE_SRC)) \
       $(patsubst src/%.cpp,$(BUILD)/app/%.o,$(APP_CPP)) \
       $(patsubst src/%.mm,$(BUILD)/app/%.o,$(APP_MM))

UI_FILES := $(wildcard resources/ui/*) $(wildcard resources/ui/assets/*)

UI_DIR ?= ../ui

.PHONY: all app run test ui clean

all: app

ui:
	rm -rf resources/ui
	mkdir -p resources/ui
	cp -R $(UI_DIR)/dist/. resources/ui/

app: $(BIN) $(APP)/Contents/Info.plist
	@mkdir -p $(APP)/Contents/Resources/ui
	@cp -R resources/ui/. $(APP)/Contents/Resources/ui/
	@mkdir -p $(APP)/Contents/Resources
	@cp resources/StagEasy.icns $(APP)/Contents/Resources/StagEasy.icns
	@codesign --force --sign - $(APP) 2>/dev/null || true

run: app
	open $(APP)

test: app
	$(BIN) --selftest

$(BIN): $(OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJ) $(LDFLAGS)

$(APP)/Contents/Info.plist: Info.plist
	@mkdir -p $(dir $@)
	@cp Info.plist $@

$(BUILD)/core/%.o: $(ROOT)/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/app/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/app/%.o: src/%.mm
	@mkdir -p $(dir $@)
	$(CXX) $(OBJCXXFLAGS) -c $< -o $@

clean:
	rm -rf build
