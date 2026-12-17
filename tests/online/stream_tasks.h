#pragma once
/* Host-only FreeRTOS queue and task fakes shared by music and radio. */
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

static atomic_uint s_tasks;
struct test_stream {
    pthread_mutex_t lock;
    pthread_cond_t space;
    unsigned char *data;
    size_t capacity, read, count;
};
static void sleep_us(long us)
{
    struct timespec ts = {.tv_sec = us / 1000000, .tv_nsec = (us % 1000000) * 1000};
    nanosleep(&ts, NULL);
}
void vTaskDelay(unsigned ticks) { sleep_us((long)ticks * 100); }
struct task_entry { void (*entry)(void *); void *arg; };
static void *run_task(void *value)
{
    struct task_entry task = *(struct task_entry *)value;
    free(value);
    task.entry(task.arg);
    return NULL;
}
int xTaskCreate(void (*entry)(void *), const char *name, unsigned stack, void *arg, unsigned priority, void *handle)
{
    (void)name; (void)stack; (void)priority; (void)handle;
    struct task_entry *task = malloc(sizeof(*task)); assert(task);
    task->entry = entry; task->arg = arg;
    pthread_t thread;
    atomic_fetch_add(&s_tasks, 1);
    assert(pthread_create(&thread, NULL, run_task, task) == 0);
    assert(pthread_detach(thread) == 0);
    return pdPASS;
}
void vTaskDelete(void *handle)
{
    (void)handle;
    atomic_fetch_sub(&s_tasks, 1);
    pthread_exit(NULL);
}
StreamBufferHandle_t xStreamBufferCreate(size_t capacity, size_t trigger)
{
    (void)trigger;
    struct test_stream *s = calloc(1, sizeof(*s)); assert(s);
    s->data = malloc(capacity); assert(s->data); s->capacity = capacity;
    assert(pthread_mutex_init(&s->lock, NULL) == 0);
    assert(pthread_cond_init(&s->space, NULL) == 0);
    return s;
}
void vStreamBufferDelete(StreamBufferHandle_t s)
{
    pthread_cond_destroy(&s->space); pthread_mutex_destroy(&s->lock);
    free(s->data); free(s);
}
size_t xStreamBufferSend(StreamBufferHandle_t s, const void *data, size_t count, unsigned ticks)
{
    pthread_mutex_lock(&s->lock);
    if (s->count == s->capacity && ticks) {
        struct timespec limit;
        clock_gettime(CLOCK_REALTIME, &limit);
        limit.tv_nsec += (long)ticks * 100000;
        limit.tv_sec += limit.tv_nsec / 1000000000; limit.tv_nsec %= 1000000000;
        pthread_cond_timedwait(&s->space, &s->lock, &limit);
    }
    size_t n = count < s->capacity - s->count ? count : s->capacity - s->count;
    for (size_t i = 0; i < n; ++i) s->data[(s->read + s->count + i) % s->capacity] = ((const unsigned char *)data)[i];
    s->count += n;
    pthread_mutex_unlock(&s->lock);
    return n;
}
size_t xStreamBufferReceive(StreamBufferHandle_t s, void *data, size_t count, unsigned ticks)
{
    (void)ticks;
    pthread_mutex_lock(&s->lock);
    size_t n = count < s->count ? count : s->count;
    for (size_t i = 0; i < n; ++i) ((unsigned char *)data)[i] = s->data[(s->read + i) % s->capacity];
    s->read = (s->read + n) % s->capacity; s->count -= n;
    pthread_cond_signal(&s->space); pthread_mutex_unlock(&s->lock);
    return n;
}
size_t xStreamBufferBytesAvailable(StreamBufferHandle_t s)
{
    pthread_mutex_lock(&s->lock); size_t count = s->count; pthread_mutex_unlock(&s->lock);
    return count;
}
