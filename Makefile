# WinQuickTools Makefile (MinGW-w64 cross-compile on Linux or native MSYS2/MinGW on Windows)

MINGW_CXX ?= x86_64-w64-mingw32-g++
WINDRES   ?= x86_64-w64-mingw32-windres
HOST_CXX  ?= g++

BUILD_DIR := build
TARGET    := $(BUILD_DIR)/WinQuickTools.exe
TEST_BIN  := $(BUILD_DIR)/core_logic_test

CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Werror \
            -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
            -Isrc -Ires

LDFLAGS  := -mwindows -municode -static -static-libgcc -static-libstdc++ -s
LIBS     := -lgdiplus -lgdi32 -luser32 -ladvapi32 -lshell32 -lcomctl32 -loleaut32 -luuid -lole32 -lkernel32

SRCS := \
    src/main.cpp \
    src/main_window.cpp \
    src/core_logic.cpp \
    src/system_info.cpp \
    src/update_policy.cpp \
    src/update_tasks.cpp \
    src/windows_update.cpp \
    src/rdpclip.cpp

OBJS := $(patsubst src/%.cpp,$(BUILD_DIR)/%.o,$(SRCS))
RES_OBJ := $(BUILD_DIR)/app_res.o

.PHONY: all clean test check-imports

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

-include $(OBJS:.o=.d)

$(BUILD_DIR)/%.o: src/%.cpp Makefile | $(BUILD_DIR)
	$(MINGW_CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(RES_OBJ): res/app.rc res/app.manifest res/resource.h assets/app.ico | $(BUILD_DIR)
	$(WINDRES) -Ires res/app.rc -O coff -o $@

$(TARGET): $(OBJS) $(RES_OBJ)
	$(MINGW_CXX) $(OBJS) $(RES_OBJ) $(LDFLAGS) $(LIBS) -o $@

test: | $(BUILD_DIR)
	$(HOST_CXX) -std=c++17 -O2 -Wall -Wextra -Werror -Isrc tests/core_logic_test.cpp src/core_logic.cpp -o $(TEST_BIN)
	./$(TEST_BIN)

check-imports: $(TARGET)
	x86_64-w64-mingw32-objdump -p $(TARGET) | grep "DLL Name:"

clean:
	rm -rf $(BUILD_DIR)
