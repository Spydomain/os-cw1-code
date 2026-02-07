#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <windows.h>
#include <psapi.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#pragma comment(lib, "psapi.lib")

#define SHM_NAME "GlobalStreamLogistics_SHM"
#define MAX_ORDERS 10

// Data Structure used inside Shared Memory
struct Order {
    int id;
    double at, bt, st, ft, wt, tat, rt;
};

struct SharedMemoryBlock {
    struct Order orders[MAX_ORDERS];
    int n;
    int total_swaps;
    double swap_overhead;
};

/* ================= REAL WINDOWS SWAP HEURISTIC ================= */
double measure_hardware_swap_windows() {
    LARGE_INTEGER freq, s, e;
    QueryPerformanceFrequency(&freq);

    /* 1. Disk latency test */
    FILE *fp = fopen("disk_test.bin", "wb");
    if (!fp) return 2.0;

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

    /* 2. Process memory usage */
    PROCESS_MEMORY_COUNTERS pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
    double mem_usage = pmc.WorkingSetSize / (1024.0 * 1024.0); 

    /* 3. File open latency */
    QueryPerformanceCounter(&s);
    fp = fopen("lat.txt", "w");
    if (fp) { fputc('A', fp); fclose(fp); }
    QueryPerformanceCounter(&e);
    DeleteFileA("lat.txt");

    double latency = (double)(e.QuadPart - s.QuadPart) / freq.QuadPart;

    double result = 2 * (latency + (mem_usage / disk_speed));
    return (result * 1000) > 1.0 ? (result * 1000) : 1.5; 
}

/* ================= CHILD PROCESS LOGIC ================= */
void run_child_process() {
    // 1. Open Existing Shared Memory
    HANDLE hMapFile = OpenFileMapping(FILE_MAP_ALL_ACCESS, FALSE, SHM_NAME);
    if (hMapFile == NULL) return;

    struct SharedMemoryBlock *shm = (struct SharedMemoryBlock*)MapViewOfFile(hMapFile, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(struct SharedMemoryBlock));
    if (shm == NULL) { CloseHandle(hMapFile); return; }

    // 2. Perform FCFS Calculation
    double current_time = 0;
    
    // Sort logic happens in parent, child just executes
    for (int i = 0; i < shm->n; i++) {
        if (current_time < shm->orders[i].at)
            current_time = shm->orders[i].at;

        // Swapping Simulation
        if ((current_time - shm->orders[i].at) > 5) {
            current_time += shm->swap_overhead;
            shm->total_swaps++;
        }

        shm->orders[i].st = current_time;
        shm->orders[i].rt = shm->orders[i].st - shm->orders[i].at;

        current_time += shm->orders[i].bt;
        shm->orders[i].ft = current_time;

        shm->orders[i].tat = shm->orders[i].ft - shm->orders[i].at;
        shm->orders[i].wt = shm->orders[i].tat - shm->orders[i].bt;
    }

    UnmapViewOfFile(shm);
    CloseHandle(hMapFile);
    exit(0);
}

/* ================= PARENT PROCESS LOGIC ================= */
int main(int argc, char *argv[]) {
    // Detect if this is the child instance
    if (argc > 1 && strcmp(argv[1], "child") == 0) {
        run_child_process();
        return 0;
    }

    int n = MAX_ORDERS;
    
    printf("GlobalStream Logistics - IPC Shared Memory (Windows Real-Time)\n");
    printf("Configuring Shared Memory Segment...\n");

    // 1. Create File Mapping (Shared Memory)
    HANDLE hMapFile = CreateFileMapping(
        INVALID_HANDLE_VALUE,    // Use paging file
        NULL,                    // Default security
        PAGE_READWRITE,          // Read/Write access
        0,                       // Max size high
        sizeof(struct SharedMemoryBlock), // Max size low
        SHM_NAME);               // Name of mapping object

    if (hMapFile == NULL) {
        printf("Could not create file mapping (%d).\n", GetLastError());
        return 1;
    }

    struct SharedMemoryBlock *shm = (struct SharedMemoryBlock*)MapViewOfFile(hMapFile, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(struct SharedMemoryBlock));
    
    // 2. Hardware Calibration
    shm->n = n;
    shm->total_swaps = 0;
    shm->swap_overhead = measure_hardware_swap_windows();
    printf("Hardware Benchmark Complete. Swap Penalty: %.6f units\n", shm->swap_overhead);

    srand((unsigned)time(NULL));

    // 3. Automated Input Generation
    for (int i = 0; i < n; i++) {
        shm->orders[i].id = i + 1;
        shm->orders[i].at = (rand() % 5) + 1;
        shm->orders[i].bt = (rand() % 8) + 2;
    }

    // Sort by Arrival Time (FCFS) before sending to child
    for (int i = 0; i < n - 1; i++) {
        for (int j = 0; j < n - i - 1; j++) {
            if (shm->orders[j].at > shm->orders[j+1].at) {
                struct Order temp = shm->orders[j];
                shm->orders[j] = shm->orders[j+1];
                shm->orders[j+1] = temp;
            }
        }
    }

    printf("Data Loaded into Shared Memory. Launching Child Processor...\n");

    /* --- START IPC EXECUTION TIMER --- */
    LARGE_INTEGER freq, start, end;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);

    // 4. Launch Child Process
    char szPath[MAX_PATH];
    GetModuleFileName(NULL, szPath, MAX_PATH);
    
    char szCmdLine[MAX_PATH + 10];
    sprintf(szCmdLine, "\"%s\" child", szPath); // Call itself with "child" arg

    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcess(NULL, szCmdLine, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        printf("CreateProcess failed (%d).\n", GetLastError());
        return 1;
    }

    // Wait for child to finish calculation
    WaitForSingleObject(pi.hProcess, INFINITE);

    /* --- STOP EXECUTION TIMER --- */
    QueryPerformanceCounter(&end);
    double exec_time = (double)(end.QuadPart - start.QuadPart) / freq.QuadPart;

    // 5. Retrieve Data & Calculate Metrics
    double total_wt = 0, total_tat = 0, total_rt = 0, total_bt = 0;
    double max_wt = 0, min_wt = 1e9, max_tat = 0, min_tat = 1e9;
    double finish_time = 0;

    for (int i = 0; i < n; i++) {
        total_wt += shm->orders[i].wt;
        total_tat += shm->orders[i].tat;
        total_rt += shm->orders[i].rt;
        total_bt += shm->orders[i].bt;
        if (shm->orders[i].ft > finish_time) finish_time = shm->orders[i].ft;

        if (shm->orders[i].wt > max_wt) max_wt = shm->orders[i].wt;
        if (shm->orders[i].wt < min_wt) min_wt = shm->orders[i].wt;
        if (shm->orders[i].tat > max_tat) max_tat = shm->orders[i].tat;
        if (shm->orders[i].tat < min_tat) min_tat = shm->orders[i].tat;
    }

    // Re-sort by ID for table display
    for (int i = 0; i < n - 1; i++) {
        for (int j = 0; j < n - i - 1; j++) {
            if (shm->orders[j].id > shm->orders[j+1].id) {
                struct Order temp = shm->orders[j];
                shm->orders[j] = shm->orders[j+1];
                shm->orders[j+1] = temp;
            }
        }
    }

    /* ================= FIXED TABLE ================= */
    printf("\nCalculation Table (Retrieved from Shared Memory)\n");
    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");
    printf("| O_ID |   AT  |   BT  |  Start    |  Finish   |   WT      |   TAT     |   RT      |\n");
    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");

    for (int i = 0; i < n; i++) {
        struct Order *o = &shm->orders[i];
        printf("| O%02d  | %-5.1f | %-5.1f | %-9.2f | %-9.2f | %-9.2f | %-9.2f | %-9.2f |\n",
               o->id, o->at, o->bt,
               o->st, o->ft, o->wt, o->tat, o->rt);
    }

    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");

    /* -------- METRICS -------- */
    printf("\nPerformance Metrics:\n");
    printf("=================================\n");
    printf("Average Waiting Time       : %.2f units\n", total_wt / n);
    printf("Average Turnaround Time    : %.2f units\n", total_tat / n);
    printf("Average Response Time      : %.2f units\n", total_rt / n);
    printf("Maximum Waiting Time       : %.0f units\n", max_wt);
    printf("Minimum Waiting Time       : %.0f units\n", min_wt);
    printf("Maximum Turnaround Time    : %.0f units\n", max_tat);
    printf("Minimum Turnaround Time    : %.0f units\n", min_tat);
    printf("Throughput                 : %.4f orders/unit\n", (double)n / finish_time);
    printf("CPU Utilization            : %.0f%%\n", (total_bt / finish_time) * 100);

    printf("\nSwapping Metrics (Shared Memory Log):\n");
    printf("=================================\n");
    printf("Swap Time (Hardware Calc)  : %.6f units\n", shm->swap_overhead);
    printf("Total Context Switches     : %d\n", shm->total_swaps);
    printf("Total Swapping Overhead    : %.6f units\n", shm->total_swaps * shm->swap_overhead);

    printf("\nReal-Time IPC Metrics:\n");
    printf("=================================\n");
    printf("IPC Execution Time         : %.9f seconds\n", exec_time);
    printf("Average Process Latency    : %.2f units\n", total_wt / n);
    printf("Total Latency              : %.2f units\n", total_wt);
    printf("Worst-Case Latency         : %.0f units\n", max_wt);

    // Cleanup
    UnmapViewOfFile(shm);
    CloseHandle(hMapFile);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    return 0;
}