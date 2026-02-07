#define _POSIX_C_SOURCE 199309L // Required for clock_gettime
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <string.h>
#include <unistd.h>
#include <sys/resource.h>

#define ITERATIONS 2000000 

// Shared Resources
volatile int inventory = 0;
volatile int total_swaps = 0;
double swap_overhead = 0;

// SYNCHRONIZATION OBJECT (The Lock)
pthread_mutex_t mutex;

// --- CPU UTILIZATION HELPERS (Linux /proc/stat) ---

typedef struct {
    unsigned long long user;
    unsigned long long nice;
    unsigned long long system;
    unsigned long long idle;
    unsigned long long iowait;
    unsigned long long irq;
    unsigned long long softirq;
    unsigned long long steal;
} CpuStats;

void GetCpuStats(CpuStats *stats) {
    FILE *fp = fopen("/proc/stat", "r");
    if (!fp) return;

    char buffer[1024];
    if (fgets(buffer, sizeof(buffer), fp)) {
        // Parse the "cpu" line: cpu  user nice system idle iowait irq softirq steal
        sscanf(buffer, "cpu  %llu %llu %llu %llu %llu %llu %llu %llu",
               &stats->user, &stats->nice, &stats->system,
               &stats->idle, &stats->iowait, &stats->irq,
               &stats->softirq, &stats->steal);
    }
    fclose(fp);
}

double CalculateCpuUsage(CpuStats *start, CpuStats *end) {
    // 1. Calculate Deltas
    // Idle Time = idle + iowait
    unsigned long long prevIdle = start->idle + start->iowait;
    unsigned long long currIdle = end->idle + end->iowait;

    // Non-Idle = user + nice + system + irq + softirq + steal
    unsigned long long prevNonIdle = start->user + start->nice + start->system + start->irq + start->softirq + start->steal;
    unsigned long long currNonIdle = end->user + end->nice + end->system + end->irq + end->softirq + end->steal;

    unsigned long long prevTotal = prevIdle + prevNonIdle;
    unsigned long long currTotal = currIdle + currNonIdle;

    // 2. Calculate Difference
    unsigned long long totalDelta = currTotal - prevTotal;
    unsigned long long idleDelta = currIdle - prevIdle;

    if (totalDelta == 0) return 0.0;

    // 3. Formula: 100 - ((Idle / Total) * 100)
    // This gives the percentage of time the CPU was BUSY
    double cpu_usage = (double)(totalDelta - idleDelta) / totalDelta * 100.0;
    return cpu_usage;
}

// --- REAL HARDWARE BENCHMARK ---
double measure_hardware_swap_linux() {
    struct timespec s, e;
    
    // 1. Disk latency test
    FILE *fp = fopen("disk_test.bin", "wb");
    if (!fp) return 0.000001;

    char buffer[1024 * 1024]; 
    memset(buffer, 0, sizeof(buffer));

    clock_gettime(CLOCK_MONOTONIC, &s);
    for (int i = 0; i < 5; i++) fwrite(buffer, 1, sizeof(buffer), fp); 
    fflush(fp);
    fclose(fp);
    clock_gettime(CLOCK_MONOTONIC, &e);
    remove("disk_test.bin");

    double disk_time = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) / 1e9;
    double disk_speed = 5.0 / disk_time;   

    // 2. Process memory usage
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    double mem_usage = usage.ru_maxrss / 1024.0; 

    // 3. File open latency
    clock_gettime(CLOCK_MONOTONIC, &s);
    fp = fopen("lat.txt", "w");
    if (fp) { fputc('A', fp); fclose(fp); }
    clock_gettime(CLOCK_MONOTONIC, &e);
    remove("lat.txt");

    double latency = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) / 1e9;

    // Heuristic Result
    double result = 2 * (latency + (mem_usage / disk_speed));
    return (result * 1000) > 1.0 ? (result * 1000) : 1.5; 
}

// --- WORKER THREAD (The Solution) ---
void* UpdateInventory(void* arg) {
    int delay_iters = (int)(swap_overhead * 1000); 

    for (int i = 0; i < ITERATIONS; i++) {
        
        // 1. ACQUIRE LOCK
        pthread_mutex_lock(&mutex);

        // 2. CRITICAL SECTION (Protected)
        int temp = inventory;
        inventory = temp + 1;

        // 3. RELEASE LOCK
        pthread_mutex_unlock(&mutex);
        
        // Simulate Context Switch / CPU work (Outside lock)
        if (i % 50000 == 0) {
            __sync_fetch_and_add(&total_swaps, 1); // Atomic increment for stats
            volatile int dummy = 0;
            for(int k=0; k < delay_iters; k++) { dummy++; }
        }
    }
    return NULL;
}

int main() {
    pthread_t t1, t2;
    CpuStats cpuStart, cpuEnd;
    struct timespec start_time, end_time;

    printf("GlobalStream Logistics - Synchronization Solution (Linux)\n");
    printf("Simulating High-Volume Inventory Updates with Mutex Locking...\n");

    // 1. Hardware Calibration
    swap_overhead = measure_hardware_swap_linux();

    // 2. Initialize Mutex
    if (pthread_mutex_init(&mutex, NULL) != 0) {
        printf("Mutex init failed\n");
        return 1;
    }
    
    // 3. Start Timers & CPU Snapshot
    GetCpuStats(&cpuStart);
    clock_gettime(CLOCK_MONOTONIC, &start_time);

    // 4. Launch Threads
    pthread_create(&t1, NULL, UpdateInventory, NULL);
    pthread_create(&t2, NULL, UpdateInventory, NULL);

    // 5. Wait for completion
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);

    // 6. Stop Timers & CPU Snapshot
    clock_gettime(CLOCK_MONOTONIC, &end_time);
    GetCpuStats(&cpuEnd);

    // 7. Metrics Calculation
    double exec_time = (end_time.tv_sec - start_time.tv_sec) + 
                       (end_time.tv_nsec - start_time.tv_nsec) / 1e9;
    
    double cpu_utilization = CalculateCpuUsage(&cpuStart, &cpuEnd);

    int expected = ITERATIONS * 2;
    int actual = inventory;
    int lost = expected - actual;

    // --- REPORT GENERATION ---
    printf("\n===========================================================\n");
    printf("     GLOBALSTREAM LOGISTICS - SYNCHRONIZATION REPORT       \n");
    printf("===========================================================\n");

    printf("\nInventory Status:\n");
    printf("---------------------------------------\n");
    printf("Expected Inventory Count  : %d\n", expected);
    printf("Actual Inventory Count    : %d\n", actual);

    if (actual != expected) {
        printf("Status                    : [CRITICAL FAILURE]\n");
        printf("Error Type                : Race Condition Detected\n");
    } else {
        printf("Status                    : [SUCCESS]\n");
        printf("Mechanism                 : Pthread Mutex (Correctly Locked)\n");
    }

    printf("\nSwapping Metrics (Real Hardware Data):\n");
    printf("---------------------------------------\n");
    printf("Swap Penalty (Benchmark)  : %.6f units\n", swap_overhead);
    printf("Context Switch Loops      : %d\n", total_swaps);
    printf("Simulated Overhead        : %.6f units\n", total_swaps * swap_overhead);

    printf("\nReal-Time Performance Metrics:\n");
    printf("---------------------------------------\n");
    printf("Execution Time            : %.6f seconds\n", exec_time);
    printf("CPU Utilization           : %.2f%% (System-Wide Load)\n", cpu_utilization);
    printf("Updates Per Second        : %.2f ops/sec\n", expected / exec_time);
    printf("===========================================================\n");

    // Cleanup
    pthread_mutex_destroy(&mutex);

    return 0;
}