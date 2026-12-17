# ============================================================
#  HeatControl — Makefile (для сборки из PowerShell / cmd)
#  Сборка: mingw32-make
#  Очистка: mingw32-make clean  (данные в build/data/ сохраняются)
# ============================================================

SHELL := CMD.exe

# --- Компилятор и флаги -------------------------------------
CXX      := g++
RC       := windres
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -mthreads -DNDEBUG -D_UNICODE -DUNICODE -D__WXMSW__ \
            -finput-charset=UTF-8 -fexec-charset=CP1251 \
            -MMD -MP
CPPFLAGS := -Iinclude \
            -IC:/wxWidgets/include \
            -IC:/wxWidgets/lib/gcc_lib/mswu \
            -Ithird_party/sqlite \
            -Ithird_party \
            -Ithird_party/wxpdfdoc/include

# --- Линковка -----------------------------------------------
LDFLAGS  := -mwindows -static -static-libgcc -static-libstdc++ \
            -LC:/wxWidgets/lib/gcc_lib
LIBS     := -lwxmsw32u_html -lwxmsw32u_core -lwxbase32u_xml -lwxbase32u_net -lwxbase32u \
            -lwxpng -lwxjpeg -lwxtiff -lwxzlib -lwxregexu -lwxexpat \
            -lcomctl32 -lole32 -loleaut32 -luuid -lshlwapi \
            -lws2_32 -lwinmm -lgdi32 -lgdiplus -lmsimg32 -luser32 -lshell32 \
            -lkernel32 -ladvapi32 -luxtheme -lversion -lwinspool -loleacc

# --- Каталоги -----------------------------------------------
BUILD_DIR := build
THIRD_DIR := third_party
TARGET    := $(BUILD_DIR)/HeatControl.exe

# --- Поиск исходников (без find, через wildcard) ------------
SRC_CPP := $(wildcard src/*.cpp) \
           $(wildcard src/app/*.cpp) \
           $(wildcard src/ui/*.cpp) \
           $(wildcard src/services/*.cpp) \
           $(wildcard src/data/*.cpp) \
           $(wildcard src/modbus/*.cpp) \
           $(wildcard src/utils/*.cpp)

SRC_C   := $(wildcard $(THIRD_DIR)/sqlite/sqlite3.c)

WXPDF_CPP := $(wildcard $(THIRD_DIR)/wxpdfdoc/src/*.cpp) \
             $(wildcard $(THIRD_DIR)/wxpdfdoc/src/crypto/*.cpp)

OBJ     := $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(SRC_CPP)) \
           $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(WXPDF_CPP)) \
           $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRC_C))

RC_SRC  := resources/HeatControl.rc
RC_OBJ  := $(BUILD_DIR)/resources/HeatControl_res.o
OBJ     += $(RC_OBJ)

# --- Файлы зависимостей (.d) от заголовков ------------------
DEP := $(OBJ:.o=.d)

# --- Цели ---------------------------------------------------
.PHONY: all clean debug

all: $(TARGET)

$(TARGET): $(OBJ)
	@if not exist "$(BUILD_DIR)" mkdir "$(BUILD_DIR)"
	$(CXX) $(OBJ) -o $@ $(LDFLAGS) $(LIBS)
	@chcp 65001 >nul & echo === Собрано: $@ ===

$(BUILD_DIR)/%.o: %.cpp
	@if not exist "$(@D)" mkdir "$(@D)"
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c $< -o $@

# База пишется и из UI, и из потока канала (телеметрия), поэтому SQLite
# нужен в режиме serialized (THREADSAFE=1, это и есть значение по умолчанию).
# С THREADSAFE=0 мьютексов нет и страницы базы повреждаются.
$(BUILD_DIR)/%.o: %.c
	@if not exist "$(@D)" mkdir "$(@D)"
	gcc -O2 -DNDEBUG -DSQLITE_THREADSAFE=1 -MMD -MP $(CPPFLAGS) -c $< -o $@

# Иконка приложения в exe: ярлык Windows берёт её из ресурса ICON.
$(RC_OBJ): $(RC_SRC) resources/icons/tmr251.ico
	@if not exist "$(@D)" mkdir "$(@D)"
	$(RC) -O coff -i $< -o $@

# Очистка удаляет объектники, .d и .exe, но НЕ трогает build/data/
clean:
	@chcp 65001 >nul & echo === Очистка build/ (данные в build/data/ сохраняются) ===
	-if exist "$(BUILD_DIR)\src"         rmdir /S /Q "$(BUILD_DIR)\src"
	-if exist "$(BUILD_DIR)\third_party" rmdir /S /Q "$(BUILD_DIR)\third_party"
	-if exist "$(BUILD_DIR)\resources"   rmdir /S /Q "$(BUILD_DIR)\resources"
	-if exist "$(TARGET)"                del /Q "$(TARGET)"

debug:
	@echo BUILD_DIR=[$(BUILD_DIR)]
	@echo TARGET=[$(TARGET)]
	@echo SRC_CPP=[$(SRC_CPP)]
	@echo SRC_C=[$(SRC_C)]
	@echo OBJ=[$(OBJ)]
	@echo DEP=[$(DEP)]

# Подключаем файлы зависимостей (создаются автоматически при сборке)
-include $(DEP)
