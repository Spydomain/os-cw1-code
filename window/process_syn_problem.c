#define _WIN32_WINNT 0x0600
#define _WIN32_IE 0x0500

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <psapi.h>
#include <time.h>

#define ITERATIONS 2000000 // High iteration count to ensure CPU load is measurable

// Shared Resources
volatile int inventory = 0;
volatile int total_swaps = 0;
double swap_overhead = 0;

// --- CPU UTILIZATION HELPERS ---

// Helper to convert FILETIME to unsigned 64-bit integer
unsigned __int64 FileTimeToInt64(FILETIME ft) {
    return (((unsigned __int64)(ft.dwHighDateTime)) << 32) | ((unsigned __int64)ft.dwLowDateTime);
}

// Struct to hold snapshot of CPU times
typedef struct {
    unsigned __int64 idle;
    unsigned __int64 kernel;
    unsigned __int64 user;
} CpuStats;

// Capture current CPU times
void GetCpuStats(CpuStats *stats) {
    FILETIME ftIdle, ftKernel, ftUser;
    GetSystemTimes(&ftIdle, &ftKernel, &ftUser);
    stats->idle = FileTimeToInt64(ftIdle);
    stats->kernel = FileTimeToInt64(ftKernel);
    stats->user = FileTimeToInt64(ftUser);
}

// Calculate usage between two snapshots
double CalculateCpuUsage(CpuStats *start, CpuStats *end) {
    unsigned __int64 idleTicks = end->idle - start->idle;
    unsigned __int64 kernelTicks = end->kernel - start->kernel;
    unsigned __int64 userTicks = end->user - start->user;

    // KernelTime INCLUDES IdleTime in GetSystemTimes, so Total is Kernel + User
    unsigned __int64 totalTicks = kernelTicks + userTicks;
    
    // Non-Idle Time = Total - Idle
    unsigned __int64 totalSystemTime = totalTicks; // Represents total capacity
    
    if (totalSystemTime == 0) return 0.0;

    // Standard Formula: 100 - (Idle / Total * 100)
    double idlePercent = (double)idleTicks / (double)totalSystemTime * 100.0;
    return 100.0 - idlePercent;
}

// --- REAL HARDWARE BENCHMARK ---
double measure_hardware_swap_windows() {
    LARGE_INTEGER freq, s, e;
    QueryPerformanceFrequency(&freq);

    // 1. Disk latency test
    FILE *fp = fopen("disk_test.bin", "wb");
    if (!fp) return 0.000001; 

    char buffer[1024 * 1024]; 
    memset(buffer, 0, sizeof(buffer));

    QueryPerformanceCounter(&s);
    for (int i = 0; i < 5; i++) fwrite(buffer, 1, sizeof(buffer), fp); 
    fflush(fp);
    fclose(fp);
    QueryPerformanceCounter(&e);
    DeleteFileA("disk_test.bin");

    double disk_time = (double)(e.QuadPart - s.QuadPart) / freq.QuadPart;
    double disk_speed = 5.0 / disk_time;   

    // 2. Process memory usage
    PROCESS_MEMORY_COUNTERS pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
    double mem_usage = pmc.WorkingSetSize / (1024.0 * 1024.0); 

    // 3. File open latency
    QueryPerformanceCounter(&s);
    fp = fopen("lat.txt", "w");
    if (fp) { fputc('A', fp); fclose(fp); }
    QueryPerformanceCounter(&e);
    DeleteFileA("lat.txt");
    double latency = (double)(e.QuadPart - s.QuadPart) / freq.QuadPart;

    // Result in arbitrary "units" of delay
    double result = 2 * (latency + (mem_usage / disk_speed));
    return (result * 1000) > 1.0 ? (result * 1000) : 1.5; 
}

// --- WORKER THREAD (The Problem) ---
DWORD WINAPI UpdateInventory(LPVOID lpParam) {
    // Artificial delay loop based on hardware speed
    int delay_iters = (int)(swap_overhead * 1000); 

    for (int i = 0; i < ITERATIONS; i++) {
        // CRITICAL SECTION (UNPROTECTED) - RACE CONDITION HERE
        int temp = inventory;
        
        // Simulate Context Switch / CPU work
        if (i % 50000 == 0) {
            total_swaps++; // Track switch attempts
            volatile int dummy = 0;
            for(int k=0; k < delay_iters; k++) { dummy++; }
        }

        inventory = temp + 1;
    }
    return 0;
}

int main() {
    HANDLE hThreads[2];
    CpuStats cpuStart, cpuEnd;
    LARGE_INTEGER freq, start_time, end_time;

    printf("GlobalStream Logistics - Process Synchronization Problem (Windows)\n");
    printf("Simulating High-Volume Inventory Updates with Real-Time Metrics...\n");

    // 1. Hardware Calibration
    swap_overhead = measure_hardware_swap_windows();
    
    // 2. Start Timers & CPU Snapshot
    QueryPerformanceFrequency(&freq);
    GetCpuStats(&cpuStart);
    QueryPerformanceCounter(&start_time);

    // 3. Launch Threads (Simulating 2 concurrent scanners)
    hThreads[0] = CreateThread(NULL, 0, UpdateInventory, NULL, 0, NULL);
    hThreads[1] = CreateThread(NULL, 0, UpdateInventory, NULL, 0, NULL);

    if (hThreads[0] == NULL || hThreads[1] == NULL) {
        printf("Error creating threads.\n");
        return 1;
    }

    // 4. Wait for completion
    WaitForMultipleObjects(2, hThreads, TRUE, INFINITE);

    // 5. Stop Timers & CPU Snapshot
    QueryPerformanceCounter(&end_time);
    GetCpuStats(&cpuEnd);

    // 6. Metrics Calculation
    double exec_time = (double)(end_time.QuadPart - start_time.QuadPart) / freq.QuadPart;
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
        printf("Lost Updates              : %d (Data Corruption)\n", lost);
    } else {
        printf("Status                    : [SUCCESS]\n");
        printf("Error Type                : None\n");
    }

    printf("\nSwapping Metrics (Real Hardware Data):\n");
    printf("---------------------------------------\n");
    printf("Swap Penalty (Benchmark)  : %.6f units\n", swap_overhead);
    printf("Context Switch Loops      : %d\n", total_swaps);
    printf("Simulated Overhead        : %.6f units\n", total_swaps * swap_overhead);

    printf("\nReal-Time Performance Metrics:\n");
    printf("---------------------------------------\n");
    printf("Execution Time            : %.6f seconds\n", exec_time);
    // Real CPU utilization calculated from Kernel/User/Idle times
    printf("CPU Utilization           : %.2f%% (System-Wide Load)\n", cpu_utilization);
    printf("Updates Per Second        : %.2f ops/sec\n", expected / exec_time);
    printf("===========================================================\n");

    CloseHandle(hThreads[0]);
    CloseHandle(hThreads[1]);

    return 0;
}