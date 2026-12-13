#include "journal.h"
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Journal* journal_init(void) {
    Journal *j = calloc(1, sizeof(Journal));
    pthread_mutex_init(&j->lock, NULL);
    pthread_cond_init(&j->cond_sync, NULL);
    j->fd = open(JOURNAL_FILE, O_CREAT | O_WRONLY | O_APPEND, 0644);
    if (j->fd < 0) {
        perror("Error al abrir journal.log");
    }
    return j;
}

void journal_append(Journal *j, const char *op_id, const char *accion, const char *clave, const char *valor, int ttl) {
    pthread_mutex_lock(&j->lock);

    // Se escribe cada operacion en una sola linea, del tamano que necesite
    int len = snprintf(NULL, 0, "%s|%s|%s|%s|%d\n", op_id, accion, clave, valor, ttl);
    char *entry = (len > 0) ? malloc((size_t)len + 1) : NULL;
    if (entry && j->fd >= 0) {
        snprintf(entry, (size_t)len + 1, "%s|%s|%s|%s|%d\n", op_id, accion, clave, valor, ttl);
        if (write(j->fd, entry, (size_t)len) == len) {
            fsync(j->fd);  // Persistencia directa en disco
            j->pending_count++;
        }
    }
    free(entry);

    // Señalizar al hilo de sincronización
    pthread_cond_signal(&j->cond_sync);
    pthread_mutex_unlock(&j->lock);
}

void journal_close(Journal *j) {
    if (j->fd >= 0) close(j->fd);
    pthread_mutex_destroy(&j->lock);
    pthread_cond_destroy(&j->cond_sync);
    free(j);
}