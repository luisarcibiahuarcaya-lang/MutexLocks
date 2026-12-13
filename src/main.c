#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>

#include "cJSON.h"
#include "cache.h"
#include "journal.h"

#define PORT_CLIENTS 8080
#define PORT_G7 3007
#define PORT_G13 3013

Cache *global_cache = NULL;
Journal *global_journal = NULL;
int server_fd = -1;
volatile sig_atomic_t keep_running = 1;

// Hilos de clientes atendiendose en este momento
static int clientes_activos = 0;
static pthread_mutex_t clientes_lock = PTHREAD_MUTEX_INITIALIZER;

void handle_sigint(int sig) {
    (void)sig;
    keep_running = 0;
    if (server_fd >= 0) close(server_fd);
}

bool try_connect(const char *ip, int port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return false;

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(port);
    inet_pton(AF_INET, ip, &serv_addr.sin_addr);

    struct timeval tv = {0, 150000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    int res = connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr));
    close(sock);
    return (res == 0);
}

bool check_port(int port) {
    return try_connect("127.0.0.1", port) || try_connect("172.28.176.1", port);
}

bool is_remote_online(void) {
    return check_port(PORT_G7) || check_port(PORT_G13);
}

void send_http_response(int client_fd, int status_code, const char *status_text, const char *json_body) {
    char header[512];
    int len = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n",
        status_code, status_text, strlen(json_body));

    send(client_fd, header, len, 0);
    send(client_fd, json_body, strlen(json_body), 0);
}

// El reenvio al servidor remoto aun no esta implementado: este hilo solo avisa
// y conserva el journal para no perder operaciones.
void* sync_worker(void *arg) {
    (void)arg;
    bool avisado = false;
    while (keep_running) {
        sleep(2);
        if (!keep_running) break;

        bool online = is_remote_online();
        pthread_mutex_lock(&global_journal->lock);
        int pendientes = global_journal->pending_count;
        pthread_mutex_unlock(&global_journal->lock);

        if (online && pendientes > 0 && !avisado) {
            printf("[SYNC-THREAD] Remoto disponible. %d operaciones siguen pendientes en el journal.\n", pendientes);
            fflush(stdout);
        }
        avisado = online && pendientes > 0;
    }
    return NULL;
}

void handle_client(int client_fd) {
    char buffer[16384];
    memset(buffer, 0, sizeof(buffer));
    ssize_t total_received = 0;

    while (total_received < (ssize_t)sizeof(buffer) - 1) {
        ssize_t n = recv(client_fd, buffer + total_received, sizeof(buffer) - 1 - total_received, 0);
        if (n <= 0) break;
        total_received += n;
        if (strstr(buffer, "\r\n\r\n")) break;
    }

    if (total_received <= 0) {
        close(client_fd);
        return;
    }

    char method[16], path[256];
    if (sscanf(buffer, "%15s %255s", method, path) < 2) {
        close(client_fd);
        return;
    }

    char *header_end = strstr(buffer, "\r\n\r\n");
    if (strcmp(method, "POST") == 0 && header_end) {
        char *cl_ptr = strstr(buffer, "Content-Length:");
        if (!cl_ptr) cl_ptr = strstr(buffer, "content-length:");
        int content_len = 0;
        if (cl_ptr) {
            sscanf(cl_ptr + 15, "%d", &content_len);
        }

        char *body_start = header_end + 4;
        ssize_t body_received = total_received - (body_start - buffer);

        while (body_received < content_len && total_received < (ssize_t)sizeof(buffer) - 1) {
            ssize_t n = recv(client_fd, buffer + total_received, sizeof(buffer) - 1 - total_received, 0);
            if (n <= 0) break;
            total_received += n;
            body_received += n;
        }
    }

    // 1. GET /api/status
    if (strcmp(method, "GET") == 0 && strncmp(path, "/api/status", 11) == 0) {
        bool remote = is_remote_online();
        cJSON *root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "servicio", "Servidor de Cache y Sincronizacion Offline");
        cJSON_AddStringToObject(root, "estado_conexion_remota", remote ? "ONLINE" : "OFFLINE");
        pthread_mutex_lock(&clientes_lock);
        int activos = clientes_activos;
        pthread_mutex_unlock(&clientes_lock);
        // hilo principal + hilo de sincronizacion + un hilo por cliente
        cJSON_AddNumberToObject(root, "hilos_activos", activos + 2);

        cJSON *met_cache = cJSON_CreateObject();
        cJSON_AddNumberToObject(met_cache, "entradas_actuales", global_cache->count);
        cJSON_AddNumberToObject(met_cache, "capacidad_maxima", global_cache->capacity);
        cJSON_AddNumberToObject(met_cache, "cache_hits", global_cache->hits);
        cJSON_AddNumberToObject(met_cache, "cache_misses", global_cache->misses);
        cJSON_AddNumberToObject(met_cache, "desalojos_lru", global_cache->evictions);
        cJSON_AddItemToObject(root, "metricas_cache", met_cache);

        cJSON *met_j = cJSON_CreateObject();
        cJSON_AddNumberToObject(met_j, "operaciones_pendientes_disco", global_journal->pending_count);
        cJSON_AddNumberToObject(met_j, "operaciones_sincronizadas_total", global_journal->synced_count);
        cJSON_AddItemToObject(root, "metricas_journal", met_j);

        cJSON *met_locks = cJSON_CreateObject();
        cJSON_AddNumberToObject(met_locks, "mutex_adquisiciones", global_cache->mutex_acquisitions);
        cJSON_AddNumberToObject(met_locks, "rwlock_lecturas_totales", global_cache->rwlock_reads);
        cJSON_AddNumberToObject(met_locks, "rwlock_escrituras_exclusivas", global_cache->rwlock_writes);
        cJSON_AddItemToObject(root, "sincronizacion_locks", met_locks);

        char *out = cJSON_PrintUnformatted(root);
        send_http_response(client_fd, 200, "OK", out);
        free(out);
        cJSON_Delete(root);
    }
    // 2. GET /api/cache?clave=...
    else if (strcmp(method, "GET") == 0 && strncmp(path, "/api/cache", 10) == 0) {
        char *q = strstr(path, "clave=");
        if (q) {
            char key[128];
            sscanf(q + 6, "%127[^& ]", key);
            int ttl_left = 0;

            struct timespec t_start, t_end;
            clock_gettime(CLOCK_MONOTONIC, &t_start);
            char *val = cache_get(global_cache, key, &ttl_left);
            clock_gettime(CLOCK_MONOTONIC, &t_end);
            double latencia_real_ms = (t_end.tv_sec - t_start.tv_sec) * 1000.0 +
                                      (t_end.tv_nsec - t_start.tv_nsec) / 1000000.0;

            cJSON *resp = cJSON_CreateObject();
            if (val) {
                cJSON_AddStringToObject(resp, "estado", "exito");
                cJSON_AddNumberToObject(resp, "codigo", 200);
                cJSON_AddStringToObject(resp, "origen_dato", "CACHE_HIT");
                cJSON_AddStringToObject(resp, "clave", key);
                cJSON *parsed_val = cJSON_Parse(val);
                cJSON_AddItemToObject(resp, "valor", parsed_val ? parsed_val : cJSON_CreateString(val));
                cJSON_AddNumberToObject(resp, "ttl_restante_seg", ttl_left);
                cJSON_AddNumberToObject(resp, "latencia_ms", latencia_real_ms);
                char *out = cJSON_PrintUnformatted(resp);
                send_http_response(client_fd, 200, "OK", out);
                free(out);
                free(val);
            } else {
                cJSON_AddStringToObject(resp, "estado", "no_encontrado");
                cJSON_AddNumberToObject(resp, "codigo", 404);
                cJSON_AddStringToObject(resp, "origen_dato", "CACHE_MISS");
                cJSON_AddStringToObject(resp, "mensaje", "Clave no encontrada o expirada");
                char *out = cJSON_PrintUnformatted(resp);
                send_http_response(client_fd, 404, "Not Found", out);
                free(out);
            }
            cJSON_Delete(resp);
        } else {
            send_http_response(client_fd, 400, "Bad Request", "{\"error\":\"Falta parametro clave\"}");
        }
    }

    // 3. POST /api/cache
    else if (strcmp(method, "POST") == 0 && strncmp(path, "/api/cache", 10) == 0) {
        char *body = strstr(buffer, "\r\n\r\n");
        if (body) {
            body += 4;
            cJSON *req = cJSON_Parse(body);
            if (req) {
                cJSON *op_item = cJSON_GetObjectItem(req, "op_id");
                cJSON *acc_item = cJSON_GetObjectItem(req, "accion");
                cJSON *key_item = cJSON_GetObjectItem(req, "clave");
                cJSON *val_item = cJSON_GetObjectItem(req, "valor");
                cJSON *ttl_item = cJSON_GetObjectItem(req, "ttl_segundos");

                const char *op_id = cJSON_GetStringValue(op_item);
                const char *accion = cJSON_GetStringValue(acc_item);
                const char *clave = cJSON_GetStringValue(key_item);
                char *valor_str = cJSON_PrintUnformatted(val_item);
                int ttl = ttl_item ? ttl_item->valueint : 0;

                if (clave && valor_str) {
                    cache_set(global_cache, clave, valor_str, ttl);

                    bool remote_up = is_remote_online();
                    journal_append(global_journal, op_id ? op_id : "op-gen", accion ? accion : "SET", clave, valor_str, ttl);

                    cJSON *resp = cJSON_CreateObject();
                    cJSON_AddStringToObject(resp, "estado", "pendiente_sincronizacion");
                    cJSON_AddNumberToObject(resp, "codigo", 202);
                    cJSON_AddStringToObject(resp, "modo", remote_up ? "ONLINE" : "OFFLINE");
                    cJSON_AddBoolToObject(resp, "sincronizado_remoto", false);
                    cJSON_AddStringToObject(resp, "op_id", op_id ? op_id : "op-gen");
                    cJSON_AddStringToObject(resp, "mensaje", "Guardado en cache y journal. Reenvio remoto pendiente.");
                    char *out = cJSON_PrintUnformatted(resp);
                    send_http_response(client_fd, 202, "Accepted", out);
                    free(out);
                    cJSON_Delete(resp);
                }
                else {
                    send_http_response(client_fd, 400, "Bad Request", "{\"error\":\"Faltan los campos clave y valor\"}");
                }
                free(valor_str);
                cJSON_Delete(req);
            } else {
                send_http_response(client_fd, 400, "Bad Request", "{\"error\":\"JSON invalido\"}");
            }
        } else {
            send_http_response(client_fd, 400, "Bad Request", "{\"error\":\"Cuerpo ausente\"}");
        }
    } else {
        send_http_response(client_fd, 404, "Not Found", "{\"error\":\"Ruta no encontrada\"}");
    }

    close(client_fd);
}

static void* client_thread(void *arg) {
    int fd = *(int *)arg;
    free(arg);
    handle_client(fd);

    pthread_mutex_lock(&clientes_lock);
    clientes_activos--;
    pthread_mutex_unlock(&clientes_lock);
    return NULL;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, handle_sigint);
    signal(SIGTERM, handle_sigint);

    global_cache = cache_create(100);
    global_journal = journal_init();

    pthread_t sync_tid;
    pthread_create(&sync_tid, NULL, sync_worker, NULL);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // solo 127.0.0.1: no se expone a la red
    address.sin_port = htons(PORT_CLIENTS);

    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("Fallo en bind");
        exit(EXIT_FAILURE);
    }

    listen(server_fd, 128);
    printf("[SERVIDOR DE CACHE] Escuchando en el puerto %d/TCP...\n", PORT_CLIENTS);
    fflush(stdout);

    while (keep_running) {
        struct sockaddr_in client_addr;
        socklen_t addrlen = sizeof(client_addr);
        int new_socket = accept(server_fd, (struct sockaddr *)&client_addr, &addrlen);
        if (new_socket < 0) {
            if (!keep_running) break;
            continue;
        }
        // Un cliente lento no debe retener su hilo para siempre
        struct timeval espera = {5, 0};
        setsockopt(new_socket, SOL_SOCKET, SO_RCVTIMEO, &espera, sizeof(espera));

        int *arg = malloc(sizeof(int));
        if (!arg) { close(new_socket); continue; }
        *arg = new_socket;

        pthread_mutex_lock(&clientes_lock);
        clientes_activos++;
        pthread_mutex_unlock(&clientes_lock);

        pthread_t tid;
        if (pthread_create(&tid, NULL, client_thread, arg) != 0) {
            pthread_mutex_lock(&clientes_lock);
            clientes_activos--;
            pthread_mutex_unlock(&clientes_lock);
            close(new_socket);
            free(arg);
            continue;
        }
        pthread_detach(tid);
    }

    printf("\n[APAGADO] Limpiando estructuras...\n");
    pthread_join(sync_tid, NULL);
    for (;;) {
        pthread_mutex_lock(&clientes_lock);
        int activos = clientes_activos;
        pthread_mutex_unlock(&clientes_lock);
        if (activos == 0) break;
        usleep(50000);
    }
    cache_destroy(global_cache);
    journal_close(global_journal);
    return 0;
}