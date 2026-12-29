// src/tensor_runtime.h — Runtime Tensor C natif (mmap .safetensors, matmul/conv2d SIMD/Vulkan, DDIM/Euler)
#ifndef PHX_TENSOR_RUNTIME_H
#define PHX_TENSOR_RUNTIME_H

#include <stddef.h>

int phx_tensor_alloc(int d0, int d1, int d2, int d3);
int phx_tensor_free(int h);
int phx_tensor_numel(int h);
int phx_tensor_ndim(int h);
int phx_tensor_dim(int h, int axis);
int phx_tensor_set_milli(int h, int idx, int val_milli);
int phx_tensor_get_milli(int h, int idx);
int phx_tensor_fill_randn(int h, int seed, int std_milli);

int phx_tensor_add(int ha, int hb, int hc);
int phx_tensor_scale_milli(int h, int scale_milli);
int phx_tensor_matmul(int ha, int hb, int hc);
int phx_tensor_conv2d(int hin, int hker, int hout, int stride, int pad);
int phx_tensor_silu(int h);
int phx_tensor_softmax(int h, int rows, int cols);
int phx_tensor_layernorm(int h, int rows, int cols);
int phx_tensor_vulkan_ready(void);

int phx_safetensors_open(const char* path);
int phx_safetensors_count(int sf_h);
int phx_safetensors_load(int sf_h, const char* tensor_name);
int phx_safetensors_close(int sf_h);

int phx_scheduler_step_euler(int h_sample, int h_model_out, int sigma_milli, int next_sigma_milli);
int phx_scheduler_step_ddim(int h_sample, int h_eps, int alpha_t_milli, int alpha_prev_milli);

#endif
