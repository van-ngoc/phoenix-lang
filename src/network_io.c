
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

// Wrapper FFI pour créer un socket
void native_socket_create(int* stack, int count) {
    (void)count;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    stack[0] = s; // On retourne le descripteur de fichier à la VM
}

// Wrapper FFI pour lier le socket
void native_socket_bind(int* stack, int count) {
    (void)count;
    int s = stack[0];
    int port = stack[1];
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;
    bind(s, (struct sockaddr*)&addr, sizeof(addr));
}

void native_socket_listen(int* stack, int count) {
    (void)stack; (void)count;
}

void native_socket_accept(int* stack, int count) {
    (void)stack; (void)count;
}

void native_socket_send(int* stack, int count) {
    (void)stack; (void)count;
}
