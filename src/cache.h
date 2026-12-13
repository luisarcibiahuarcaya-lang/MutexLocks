#ifndef CACHE_H
#define CACHE_H

#include <pthread.h>
#include <time.h>
#include <stdbool.h>
#include <stddef.h>

#define TABLE_SIZE 1024

typedef struct Node {
    char *key;
    char *json_val;
    time_t expires_at;
    struct Node *prev;
    struct Node *next;
    struct Node *hnext;
} Node;

typedef struct {
    Node *buckets[TABLE_SIZE];
    Node *lru_head;
    Node *lru_tail;
    size_t count;
    size_t capacity;
    pthread_rwlock_t rwlock;
    pthread_mutex_t lru_mutex;
    // Métricas del servicio
    long hits;
    long misses;
    long evictions;
    long mutex_acquisitions;
    long rwlock_reads;
    long rwlock_writes;
} Cache;

Cache* cache_create(size_t capacity);
void cache_destroy(Cache *c);
bool cache_set(Cache *c, const char *key, const char *json_val, int ttl_sec);
char* cache_get(Cache *c, const char *key, int *ttl_left);
bool cache_del(Cache *c, const char *key);

#endif