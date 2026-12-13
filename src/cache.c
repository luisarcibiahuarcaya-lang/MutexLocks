#include "cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned int hash(const char *key) {
    unsigned int h = 5381;
    int c;
    while ((c = *key++)) h = ((h << 5) + h) + c;
    return h % TABLE_SIZE;
}

static void remove_from_lru(Cache *c, Node *node) {
    if (node->prev) node->prev->next = node->next;
    else c->lru_head = node->next;

    if (node->next) node->next->prev = node->prev;
    else c->lru_tail = node->prev;

    node->prev = node->next = NULL;
}

static void add_to_lru_head(Cache *c, Node *node) {
    node->next = c->lru_head;
    node->prev = NULL;
    if (c->lru_head) c->lru_head->prev = node;
    c->lru_head = node;
    if (!c->lru_tail) c->lru_tail = node;
}

static void touch_lru(Cache *c, Node *node) {
    pthread_mutex_lock(&c->lru_mutex);
    c->mutex_acquisitions++;
    remove_from_lru(c, node);
    add_to_lru_head(c, node);
    pthread_mutex_unlock(&c->lru_mutex);
}

Cache* cache_create(size_t capacity) {
    Cache *c = calloc(1, sizeof(Cache));
    c->capacity = capacity;
    pthread_rwlock_init(&c->rwlock, NULL);
    pthread_mutex_init(&c->lru_mutex, NULL);
    return c;
}

static void free_node(Node *n) {
    free(n->key);
    free(n->json_val);
    free(n);
}

static bool cache_del_internal(Cache *c, const char *key) {
    unsigned int idx = hash(key);
    Node *curr = c->buckets[idx];
    Node *prev = NULL;

    while (curr) {
        if (strcmp(curr->key, key) == 0) {
            if (prev) prev->hnext = curr->hnext;
            else c->buckets[idx] = curr->hnext;

            pthread_mutex_lock(&c->lru_mutex);
            c->mutex_acquisitions++;
            remove_from_lru(c, curr);
            pthread_mutex_unlock(&c->lru_mutex);

            free_node(curr);
            c->count--;
            return true;
        }
        prev = curr;
        curr = curr->hnext;
    }
    return false;
}

bool cache_set(Cache *c, const char *key, const char *json_val, int ttl_sec) {
    pthread_rwlock_wrlock(&c->rwlock);
    c->rwlock_writes++;

    // Desalojar si la clave ya existe
    cache_del_internal(c, key);

    // Política LRU: Desalojar el último nodo si se alcanzó la capacidad
    if (c->count >= c->capacity && c->lru_tail) {
        c->evictions++;
        cache_del_internal(c, c->lru_tail->key);
    }

    Node *node = calloc(1, sizeof(Node));
    node->key = strdup(key);
    node->json_val = strdup(json_val);
    node->expires_at = (ttl_sec > 0) ? time(NULL) + ttl_sec : 0;

    unsigned int idx = hash(key);
    node->hnext = c->buckets[idx];
    c->buckets[idx] = node;

    pthread_mutex_lock(&c->lru_mutex);
    c->mutex_acquisitions++;
    add_to_lru_head(c, node);
    pthread_mutex_unlock(&c->lru_mutex);

    c->count++;
    pthread_rwlock_unlock(&c->rwlock);
    return true;
}

char* cache_get(Cache *c, const char *key, int *ttl_left) {
    pthread_rwlock_rdlock(&c->rwlock);

    unsigned int idx = hash(key);
    Node *curr = c->buckets[idx];
    char *result = NULL;
    bool expired = false;

    while (curr) {
        if (strcmp(curr->key, key) == 0) {
            time_t now = time(NULL);
            if (curr->expires_at != 0 && now > curr->expires_at) {
                expired = true;
            } else {
                touch_lru(c, curr);
                result = strdup(curr->json_val);
                if (ttl_left) {
                    *ttl_left = (curr->expires_at == 0) ? -1 : (int)(curr->expires_at - now);
                }
            }
            break;
        }
        curr = curr->hnext;
    }

    pthread_mutex_lock(&c->lru_mutex);
    c->mutex_acquisitions++;
    c->rwlock_reads++;
    if (result) c->hits++;
    else c->misses++;
    pthread_mutex_unlock(&c->lru_mutex);

    pthread_rwlock_unlock(&c->rwlock);

    if (expired) {
        pthread_rwlock_wrlock(&c->rwlock);
        c->rwlock_writes++;
        cache_del_internal(c, key);
        pthread_rwlock_unlock(&c->rwlock);
    }

    return result;
}

bool cache_del(Cache *c, const char *key) {
    pthread_rwlock_wrlock(&c->rwlock);
    c->rwlock_writes++;
    bool res = cache_del_internal(c, key);
    pthread_rwlock_unlock(&c->rwlock);
    return res;
}

void cache_destroy(Cache *c) {
    for (int i = 0; i < TABLE_SIZE; i++) {
        Node *curr = c->buckets[i];
        while (curr) {
            Node *tmp = curr;
            curr = curr->hnext;
            free_node(tmp);
        }
    }
    pthread_rwlock_destroy(&c->rwlock);
    pthread_mutex_destroy(&c->lru_mutex);
    free(c);
}
