// src/hash_manager.c : Génération de signature SHA-256 pour le cache (OpenSSL 3 EVP)
#include <stdio.h>
#include <openssl/evp.h>

void calculate_source_hash(const char* filename, unsigned char* output) {
    FILE* f = fopen(filename, "rb");
    if (!f) return;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) {
        fclose(f);
        return;
    }
    EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
    unsigned char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        EVP_DigestUpdate(ctx, buf, n);
    }
    unsigned int out_len = 0;
    EVP_DigestFinal_ex(ctx, output, &out_len);
    EVP_MD_CTX_free(ctx);
    fclose(f);
}