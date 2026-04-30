# Host-side unit tests for partition_manager — pure C, no SDK.
CFLAGS  ?= -std=c99 -Wall -Wextra -Werror -g -O0
CFLAGS  += -I..
SRC      = ../partition_manager.c \
           ../storage_ops.c \
           fake_partition_table.c \
           mock_storage.c \
           test_partition_manager.c
BIN      = test_partition_manager

.PHONY: test clean
test: $(BIN)
	./$(BIN)

$(BIN): $(SRC) test_util.h ../partition_manager.h ../storage_ops.h
	$(CC) $(CFLAGS) $(SRC) -o $@

clean:
	rm -f $(BIN)
