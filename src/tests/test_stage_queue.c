#include "../core/stage_queue.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    RosettaStageQueue queue;
    rosetta_stage_queue_init(&queue);
    for (size_t i = 0; i < 20; ++i) {
        char path[32], hash[65];
        snprintf(path, sizeof(path), "file-%zu", i);
        memset(hash, 'a' + (int)(i % 26), 64);
        hash[64] = '\0';
        assert(rosetta_stage_queue_set(&queue, path, hash) == 0);
    }
    assert(queue.count == 20);
    assert(strcmp(rosetta_stage_queue_at_const(&queue, 0)->path, "file-0") == 0);
    assert(strcmp(rosetta_stage_queue_at_const(&queue, 19)->path, "file-19") == 0);
    assert(rosetta_stage_queue_set(&queue, "file-5", "0123456789012345678901234567890123456789012345678901234567890123") == 0);
    assert(strcmp(rosetta_stage_queue_at_const(&queue, 5)->hash, "0123456789012345678901234567890123456789012345678901234567890123") == 0);
    assert(strcmp(rosetta_stage_queue_at_const(&queue, 6)->path, "file-6") == 0);
    assert(rosetta_stage_queue_delete(&queue, "file-6") == 0);
    assert(rosetta_stage_queue_at_const(&queue, 6)->deleted);
    rosetta_stage_queue_remove(&queue, 2);
    assert(queue.count == 19);
    assert(strcmp(rosetta_stage_queue_at_const(&queue, 2)->path, "file-3") == 0);
    RosettaEntry popped;
    assert(rosetta_stage_queue_pop(&queue, &popped) == 0);
    assert(strcmp(popped.path, "file-0") == 0);
    free(popped.path);
    assert(rosetta_stage_queue_pop(&queue, &popped) == 0);
    assert(strcmp(popped.path, "file-1") == 0);
    free(popped.path);
    assert(rosetta_stage_queue_pop(&queue, &popped) == 0);
    assert(strcmp(popped.path, "file-3") == 0);
    free(popped.path);
    assert(rosetta_stage_queue_pop(&queue, &popped) == 0);
    assert(strcmp(popped.path, "file-4") == 0);
    free(popped.path);
    assert(rosetta_stage_queue_pop(&queue, &popped) == 0);
    assert(strcmp(popped.path, "file-5") == 0);
    free(popped.path);
    assert(rosetta_stage_queue_pop(&queue, &popped) == 0);
    assert(popped.deleted && strcmp(popped.path, "file-6") == 0);
    free(popped.path);
    while (rosetta_stage_queue_pop(&queue, &popped) == 0) free(popped.path);
    assert(rosetta_stage_queue_pop(&queue, &popped) != 0);
    rosetta_stage_queue_free(&queue);
    assert(queue.count == 0);
    return 0;
}
