#ifndef JOURNAL_H
#define JOURNAL_H

#include <pthread.h>

#define JOURNAL_FILE "offline_journal.log"

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t cond_sync;
    int pending_count;
    int synced_count;
    int fd;
} Journal;

Journal* journal_init(void);
void journal_append(Journal *j, const char *op_id, const char *accion, const char *clave, const char *valor, int ttl);
void journal_close(Journal *j);

#endif