#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <windows.h>
#include <psapi.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Link PSAPI library for GetProcessMemoryInfo
#pragma comment(lib, "psapi.lib")

#define TIME_QUANTUM 4.0
#define MAX_ORDERS 10

struct Order {
    int id;
    double at, bt, rem_bt; // rem_bt = Remaining Burst Time
    double st, ft, wt, tat, rt;
    int first_run; // Flag to capture Start/Response Time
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
    for (int i = 0; i < 5; i++)
        fwrite(buffer, 1, sizeof(buffer), fp); 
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
    if (fp) {
        fputc('A', fp);
        fclose(fp);
    }
    QueryPerformanceCounter(&e);
    DeleteFileA("lat.txt");

    double latency = (double)(e.QuadPart - s.QuadPart) / freq.QuadPart;

    /* Heuristic Formula */
    double result = 2 * (latency + (mem_usage / disk_speed));
    return (result * 1000) > 1.0 ? (result * 1000) : 1.5; 
}

int main() {
    struct Order p[MAX_ORDERS];
    int n = MAX_ORDERS;
    int total_swaps = 0;

    printf("GlobalStream Logistics - Round Robin Scheduler (Windows Real-Time)\n");
    printf("Configuring System (Time Quantum = %.1f units)...\n", TIME_QUANTUM);
    
    // 1. Calculate Real Hardware Swap Cost
    double swap_time = measure_hardware_swap_windows();
    printf("Hardware Benchmark Complete. Swap Penalty: %.6f units\n", swap_time);

    srand((unsigned)time(NULL));

    // 2. Automated Input Generation
    for (int i = 0; i < n; i++) {
        p[i].id = i + 1;
        p[i].at = (rand() % 5) + 1; // Arrival 1-5
        p[i].bt = (rand() % 8) + 2; // Burst 2-9
        p[i].rem_bt = p[i].bt;
        p[i].first_run = 0;
        p[i].st = -1;
    }

    /* --- SORT BY ARRIVAL TIME (Preprocessing) --- */
    // Initial sort ensures orders enter the system correctly
    for (int i = 0; i < n - 1; i++) {
        for (int j = 0; j < n - i - 1; j++) {
            if (p[j].at > p[j+1].at) {
                struct Order temp = p[j];
                p[j] = p[j+1];
                p[j+1] = temp;
            }
        }
    }

    /* --- START EXECUTION TIMER --- */
    LARGE_INTEGER freq, exec_start, exec_end;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&exec_start);

    // Scheduling Latency Timers
    LARGE_INTEGER sched_s, sched_e;
    double total_sched_latency_sec = 0;

    // Queue Simulation using array indices
    int queue[1000];
    int front = 0, rear = 0;
    int visited[MAX_ORDERS] = {0};
    
    // Push first process(es)
    double current_time = p[0].at;
    queue[rear++] = 0;
    visited[0] = 1;

    int completed = 0;
    int last_executed_idx = -1;

    /* ================= RR LOGIC ================= */
    while (completed < n) {
        
        // --- MEASURE SCHEDULING DECISION LATENCY ---
        QueryPerformanceCounter(&sched_s);
        
        // If queue is empty but jobs remain, jump time
        if (front == rear) {
            for(int i=0; i<n; i++) {
                if (!visited[i]) {
                    current_time = p[i].at;
                    queue[rear++] = i;
                    visited[i] = 1;
                    break;
                }
            }
        }
        
        int idx = queue[front++]; // Dequeue
        
        QueryPerformanceCounter(&sched_e);
        total_sched_latency_sec += (double)(sched_e.QuadPart - sched_s.QuadPart) / freq.QuadPart;
        // -------------------------------------------

        // Context Switch Simulation
        // If we switch from one order to another, incur hardware penalty
        if (last_executed_idx != -1 && last_executed_idx != idx) {
            current_time += swap_time;
            total_swaps++;
        }
        last_executed_idx = idx;

        // Record Start Time / Response Time on first execution
        if (p[idx].first_run == 0) {
            p[idx].st = current_time;
            p[idx].rt = p[idx].st - p[idx].at;
            p[idx].first_run = 1;
        }

        // Execute Slice
        double slice = (p[idx].rem_bt < TIME_QUANTUM) ? p[idx].rem_bt : TIME_QUANTUM;
        
        current_time += slice;
        p[idx].rem_bt -= slice;

        // Check for new arrivals during this slice
        for (int i = 0; i < n; i++) {
            if (!visited[i] && p[i].at <= current_time) {
                queue[rear++] = i;
                visited[i] = 1;
            }
        }

        // Check if finished or re-queue
        if (p[idx].rem_bt <= 0) {
            // Finished
            p[idx].ft = current_time;
            p[idx].tat = p[idx].ft - p[idx].at;
            p[idx].wt = p[idx].tat - p[idx].bt;
            completed++;
        } else {
            // Re-queue
            queue[rear++] = idx;
        }
    }

    /* --- STOP EXECUTION TIMER --- */
    QueryPerformanceCounter(&exec_end);
    double exec_time_sec = (double)(exec_end.QuadPart - exec_start.QuadPart) / freq.QuadPart;

    // Re-sort by ID for table display consistency
    for (int i = 0; i < n - 1; i++) {
        for (int j = 0; j < n - i - 1; j++) {
            if (p[j].id > p[j+1].id) {
                struct Order temp = p[j];
                p[j] = p[j+1];
                p[j+1] = temp;
            }
        }
    }

    // Calculate Totals
    double total_wt = 0, total_tat = 0, total_rt = 0, total_bt = 0;
    double max_wt = 0, min_wt = 1e9, max_tat = 0, min_tat = 1e9;

    for(int i=0; i<n; i++) {
        total_wt += p[i].wt;
        total_tat += p[i].tat;
        total_rt += p[i].rt;
        total_bt += p[i].bt;
        if (p[i].wt > max_wt) max_wt = p[i].wt;
        if (p[i].wt < min_wt) min_wt = p[i].wt;
        if (p[i].tat > max_tat) max_tat = p[i].tat;
        if (p[i].tat < min_tat) min_tat = p[i].tat;
    }

    /* ================= FIXED TABLE ================= */
    printf("\nCalculation Table\n");
    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");
    printf("| O_ID |   AT  |   BT  |  Start    |  Finish   |   WT      |   TAT     |   RT      |\n");
    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");

    for (int i = 0; i < n; i++) {
        printf("| O%02d  | %-5.1f | %-5.1f | %-9.2f | %-9.2f | %-9.2f | %-9.2f | %-9.2f |\n",
               p[i].id, p[i].at, p[i].bt,
               p[i].st, p[i].ft, p[i].wt, p[i].tat, p[i].rt);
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
    printf("Throughput                 : %.4f orders/unit\n", (double)n / current_time);
    printf("CPU Utilization            : %.0f%%\n", (total_bt / current_time) * 100);

    printf("\nSwapping Metrics:\n");
    printf("=================================\n");
    printf("Swap Time (Hardware Calc)  : %.6f units\n", swap_time);
    printf("Total Context Switches     : %d\n", total_swaps);
    printf("Total Swapping Overhead    : %.6f units\n", total_swaps * swap_time);

    printf("\nReal-Time Execution Metrics:\n");
    printf("=================================\n");
    printf("Program Execution Time     : %.9f seconds\n", exec_time_sec);
    printf("Scheduling Latency         : %.9f seconds\n", total_sched_latency_sec); 
    printf("Average Process Latency    : %.2f units\n", total_wt / n);
    printf("Total Latency              : %.2f units\n", total_wt);
    printf("Worst-Case Latency         : %.0f units\n", max_wt);

    return 0;
}