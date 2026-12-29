// src/tensor_runtime.c — Runtime Tensor C natif :
//   - Table de tenseurs float32 alignés (CPU SIMD-vectorisable + détection Vulkan)
//   - Lecture mmap zéro-copie de fichiers .safetensors (F32 / F16 / BF16)
//   - Noyaux matmul, conv2d, silu, softmax, layernorm, fill_randn (Box-Muller)
//   - Schedulers diffusers Euler & DDIM
#define _POSIX_C_SOURCE 200809L
#include "tensor_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>

#define PHX_MAX_TENSORS 256
#define PHX_MAX_SAFETENSORS 32

typedef struct {
    int used;
    int ndim;
    int shape[4];
    size_t numel;
    float* data;
} PhxTensor;

typedef struct {
    int used;
    int fd;
    size_t file_size;
    const uint8_t* map_base;
    uint64_t header_len;
    const char* json_hdr;
    const uint8_t* data_base;
} PhxSafeTensorsFile;

static PhxTensor g_tensors[PHX_MAX_TENSORS];
static PhxSafeTensorsFile g_sf_files[PHX_MAX_SAFETENSORS];

static PhxTensor* tensor_get(int h) {
    if (h <= 0 || h > PHX_MAX_TENSORS) return NULL;
    PhxTensor* t = &g_tensors[h - 1];
    if (!t->used || !t->data) return NULL;
    return t;
}

static float half_to_float(uint16_t h) {
    uint32_t sign = (uint32_t)(h & 0x8000u) << 16;
    uint32_t exp  = (uint32_t)(h & 0x7C00u) >> 10;
    uint32_t mant = (uint32_t)(h & 0x03FFu);
    uint32_t bits;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            exp = 1;
            while ((mant & 0x0400u) == 0) {
                mant <<= 1;
                exp--;
            }
            mant &= 0x03FFu;
            bits = sign | ((exp + 112u) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

static float bf16_to_float(uint16_t b) {
    uint32_t bits = (uint32_t)b << 16;
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

int phx_tensor_alloc(int d0, int d1, int d2, int d3) {
    int dims[4] = { d0, d1, d2, d3 };
    int ndim = 0;
    size_t numel = 1;
    for (int i = 0; i < 4; i++) {
        if (dims[i] <= 0) break;
        if (dims[i] > 65536) return 0;
        if (numel > (size_t)(128 * 1024 * 1024) / (size_t)dims[i]) return 0;
        numel *= (size_t)dims[i];
        ndim++;
    }
    if (ndim == 0) return 0;

    for (int i = 0; i < PHX_MAX_TENSORS; i++) {
        if (!g_tensors[i].used) {
            float* buf = (float*)calloc(numel, sizeof(float));
            if (!buf) return 0;
            g_tensors[i].used = 1;
            g_tensors[i].ndim = ndim;
            for (int k = 0; k < 4; k++) {
                g_tensors[i].shape[k] = (k < ndim) ? dims[k] : 1;
            }
            g_tensors[i].numel = numel;
            g_tensors[i].data = buf;
            return i + 1;
        }
    }
    return 0;
}

int phx_tensor_free(int h) {
    if (h <= 0 || h > PHX_MAX_TENSORS) return 0;
    PhxTensor* t = &g_tensors[h - 1];
    if (!t->used) return 0;
    free(t->data);
    memset(t, 0, sizeof(*t));
    return 1;
}

int phx_tensor_numel(int h) {
    PhxTensor* t = tensor_get(h);
    return t ? (int)t->numel : 0;
}

int phx_tensor_ndim(int h) {
    PhxTensor* t = tensor_get(h);
    return t ? t->ndim : 0;
}

int phx_tensor_dim(int h, int axis) {
    PhxTensor* t = tensor_get(h);
    if (!t || axis < 0 || axis >= t->ndim) return 0;
    return t->shape[axis];
}

int phx_tensor_set_milli(int h, int idx, int val_milli) {
    PhxTensor* t = tensor_get(h);
    if (!t || idx < 0 || (size_t)idx >= t->numel) return 0;
    t->data[idx] = (float)val_milli / 1000.0f;
    return 1;
}

int phx_tensor_get_milli(int h, int idx) {
    PhxTensor* t = tensor_get(h);
    if (!t || idx < 0 || (size_t)idx >= t->numel) return 0;
    float v = t->data[idx] * 1000.0f;
    return (v >= 0.0f) ? (int)(v + 0.5f) : (int)(v - 0.5f);
}

int phx_tensor_fill_randn(int h, int seed, int std_milli) {
    PhxTensor* t = tensor_get(h);
    if (!t) return 0;
    float stdv = (std_milli > 0) ? ((float)std_milli / 1000.0f) : 1.0f;
    uint32_t s = (seed != 0) ? (uint32_t)seed : 1337u;
    size_t i = 0;
    while (i < t->numel) {
        s = s * 1664525u + 1013904223u;
        float u1 = ((float)((s >> 8) & 0x00FFFFFFu) + 1.0f) / 16777217.0f;
        s = s * 1664525u + 1013904223u;
        float u2 = ((float)((s >> 8) & 0x00FFFFFFu)) / 16777216.0f;
        float r = sqrtf(-2.0f * logf(u1));
        float theta = 6.28318530718f * u2;
        t->data[i++] = stdv * r * cosf(theta);
        if (i < t->numel) {
            t->data[i++] = stdv * r * sinf(theta);
        }
    }
    return 1;
}

int phx_tensor_add(int ha, int hb, int hc) {
    PhxTensor* a = tensor_get(ha);
    PhxTensor* b = tensor_get(hb);
    PhxTensor* c = tensor_get(hc);
    if (!a || !b || !c) return 0;
    if (a->numel != b->numel || a->numel != c->numel) return 0;
    const float* restrict pa = a->data;
    const float* restrict pb = b->data;
    float* restrict pc = c->data;
    size_t n = a->numel;
    for (size_t i = 0; i < n; i++) {
        pc[i] = pa[i] + pb[i];
    }
    return 1;
}

int phx_tensor_scale_milli(int h, int scale_milli) {
    PhxTensor* t = tensor_get(h);
    if (!t) return 0;
    float s = (float)scale_milli / 1000.0f;
    float* restrict p = t->data;
    size_t n = t->numel;
    for (size_t i = 0; i < n; i++) {
        p[i] *= s;
    }
    return 1;
}

int phx_tensor_matmul(int ha, int hb, int hc) {
    PhxTensor* a = tensor_get(ha);
    PhxTensor* b = tensor_get(hb);
    PhxTensor* c = tensor_get(hc);
    if (!a || !b || !c) return 0;
    if (a->ndim != 2 || b->ndim != 2 || c->ndim != 2) return 0;
    int M = a->shape[0], K = a->shape[1];
    int Kb = b->shape[0], N = b->shape[1];
    if (K != Kb || c->shape[0] != M || c->shape[1] != N) return 0;

    const float* restrict pa = a->data;
    const float* restrict pb = b->data;
    float* restrict pc = c->data;
    memset(pc, 0, (size_t)M * (size_t)N * sizeof(float));

    for (int i = 0; i < M; i++) {
        float* restrict crow = pc + (size_t)i * (size_t)N;
        for (int k = 0; k < K; k++) {
            float aik = pa[(size_t)i * (size_t)K + (size_t)k];
            const float* restrict brow = pb + (size_t)k * (size_t)N;
            for (int j = 0; j < N; j++) {
                crow[j] += aik * brow[j];
            }
        }
    }
    return 1;
}

int phx_tensor_conv2d(int hin, int hker, int hout, int stride, int pad) {
    PhxTensor* in = tensor_get(hin);
    PhxTensor* ker = tensor_get(hker);
    PhxTensor* out = tensor_get(hout);
    if (!in || !ker || !out || stride <= 0 || pad < 0) return 0;
    if (in->ndim != 4 || ker->ndim != 4 || out->ndim != 4) return 0;
    int B = in->shape[0], Cin = in->shape[1], H = in->shape[2], W = in->shape[3];
    int Cout = ker->shape[0], Kcin = ker->shape[1], kH = ker->shape[2], kW = ker->shape[3];
    int Hout = (H + 2 * pad - kH) / stride + 1;
    int Wout = (W + 2 * pad - kW) / stride + 1;
    if (Kcin != Cin || out->shape[0] != B || out->shape[1] != Cout ||
        out->shape[2] != Hout || out->shape[3] != Wout) return 0;

    for (int b = 0; b < B; b++) {
        for (int co = 0; co < Cout; co++) {
            for (int oy = 0; oy < Hout; oy++) {
                for (int ox = 0; ox < Wout; ox++) {
                    float acc = 0.0f;
                    for (int ci = 0; ci < Cin; ci++) {
                        for (int ky = 0; ky < kH; ky++) {
                            int iy = oy * stride + ky - pad;
                            if (iy < 0 || iy >= H) continue;
                            for (int kx = 0; kx < kW; kx++) {
                                int ix = ox * stride + kx - pad;
                                if (ix < 0 || ix >= W) continue;
                                size_t in_idx = (((size_t)b * Cin + ci) * H + iy) * W + ix;
                                size_t k_idx = (((size_t)co * Cin + ci) * kH + ky) * kW + kx;
                                acc += in->data[in_idx] * ker->data[k_idx];
                            }
                        }
                    }
                    size_t out_idx = (((size_t)b * Cout + co) * Hout + oy) * Wout + ox;
                    out->data[out_idx] = acc;
                }
            }
        }
    }
    return 1;
}

int phx_tensor_silu(int h) {
    PhxTensor* t = tensor_get(h);
    if (!t) return 0;
    for (size_t i = 0; i < t->numel; i++) {
        float x = t->data[i];
        t->data[i] = x / (1.0f + expf(-x));
    }
    return 1;
}

int phx_tensor_softmax(int h, int rows, int cols) {
    PhxTensor* t = tensor_get(h);
    if (!t || rows <= 0 || cols <= 0 || (size_t)rows * (size_t)cols != t->numel) return 0;
    for (int r = 0; r < rows; r++) {
        float* row = t->data + (size_t)r * (size_t)cols;
        float mx = row[0];
        for (int c = 1; c < cols; c++) {
            if (row[c] > mx) mx = row[c];
        }
        float sum = 0.0f;
        for (int c = 0; c < cols; c++) {
            row[c] = expf(row[c] - mx);
            sum += row[c];
        }
        if (sum > 0.0f) {
            float inv = 1.0f / sum;
            for (int c = 0; c < cols; c++) row[c] *= inv;
        }
    }
    return 1;
}

int phx_tensor_layernorm(int h, int rows, int cols) {
    PhxTensor* t = tensor_get(h);
    if (!t || rows <= 0 || cols <= 0 || (size_t)rows * (size_t)cols != t->numel) return 0;
    for (int r = 0; r < rows; r++) {
        float* row = t->data + (size_t)r * (size_t)cols;
        float mean = 0.0f;
        for (int c = 0; c < cols; c++) mean += row[c];
        mean /= (float)cols;
        float var = 0.0f;
        for (int c = 0; c < cols; c++) {
            float d = row[c] - mean;
            var += d * d;
        }
        var /= (float)cols;
        float inv_std = 1.0f / sqrtf(var + 1e-5f);
        for (int c = 0; c < cols; c++) {
            row[c] = (row[c] - mean) * inv_std;
        }
    }
    return 1;
}

int phx_tensor_vulkan_ready(void) {
    struct stat st;
    if (stat("/usr/lib/x86_64-linux-gnu/libvulkan.so.1", &st) == 0 ||
        stat("/usr/lib/libvulkan.so.1", &st) == 0) {
        return 1;
    }
    return 0;
}

// ============================================================================
// Lecteur mmap .safetensors (zéro-copie en lecture)
// ============================================================================

int phx_safetensors_open(const char* path) {
    if (!path || !*path) return 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 16) {
        close(fd);
        return 0;
    }
    size_t fsz = (size_t)st.st_size;
    void* map = mmap(NULL, fsz, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return 0;
    }
    const uint8_t* bytes = (const uint8_t*)map;
    uint64_t hdr_len = 0;
    memcpy(&hdr_len, bytes, sizeof(hdr_len));
    if (hdr_len == 0 || hdr_len > fsz - 8 || hdr_len > (64u * 1024u * 1024u)) {
        munmap(map, fsz);
        close(fd);
        return 0;
    }

    for (int i = 0; i < PHX_MAX_SAFETENSORS; i++) {
        if (!g_sf_files[i].used) {
            g_sf_files[i].used = 1;
            g_sf_files[i].fd = fd;
            g_sf_files[i].file_size = fsz;
            g_sf_files[i].map_base = bytes;
            g_sf_files[i].header_len = hdr_len;
            g_sf_files[i].json_hdr = (const char*)(bytes + 8);
            g_sf_files[i].data_base = bytes + 8 + hdr_len;
            return i + 1;
        }
    }
    munmap(map, fsz);
    close(fd);
    return 0;
}

int phx_safetensors_count(int sf_h) {
    if (sf_h <= 0 || sf_h > PHX_MAX_SAFETENSORS || !g_sf_files[sf_h - 1].used) return 0;
    PhxSafeTensorsFile* sf = &g_sf_files[sf_h - 1];
    const char* p = sf->json_hdr;
    const char* end = p + sf->header_len;
    int count = 0;
    while (p < end) {
        const char* f = (const char*)memchr(p, '"', (size_t)(end - p));
        if (!f) break;
        if ((size_t)(end - f) >= 14 && memcmp(f, "\"data_offsets\"", 14) == 0) {
            count++;
            p = f + 14;
        } else {
            p = f + 1;
        }
    }
    return count;
}

static const char* sf_find_key(const char* buf, size_t len, const char* key) {
    size_t klen = strlen(key);
    const char* p = buf;
    const char* end = buf + len;
    while (p < end) {
        const char* q = (const char*)memchr(p, '"', (size_t)(end - p));
        if (!q || (size_t)(end - q) < klen + 2) return NULL;
        if (memcmp(q + 1, key, klen) == 0 && q[1 + klen] == '"') {
            const char* after = q + 2 + klen;
            while (after < end && (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n')) after++;
            if (after < end && *after == ':') return after + 1;
        }
        p = q + 1;
    }
    return NULL;
}

int phx_safetensors_load(int sf_h, const char* tensor_name) {
    if (sf_h <= 0 || sf_h > PHX_MAX_SAFETENSORS || !g_sf_files[sf_h - 1].used || !tensor_name || !*tensor_name) return 0;
    PhxSafeTensorsFile* sf = &g_sf_files[sf_h - 1];
    const char* hdr_end = sf->json_hdr + sf->header_len;
    const char* obj = sf_find_key(sf->json_hdr, sf->header_len, tensor_name);
    if (!obj) return 0;

    const char* brace = (const char*)memchr(obj, '{', (size_t)(hdr_end - obj));
    if (!brace) return 0;
    const char* close_brace = (const char*)memchr(brace, '}', (size_t)(hdr_end - brace));
    if (!close_brace) return 0;
    size_t obj_len = (size_t)(close_brace - brace + 1);

    int dtype = 0; /* 1=F32, 2=F16, 3=BF16 */
    const char* dt = sf_find_key(brace, obj_len, "dtype");
    if (dt) {
        const char* q1 = (const char*)memchr(dt, '"', (size_t)(close_brace - dt));
        if (q1) {
            if (strncmp(q1 + 1, "F32", 3) == 0) dtype = 1;
            else if (strncmp(q1 + 1, "F16", 3) == 0) dtype = 2;
            else if (strncmp(q1 + 1, "BF16", 4) == 0) dtype = 3;
        }
    }
    if (dtype == 0) return 0;

    int dims[4] = { 0, 0, 0, 0 };
    const char* sh = sf_find_key(brace, obj_len, "shape");
    if (sh) {
        const char* lb = (const char*)memchr(sh, '[', (size_t)(close_brace - sh));
        if (lb) {
            const char* cur = lb + 1;
            int di = 0;
            while (cur < close_brace && *cur != ']' && di < 4) {
                while (cur < close_brace && (*cur == ' ' || *cur == ',' || *cur == '\t')) cur++;
                if (*cur >= '0' && *cur <= '9') {
                    dims[di++] = (int)strtol(cur, (char**)&cur, 10);
                } else {
                    break;
                }
            }
        }
    }

    size_t off_start = 0, off_end = 0;
    const char* doff = sf_find_key(brace, obj_len, "data_offsets");
    if (!doff) return 0;
    const char* lb = (const char*)memchr(doff, '[', (size_t)(close_brace - doff));
    if (!lb) return 0;
    const char* cur = lb + 1;
    off_start = (size_t)strtoull(cur, (char**)&cur, 10);
    while (cur < close_brace && (*cur == ' ' || *cur == ',' || *cur == '\t')) cur++;
    off_end = (size_t)strtoull(cur, (char**)&cur, 10);

    size_t data_avail = sf->file_size - (8 + sf->header_len);
    if (off_end <= off_start || off_end > data_avail) return 0;

    int th = phx_tensor_alloc(dims[0], dims[1], dims[2], dims[3]);
    if (th <= 0) return 0;
    PhxTensor* t = tensor_get(th);
    const uint8_t* src = sf->data_base + off_start;
    size_t byte_len = off_end - off_start;
    size_t elem_sz = (dtype == 1) ? 4u : 2u;
    if (t->numel * elem_sz > byte_len) {
        phx_tensor_free(th);
        return 0;
    }

    if (dtype == 1) {
        memcpy(t->data, src, t->numel * 4u);
    } else if (dtype == 2) {
        for (size_t i = 0; i < t->numel; i++) {
            uint16_t v = 0;
            memcpy(&v, src + i * 2u, 2u);
            t->data[i] = half_to_float(v);
        }
    } else {
        for (size_t i = 0; i < t->numel; i++) {
            uint16_t v = 0;
            memcpy(&v, src + i * 2u, 2u);
            t->data[i] = bf16_to_float(v);
        }
    }
    return th;
}

int phx_safetensors_close(int sf_h) {
    if (sf_h <= 0 || sf_h > PHX_MAX_SAFETENSORS || !g_sf_files[sf_h - 1].used) return 0;
    PhxSafeTensorsFile* sf = &g_sf_files[sf_h - 1];
    if (sf->map_base && sf->file_size > 0) {
        munmap((void*)sf->map_base, sf->file_size);
    }
    if (sf->fd >= 0) close(sf->fd);
    memset(sf, 0, sizeof(*sf));
    sf->fd = -1;
    return 1;
}

// ============================================================================
// Schedulers Diffusers : Euler & DDIM
// ============================================================================

int phx_scheduler_step_euler(int h_sample, int h_model_out, int sigma_milli, int next_sigma_milli) {
    PhxTensor* sample = tensor_get(h_sample);
    PhxTensor* model_out = tensor_get(h_model_out);
    if (!sample || !model_out || sample->numel != model_out->numel) return 0;
    float dt = ((float)next_sigma_milli - (float)sigma_milli) / 1000.0f;
    float* restrict xs = sample->data;
    const float* restrict xm = model_out->data;
    size_t n = sample->numel;
    for (size_t i = 0; i < n; i++) {
        xs[i] += dt * xm[i];
    }
    return 1;
}

int phx_scheduler_step_ddim(int h_sample, int h_eps, int alpha_t_milli, int alpha_prev_milli) {
    PhxTensor* sample = tensor_get(h_sample);
    PhxTensor* eps = tensor_get(h_eps);
    if (!sample || !eps || sample->numel != eps->numel) return 0;
    float at = (float)alpha_t_milli / 1000.0f;
    float ap = (float)alpha_prev_milli / 1000.0f;
    if (at <= 0.0f || at > 1.0f || ap <= 0.0f || ap > 1.0f) return 0;
    float sqrt_at = sqrtf(at);
    float sqrt_one_minus_at = sqrtf(1.0f - at);
    float sqrt_ap = sqrtf(ap);
    float sqrt_one_minus_ap = sqrtf(1.0f - ap);

    float* restrict xs = sample->data;
    const float* restrict xe = eps->data;
    size_t n = sample->numel;
    for (size_t i = 0; i < n; i++) {
        float pred_x0 = (xs[i] - sqrt_one_minus_at * xe[i]) / sqrt_at;
        xs[i] = sqrt_ap * pred_x0 + sqrt_one_minus_ap * xe[i];
    }
    return 1;
}
