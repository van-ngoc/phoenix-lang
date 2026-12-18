#include <stdio.h>
#include <time.h>

typedef struct {
    clock_t start_compile;
    clock_t end_compile;
    clock_t start_exec;
    clock_t end_exec;
} Benchmark;

void print_metrics(Benchmark b) {
    double comp_time = (double)(b.end_compile - b.start_compile) / CLOCKS_PER_SEC;
    double exec_time = (double)(b.end_exec - b.start_exec) / CLOCKS_PER_SEC;
    
    printf("\n--- PERFORMANCE METRICS ---\n");
    printf("Compilation: %.6f ms\n", comp_time * 1000);
    printf("Execution:   %.6f ms\n", exec_time * 1000);
}