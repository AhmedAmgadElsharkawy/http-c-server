CC        := gcc
CFLAGS    := -Iinclude
TARGET    := build/http_c_server

SRC_DIR   := src
BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj
DOCS_DIR  := docs/doxygen

SRCS      := $(wildcard $(SRC_DIR)/*.c)
OBJS      := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SRCS))
DEPS      := $(OBJS:.o=.d)

.PHONY: all docs clean

all: $(TARGET)

$(TARGET): $(OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR) $(OBJ_DIR) $(DOCS_DIR):
	mkdir -p $@

docs: | $(DOCS_DIR)
	doxygen doxygen.txt

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
