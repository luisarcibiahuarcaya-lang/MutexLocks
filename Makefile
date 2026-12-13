CC = gcc
CFLAGS = -Wall -Wextra -pthread -O2 -Isrc

OBJS = src/main.o src/cache.o src/journal.o src/cJSON.o
TARGET = cache_server

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET) offline_journal.log