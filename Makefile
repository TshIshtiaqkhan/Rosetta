CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -O2
PREFIX ?= /usr/local
DESTDIR ?=
CPPFLAGS ?=
LDFLAGS ?=
READLINE_LIBS := $(shell pkg-config --libs readline)

ifeq ($(SANITIZE),1)
CFLAGS := -std=c11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
endif

CORE_SOURCES = src/core/sha256.c src/core/stage_queue.c src/core/hash_table.c src/core/lock.c src/core/undo.c src/core/jobs.c src/core/config.c src/core/allocator.c src/core/lru.c src/core/compress.c src/core/diff.c src/core/size.c src/core/gc.c src/core/theme.c src/core/doctor.c src/core/bench.c src/core/graph.c src/core/watch.c src/core/autosave.c src/core/repository.c
CLI_SOURCES = src/cli/parser.c src/cli/shell_exec.c src/cli/main.c
UI_SOURCES = src/ui/pager.c src/ui/tui.c
OBJECTS = $(CORE_SOURCES:.c=.o) $(CLI_SOURCES:.c=.o) $(UI_SOURCES:.c=.o)
LDLIBS = -lm $(READLINE_LIBS)

.PHONY: all clean test install uninstall

all: rosetta

rosetta: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

src/%.o: src/%.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

test: rosetta src/tests/test_sha256 src/tests/test_stage_queue src/tests/test_hash_table src/tests/test_object_read src/tests/test_parser src/tests/test_allocator src/tests/test_lru src/tests/test_compress src/tests/test_theme src/tests/test_diff src/tests/test_jobs src/tests/test_shell_exec
	./src/tests/test_sha256
	./src/tests/test_stage_queue
	./src/tests/test_hash_table
	./src/tests/test_object_read
	./src/tests/test_parser
	./src/tests/test_allocator
	./src/tests/test_lru
	./src/tests/test_compress
	./src/tests/test_theme
	./src/tests/test_diff
	./src/tests/test_jobs
	./src/tests/test_shell_exec
	python3 src/tests/test_phase1.py
	python3 src/tests/test_phase2.py
	python3 src/tests/test_phase3.py
	python3 src/tests/test_phase4.py
	python3 src/tests/test_phase5.py
	python3 src/tests/test_phase6.py

src/tests/test_sha256: src/tests/test_sha256.c src/core/sha256.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_stage_queue: src/tests/test_stage_queue.c src/core/stage_queue.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_hash_table: src/tests/test_hash_table.c src/core/hash_table.c src/core/sha256.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_object_read: src/tests/test_object_read.c $(CORE_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^ -lm

src/tests/test_parser: src/tests/test_parser.c src/cli/parser.c src/core/hash_table.c src/core/sha256.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_allocator: src/tests/test_allocator.c src/core/allocator.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_lru: src/tests/test_lru.c src/core/lru.c src/core/allocator.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_compress: src/tests/test_compress.c src/core/compress.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^

src/tests/test_theme: src/tests/test_theme.c src/core/theme.c src/core/config.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $^ -lm

src/tests/test_diff: src/tests/test_diff.c $(CORE_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^ -lm

src/tests/test_jobs: src/tests/test_jobs.c $(CORE_SOURCES)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^ -lm

src/tests/test_shell_exec: src/tests/test_shell_exec.c src/cli/shell_exec.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^

install: rosetta
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 rosetta $(DESTDIR)$(PREFIX)/bin/rosetta

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/rosetta

clean:
	rm -f $(OBJECTS) src/tests/test_sha256 src/tests/test_stage_queue src/tests/test_hash_table src/tests/test_object_read src/tests/test_parser src/tests/test_allocator src/tests/test_lru src/tests/test_compress src/tests/test_theme src/tests/test_diff src/tests/test_jobs src/tests/test_shell_exec rosetta
