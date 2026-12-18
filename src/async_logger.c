#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdbool.h>

#define MAX_LOG_QUEUE 1024

static char* log_queue[MAX_LOG_QUEUE];
static int queue_head = 0;
static int queue_tail = 0;

static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t log_cond = PTHREAD_COND_INITIALIZER;
static pthread_t worker_thread;
static FILE* log_file = NULL;
static bool running = false;

// Worker thread (tourne en arrière-plan)
void* log_worker(void* arg) {
    (void)arg; // Unused
    
    while (1) {
        pthread_mutex_lock(&log_mutex);
        
        while (queue_head == queue_tail && running) {
            pthread_cond_wait(&log_cond, &log_mutex);
        }
        
        if (!running && queue_head == queue_tail) {
            pthread_mutex_unlock(&log_mutex);
            break;
        }
        
        char* msg = log_queue[queue_head];
        queue_head = (queue_head + 1) % MAX_LOG_QUEUE;
        
        pthread_mutex_unlock(&log_mutex);
        
        if (msg) {
            if (log_file) {
                fprintf(log_file, "%s\n", msg);
                fflush(log_file);
            } else {
                // Fallback if no file is initialized
                printf("[ASYNC LOG] %s\n", msg);
            }
            free(msg);
        }
    }
    return NULL;
}

// Initialise le logger asynchrone
void async_logger_init(const char* filename) {
    if (filename) {
        log_file = fopen(filename, "a");
    }
    running = true;
    pthread_create(&worker_thread, NULL, log_worker, NULL);
}

// Arrête le logger proprement
void async_logger_stop() {
    pthread_mutex_lock(&log_mutex);
    running = false;
    pthread_cond_broadcast(&log_cond);
    pthread_mutex_unlock(&log_mutex);
    
    pthread_join(worker_thread, NULL);
    
    if (log_file) {
        fclose(log_file);
        log_file = NULL;
    }
}

// Dépôt ultra-rapide d'un message
void async_log(const char* message) {
    if (!running) return;
    
    char* msg_copy = strdup(message);
    if (!msg_copy) return;
    
    pthread_mutex_lock(&log_mutex);
    
    int next_tail = (queue_tail + 1) % MAX_LOG_QUEUE;
    if (next_tail == queue_head) {
        // La file est pleine, on abandonne le message
        free(msg_copy);
    } else {
        log_queue[queue_tail] = msg_copy;
        queue_tail = next_tail;
        pthread_cond_signal(&log_cond);
    }
    
    pthread_mutex_unlock(&log_mutex);
}