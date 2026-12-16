#define _POSIX_C_SOURCE 200809L
#include "stage_queue.h"

#include <stdlib.h>
#include <string.h>

#define MAX_QUEUE_ENTRIES 100000U

void rosetta_stage_queue_init(RosettaStageQueue *queue)
{
    memset(queue, 0, sizeof(*queue));
}

RosettaEntry *rosetta_stage_queue_at(RosettaStageQueue *queue, size_t index)
{
    return index < queue->count ? &queue->items[(queue->head + index) % queue->capacity] : NULL;
}

const RosettaEntry *rosetta_stage_queue_at_const(const RosettaStageQueue *queue, size_t index)
{
    return index < queue->count ? &queue->items[(queue->head + index) % queue->capacity] : NULL;
}

size_t rosetta_stage_queue_find(const RosettaStageQueue *queue, const char *path)
{
    for (size_t i = 0; i < queue->count; ++i) {
        const RosettaEntry *entry = rosetta_stage_queue_at_const(queue, i);
        if (strcmp(entry->path, path) == 0) return i;
    }
    return queue->count;
}

static int reserve(RosettaStageQueue *queue)
{
    if (queue->count == queue->capacity) {
        if (queue->capacity >= MAX_QUEUE_ENTRIES) return -1;
        size_t capacity = queue->capacity == 0 ? 8 : queue->capacity * 2;
        if (capacity > MAX_QUEUE_ENTRIES) capacity = MAX_QUEUE_ENTRIES;
        RosettaEntry *items = calloc(capacity, sizeof(*items));
        if (items == NULL) return -1;
        for (size_t i = 0; i < queue->count; ++i) items[i] = *rosetta_stage_queue_at(queue, i);
        free(queue->items);
        queue->items = items;
        queue->capacity = capacity;
        queue->head = 0;
    }
    return 0;
}

static int queue_append(RosettaStageQueue *queue, const char *path)
{
    if (reserve(queue) != 0) return -1;
    size_t index = (queue->head + queue->count) % queue->capacity;
    queue->items[index].path = strdup(path);
    if (queue->items[index].path == NULL) return -1;
    queue->count++;
    return (int)index;
}

int rosetta_stage_queue_set(RosettaStageQueue *queue, const char *path, const char *hash)
{
    size_t index = rosetta_stage_queue_find(queue, path);
    if (index == queue->count) {
        if (queue_append(queue, path) < 0) return -1;
        index = queue->count - 1;
    }
    RosettaEntry *entry = rosetta_stage_queue_at(queue, index);
    if (entry == NULL) return -1;
    memcpy(entry->hash, hash, 65);
    entry->deleted = 0;
    return 0;
}

int rosetta_stage_queue_delete(RosettaStageQueue *queue, const char *path)
{
    size_t index = rosetta_stage_queue_find(queue, path);
    if (index == queue->count) {
        if (queue_append(queue, path) < 0) return -1;
        index = queue->count - 1;
    }
    RosettaEntry *entry = rosetta_stage_queue_at(queue, index);
    entry->hash[0] = '\0';
    entry->deleted = 1;
    return 0;
}

int rosetta_stage_queue_pop(RosettaStageQueue *queue, RosettaEntry *entry)
{
    if (queue->count == 0) return -1;
    *entry = queue->items[queue->head];
    memset(&queue->items[queue->head], 0, sizeof(*queue->items));
    queue->head = (queue->head + 1) % queue->capacity;
    queue->count--;
    if (queue->count == 0) queue->head = 0;
    return 0;
}

void rosetta_stage_queue_remove(RosettaStageQueue *queue, size_t index)
{
    if (index >= queue->count) return;
    for (size_t i = index; i + 1 < queue->count; ++i) {
        RosettaEntry *target = rosetta_stage_queue_at(queue, i);
        RosettaEntry *source = rosetta_stage_queue_at(queue, i + 1);
        free(target->path);
        *target = *source;
        source->path = NULL;
    }
    RosettaEntry *last = rosetta_stage_queue_at(queue, queue->count - 1);
    free(last->path);
    memset(last, 0, sizeof(*last));
    queue->count--;
    if (queue->count == 0) queue->head = 0;
}

void rosetta_stage_queue_free(RosettaStageQueue *queue)
{
    for (size_t i = 0; i < queue->count; ++i) free(rosetta_stage_queue_at(queue, i)->path);
    free(queue->items);
    rosetta_stage_queue_init(queue);
}
