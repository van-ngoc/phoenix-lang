#include <pthread.h>
#include <stdio.h>

// Dummy implementation for mutex.c to make it compile
void mutex_demo() {
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    printf("Donnée protégée\n");
    pthread_mutex_unlock(&m);
}