CC=gcc
CFLAGS=-Iinclude -pthread

SRC=src/shm_region.c src/shm_lock_generic.c src/shm_segment.c
OBJ=$(SRC:.c=.o)

all: demo

demo: $(OBJ) examples/demo.c
	$(CC) $(CFLAGS) $^ -o demo

clean:
	rm -f src/*.o demo