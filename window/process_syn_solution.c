/* FIX: Define version macros BEFORE including windows.h to fix GetSystemTimes error */
#define _WIN32_WINNT 0x0600
#define _WIN32_IE 0x0500

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <psapi.h>
#include <time.h>

#define ITERATIONS 2000000 

// Shared Resources
volatile int inventory = 0;
volatile int total_swaps = 0;
double swap_overhead = 0;

// SYNCHRONIZATION OBJECT (The Lock)
HANDLE hMutex;

// --- CPU UTILIZATION HELPERS ---

// Helper to convert FILETIME to unsigned 64-bit integer
unsigned __int64 FileTimeToInt64(FILETIME ft) {
    return (((unsigned __int64)(ft.dwHighDateTime)) << 32) | ((unsigned __int64)ft.dwLowDateTime);
}

typedef struct {
    unsigned __int64 idle;
    unsigned __int64 kernel;
    unsigned __int64 user;
} CpuStats;

void GetCpuStats(CpuStats *stats) {
    FILETIME ftIdle, ftKernel, ftUser;
    GetSystemTimes(&ftIdle, &ftKernel, &ftUser);
    stats->idle = FileTimeToInt64(ftIdle);
    stats->kernel = FileTimeToInt64(ftKernel);
    stats->user = FileTimeToInt64(ftUser);
}

double CalculateCpuUsage(CpuStats *start, CpuStats *end) {
    unsigned __int64 idleTicks = end->idle - start->idle;
    unsigned __int64 kernelTicks = end->kernel - start->kernel;
    unsigned __int64 userTicks = end->user - start->user;

    // Note: In Windows GetSystemTimes, KernelTime INCLUDES IdleTime.
    unsigned __int64 totalTicks = kernelTicks + userTicks;
    
    if (totalTicks == 0) return 0.0;

    // Calculation: 100 - (Idle / Total * 100)
    double idlePercent = (double)idleTicks / (double)totalTicks * 100.0;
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

// --- WORKER THREAD (The Solution) ---
DWORD WINAPI UpdateInventory(LPVOID lpParam) {
    int delay_iters = (int)(swap_overhead * 1000); 

    for (int i = 0; i < ITERATIONS; i++) {
        
        // 1. ACQUIRE LOCK (Wait if another thread is here)
        WaitForSingleObject(hMutex, INFINITE);

        // 2. CRITICAL SECTION (Protected)
        int temp = inventory;
        inventory = temp + 1;

        // 3. RELEASE LOCK
        ReleaseMutex(hMutex);
        
        // Simulate Context Switch / CPU work (Outside lock to allow interleaving)
        if (i % 50000 == 0) {
            InterlockedIncrement((LONG*)&total_swaps); // Safe stat update
            volatile int dummy = 0;
            for(int k=0; k < delay_iters; k++) { dummy++; }
        }
    }
    return 0;
}

int main() {
    HANDLE hThreads[2];
    CpuStats cpuStart, cpuEnd;
    LARGE_INTEGER freq, start_time, end_time;

    printf("GlobalStream Logistics - Synchronization Solution (Windows)\n");
    printf("Simulating High-Volume Inventory Updates with Mutex Locking...\n");

    // 1. Hardware Calibration
    swap_overhead = measure_hardware_swap_windows();

    // 2. Create Mutex
    hMutex = CreateMutex(NULL, FALSE, NULL);
    if (hMutex == NULL) {
        printf("Mutex creation failed.\n");
        return 1;
    }
    
    // 3. Start Timers & CPU Snapshot
    QueryPerformanceFrequency(&freq);
    GetCpuStats(&cpuStart);
    QueryPerformanceCounter(&start_time);

    // 4. Launch Threads
    hThreads[0] = CreateThread(NULL, 0, UpdateInventory, NULL, 0, NULL);
    hThreads[1] = CreateThread(NULL, 0, UpdateInventory, NULL, 0, NULL);

    if (hThreads[0] == NULL || hThreads[1] == NULL) {
        printf("Error creating threads.\n");
        return 1;
    }

    // 5. Wait for completion
    WaitForMultipleObjects(2, hThreads, TRUE, INFINITE);

    // 6. Stop Timers & CPU Snapshot
    QueryPerformanceCounter(&end_time);
    GetCpuStats(&cpuEnd);

    // 7. Metrics Calculation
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
    } else {
        printf("Status                    : [SUCCESS]\n");
        printf("Mechanism                 : Windows Mutex (Correctly Locked)\n");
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
    CloseHandle(hThreads[0]);
    CloseHandle(hThreads[1]);
    CloseHandle(hMutex);

    return 0;
}