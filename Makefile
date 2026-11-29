CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2
CPPFLAGS ?=
LDFLAGS ?=
READLINE_LIBS := $(shell pkg-config --libs readline)

ifeq ($(SANITIZE),1)
CFLAGS := -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
endif

CORE_SOURCES = src/core/sha256.c src/core/stage_queue.c src/core/hash_table.c src/core/repository.c
CLI_SOURCES = src/cli/parser.c src/cli/main.c
OBJECTS = $(CORE_SOURCES:.c=.o) $(CLI_SOURCES:.c=.o)

.PHONY: all clean test

all: roseta

roseta: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(READLINE_LIBS)

src/%.o: src/%.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

test: roseta src/tests/test_sha256 src/tests/test_stage_queue src/tests/test_hash_table src/tests/test_object_read src/tests/test_parser
	./src/tests/test_sha256
	./src/tests/test_stage_queue
	./src/tests/test_hash_table
	./src/tests/test_object_read
	./src/tests/test_parser
	python3 src/tests/test_phase1.py
	python3 src/tests/test_phase2.py

src/tests/test_sha256: src/tests/test_sha256.c src/core/sha256.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_stage_queue: src/tests/test_stage_queue.c src/core/stage_queue.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_hash_table: src/tests/test_hash_table.c src/core/hash_table.c src/core/sha256.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_object_read: src/tests/test_object_read.c $(CORE_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^

src/tests/test_parser: src/tests/test_parser.c src/cli/parser.c src/core/hash_table.c src/core/sha256.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

clean:
	rm -f $(OBJECTS) src/tests/test_sha256 src/tests/test_stage_queue src/tests/test_hash_table src/tests/test_object_read src/tests/test_parser roseta
