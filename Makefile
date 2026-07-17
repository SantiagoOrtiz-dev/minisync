CC = gcc
CFLAGS = -Wall -Wextra -O2 -Wno-format-truncation -Wno-stringop-truncation
LDFLAGS = -lrt -pthread

SRC_DIR = src
BIN_SCAN = $(SRC_DIR)/scan
BIN_MONITOR = $(SRC_DIR)/monitor

.PHONY: all clean

all: $(BIN_SCAN) $(BIN_MONITOR)

$(BIN_SCAN): $(SRC_DIR)/scan.c
	$(CC) $(CFLAGS) -o $(BIN_SCAN) $(SRC_DIR)/scan.c

$(BIN_MONITOR): $(SRC_DIR)/monitor.c
	$(CC) $(CFLAGS) -o $(BIN_MONITOR) $(SRC_DIR)/monitor.c $(LDFLAGS)

clean:
	rm -f $(BIN_SCAN) $(BIN_MONITOR)
	rm -f sync.log
	rm -f /tmp/minisync_log.fifo
