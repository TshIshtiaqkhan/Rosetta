#ifndef ROSETTA_STAGE_QUEUE_H
#define ROSETTA_STAGE_QUEUE_H

#include "repository.h"

typedef struct {
    RosettaEntry *items;
    size_t capacity;
    size_t head;
    size_t count;
} RosettaStageQueue;

void rosetta_stage_queue_init(RosettaStageQueue *queue);
void rosetta_stage_queue_free(RosettaStageQueue *queue);
RosettaEntry *rosetta_stage_queue_at(RosettaStageQueue *queue, size_t index);
const RosettaEntry *rosetta_stage_queue_at_const(const RosettaStageQueue *queue, size_t index);
int rosetta_stage_queue_set(RosettaStageQueue *queue, const char *path, const char *hash);
int rosetta_stage_queue_delete(RosettaStageQueue *queue, const char *path);
int rosetta_stage_queue_pop(RosettaStageQueue *queue, RosettaEntry *entry);
void rosetta_stage_queue_remove(RosettaStageQueue *queue, size_t index);
size_t rosetta_stage_queue_find(const RosettaStageQueue *queue, const char *path);

#endif
