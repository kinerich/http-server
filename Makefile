CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -std=c11
TARGET   = http-server
SRC      = src/http-server.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TARGET)

.PHONY: all clean
