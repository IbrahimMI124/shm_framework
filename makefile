CC=gcc
CFLAGS=-Iinclude -pthread

SRC=src/shm_region.c src/shm_lock_generic.c src/shm_segment.c
OBJ=$(SRC:.c=.o)

all: demo master

demo: $(OBJ) examples/demo.c
	$(CC) $(CFLAGS) $^ -o demo

master: $(OBJ) examples/master.c
	$(CC) $(CFLAGS) $^ -o master

clean:
	rm -f src/*.o demo master