#ifndef ROSETA_STAGE_QUEUE_H
#define ROSETA_STAGE_QUEUE_H

#include "repository.h"

typedef struct {
    RosetaEntry *items;
    size_t capacity;
    size_t head;
    size_t count;
} RosetaStageQueue;

void roseta_stage_queue_init(RosetaStageQueue *queue);
void roseta_stage_queue_free(RosetaStageQueue *queue);
RosetaEntry *roseta_stage_queue_at(RosetaStageQueue *queue, size_t index);
const RosetaEntry *roseta_stage_queue_at_const(const RosetaStageQueue *queue, size_t index);
int roseta_stage_queue_set(RosetaStageQueue *queue, const char *path, const char *hash);
int roseta_stage_queue_delete(RosetaStageQueue *queue, const char *path);
int roseta_stage_queue_pop(RosetaStageQueue *queue, RosetaEntry *entry);
void roseta_stage_queue_remove(RosetaStageQueue *queue, size_t index);
size_t roseta_stage_queue_find(const RosetaStageQueue *queue, const char *path);

#endif
