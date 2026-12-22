
#include <string.h>
#include <openssl/ssl.h>

// Intégration TLS dans le module réseau
void tls_socket_send(SSL* ssl, const char* data) {
    if (!ssl || !data) return;
    SSL_write(ssl, data, (int)strlen(data));
}

// Initialisation contextuelle
SSL_CTX* init_tls_context(void) {
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx) return NULL;
    SSL_CTX_use_certificate_file(ctx, "server.crt", SSL_FILETYPE_PEM);
    SSL_CTX_use_PrivateKey_file(ctx, "server.key", SSL_FILETYPE_PEM);
    return ctx;
}