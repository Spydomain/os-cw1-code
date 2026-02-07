#define _POSIX_C_SOURCE 199309L // Required for clock_gettime
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <sys/resource.h>

struct Order {
    int id;
    double at, bt, st, ft, wt, tat, rt;
    int is_completed; // Flag for SJF logic
};

/* ================= REAL LINUX SWAP HEURISTIC ================= */
// Measures Disk I/O and RAM usage to calculate a realistic penalty
double measure_hardware_swap_linux() {
    struct timespec s, e;
    
    /* 1. Disk latency test */
    FILE *fp = fopen("disk_test.bin", "wb");
    if (!fp) return 2.0;

    char buffer[1024 * 1024]; // 1MB Buffer
    memset(buffer, 0, sizeof(buffer));

    clock_gettime(CLOCK_MONOTONIC, &s);
    for (int i = 0; i < 5; i++)
        fwrite(buffer, 1, sizeof(buffer), fp); // Write 5MB
    fflush(fp);
    fclose(fp);
    clock_gettime(CLOCK_MONOTONIC, &e);
    remove("disk_test.bin"); // Cleanup

    double disk_time = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) / 1e9;
    double disk_speed = 5.0 / disk_time;   // MB/sec

    /* 2. Process memory usage */
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    double mem_usage = usage.ru_maxrss / 1024.0; // MB (Linux reports KB)

    /* 3. File open latency (Simulate OS overhead) */
    clock_gettime(CLOCK_MONOTONIC, &s);
    fp = fopen("lat.txt", "w");
    if (fp) {
        fputc('A', fp);
        fclose(fp);
    }
    clock_gettime(CLOCK_MONOTONIC, &e);
    remove("lat.txt");

    double latency = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) / 1e9;

    /* Heuristic Formula */
    double result = 2 * (latency + (mem_usage / disk_speed));
    return (result * 1000) > 1.0 ? (result * 1000) : 1.5; 
}

int main() {
    int n = 10; // Fixed to 10 automated orders
    struct Order p[10];
    int total_swaps = 0;

    printf("GlobalStream Logistics - SJF Scheduler (Linux Real-Time)\n");
    printf("Configuring System...\n");
    
    // 1. Calculate Real Hardware Swap Cost
    double swap_time = measure_hardware_swap_linux();
    printf("Hardware Benchmark Complete. Swap Penalty: %.6f units\n", swap_time);

    // 2. FIXED INPUT GENERATION (Matching Windows Screenshot)
    // We manually assign the exact values from your image
    p[0].id = 1; p[0].at = 4.0; p[0].bt = 2.0; p[0].is_completed = 0;
    p[1].id = 2; p[1].at = 2.0; p[1].bt = 4.0; p[1].is_completed = 0;
    p[2].id = 3; p[2].at = 4.0; p[2].bt = 8.0; p[2].is_completed = 0;
    p[3].id = 4; p[3].at = 5.0; p[3].bt = 9.0; p[3].is_completed = 0;
    p[4].id = 5; p[4].at = 3.0; p[4].bt = 9.0; p[4].is_completed = 0;
    p[5].id = 6; p[5].at = 5.0; p[5].bt = 3.0; p[5].is_completed = 0;
    p[6].id = 7; p[6].at = 4.0; p[6].bt = 8.0; p[6].is_completed = 0;
    p[7].id = 8; p[7].at = 1.0; p[7].bt = 8.0; p[7].is_completed = 0;
    p[8].id = 9; p[8].at = 4.0; p[8].bt = 9.0; p[8].is_completed = 0;
    p[9].id = 10; p[9].at = 2.0; p[9].bt = 8.0; p[9].is_completed = 0;

    /* --- START EXECUTION TIMER --- */
    struct timespec exec_start, exec_end;
    clock_gettime(CLOCK_MONOTONIC, &exec_start);

    double current_time = 0;
    double total_wt = 0, total_tat = 0, total_rt = 0, total_bt = 0;
    double max_wt = 0, min_wt = 1e9, max_tat = 0, min_tat = 1e9;
    int completed = 0;

    // Variables for Scheduling Latency Measurement
    struct timespec sched_s, sched_e;
    double total_sched_latency_sec = 0;

    struct Order *execution_order[10];
    int exec_idx = 0;

    /* ================= SJF LOGIC ================= */
    
    while (completed < n) {
        int idx = -1;
        double min_bt = 1e9;

        // --- MEASURE DECISION LATENCY ---
        clock_gettime(CLOCK_MONOTONIC, &sched_s);
        
        // Find the shortest job that has arrived
        for (int i = 0; i < n; i++) {
            if (p[i].at <= current_time && p[i].is_completed == 0) {
                if (p[i].bt < min_bt) {
                    min_bt = p[i].bt;
                    idx = i;
                }
                // Tie-Breaker: FCFS (Arrival Time)
                if (p[i].bt == min_bt) {
                    if (p[i].at < p[idx].at) {
                        idx = i;
                    }
                }
            }
        }
        
        clock_gettime(CLOCK_MONOTONIC, &sched_e);
        total_sched_latency_sec += (sched_e.tv_sec - sched_s.tv_sec) + 
                                   (sched_e.tv_nsec - sched_s.tv_nsec) / 1e9;
        // --------------------------------

        if (idx != -1) {
            // Found a job to process
            
            // --- SWAPPING LOGIC ---
            // If order waited > 5 units since arrival, simulate overhead
            if ((current_time - p[idx].at) > 5) {
                current_time += swap_time;
                total_swaps++;
            }

            p[idx].st = current_time;
            p[idx].rt = p[idx].st - p[idx].at;
            
            current_time += p[idx].bt;
            p[idx].ft = current_time;
            
            p[idx].tat = p[idx].ft - p[idx].at;
            p[idx].wt = p[idx].tat - p[idx].bt;

            total_wt += p[idx].wt;
            total_tat += p[idx].tat;
            total_rt += p[idx].rt;
            total_bt += p[idx].bt;

            if (p[idx].wt > max_wt) max_wt = p[idx].wt;
            if (p[idx].wt < min_wt) min_wt = p[idx].wt;
            if (p[idx].tat > max_tat) max_tat = p[idx].tat;
            if (p[idx].tat < min_tat) min_tat = p[idx].tat;

            p[idx].is_completed = 1;
            completed++;
            
            execution_order[exec_idx++] = &p[idx];
        } else {
            // CPU Idle (No job arrived yet)
            current_time++;
        }
    }

    /* --- STOP EXECUTION TIMER --- */
    clock_gettime(CLOCK_MONOTONIC, &exec_end);
    double exec_time_sec = (exec_end.tv_sec - exec_start.tv_sec) + 
                           (exec_end.tv_nsec - exec_start.tv_nsec) / 1e9;

    /* ================= FIXED TABLE ================= */
    printf("\nCalculation Table (Execution Order)\n");
    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");
    printf("| O_ID |   AT  |   BT  |  Start    |  Finish   |   WT      |   TAT     |   RT      |\n");
    printf("+------+-------+-------+-----------+-----------+-----------+-----------+-----------+\n");

    // Print in the order they were executed
    for (int i = 0; i < n; i++) {
        struct Order *o = execution_order[i];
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
    // Throughput: Orders / Total Execution Time
    printf("Throughput                 : %.4f orders/unit\n", (double)n / current_time);
    printf("CPU Utilization            : %.0f%%\n", (total_bt / current_time) * 100);

    printf("\nSwapping Metrics:\n");
    printf("=================================\n");
    printf("Swap Time (Hardware Calc)  : %.6f units\n", swap_time);
    printf("Total Swapped Orders       : %d\n", total_swaps);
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