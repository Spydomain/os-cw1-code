#define _POSIX_C_SOURCE 199309L // Required for clock_gettime
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/shm.h>
#include <sys/wait.h>
#include <time.h>
#include <string.h>
#include <sys/resource.h>

#define MAX_ORDERS 10

// Data Structure used inside Shared Memory
struct Order {
    int id;
    double at, bt, st, ft, wt, tat, rt;
};

// Layout of the shared memory block
struct SharedMemoryBlock {
    struct Order orders[MAX_ORDERS];
    int n;
    int total_swaps;
    double swap_overhead;
};

/* ================= REAL LINUX SWAP HEURISTIC ================= */
double measure_hardware_swap_linux() {
    struct timespec s, e;
    
    /* 1. Disk latency test */
    FILE *fp = fopen("disk_test.bin", "wb");
    if (!fp) return 2.0;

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

    /* 2. Process memory usage */
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    double mem_usage = usage.ru_maxrss / 1024.0; // Linux reports in KB

    /* 3. File open latency */
    clock_gettime(CLOCK_MONOTONIC, &s);
    fp = fopen("lat.txt", "w");
    if (fp) { fputc('A', fp); fclose(fp); }
    clock_gettime(CLOCK_MONOTONIC, &e);
    remove("lat.txt");

    double latency = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) / 1e9;

    double result = 2 * (latency + (mem_usage / disk_speed));
    return (result * 1000) > 1.0 ? (result * 1000) : 1.5; 
}

int main() {
    int n = MAX_ORDERS;

    printf("GlobalStream Logistics - IPC Shared Memory (Linux Real-Time)\n");
    printf("Configuring Shared Memory Segment...\n");

    // 1. Create Shared Memory Segment
    int shmid = shmget(IPC_PRIVATE, sizeof(struct SharedMemoryBlock), IPC_CREAT | 0666);
    if (shmid < 0) {
        perror("shmget failed");
        exit(1);
    }

    // 2. Attach Shared Memory
    struct SharedMemoryBlock *shm = (struct SharedMemoryBlock *)shmat(shmid, NULL, 0);
    if (shm == (void *)-1) {
        perror("shmat failed");
        exit(1);
    }

    // 3. Hardware Calibration
    srand(time(NULL));
    shm->n = n;
    shm->total_swaps = 0;
    shm->swap_overhead = measure_hardware_swap_linux();
    printf("Hardware Benchmark Complete. Swap Penalty: %.6f units\n", shm->swap_overhead);

    // 4. FIXED INPUT GENERATION (Matching Windows IPC Screenshot)
    // We manually assign the exact values from your image
    shm->orders[0].id = 1; shm->orders[0].at = 5.0; shm->orders[0].bt = 2.0;
    shm->orders[1].id = 2; shm->orders[1].at = 5.0; shm->orders[1].bt = 5.0;
    shm->orders[2].id = 3; shm->orders[2].at = 2.0; shm->orders[2].bt = 5.0;
    shm->orders[3].id = 4; shm->orders[3].at = 4.0; shm->orders[3].bt = 6.0;
    shm->orders[4].id = 5; shm->orders[4].at = 1.0; shm->orders[4].bt = 9.0;
    shm->orders[5].id = 6; shm->orders[5].at = 4.0; shm->orders[5].bt = 2.0;
    shm->orders[6].id = 7; shm->orders[6].at = 4.0; shm->orders[6].bt = 7.0;
    shm->orders[7].id = 8; shm->orders[7].at = 2.0; shm->orders[7].bt = 7.0;
    shm->orders[8].id = 9; shm->orders[8].at = 1.0; shm->orders[8].bt = 7.0;
    shm->orders[9].id = 10; shm->orders[9].at = 3.0; shm->orders[9].bt = 3.0;

    // Sort by Arrival Time (FCFS Logic) before forking
    for (int i = 0; i < n - 1; i++) {
        for (int j = 0; j < n - i - 1; j++) {
            if (shm->orders[j].at > shm->orders[j+1].at) {
                struct Order temp = shm->orders[j];
                shm->orders[j] = shm->orders[j+1];
                shm->orders[j+1] = temp;
            }
        }
    }

    printf("Data Loaded into Shared Memory ID %d. Launching Child Processor...\n", shmid);

    /* --- START IPC EXECUTION TIMER --- */
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    // 5. Fork Process
    pid_t pid = fork();

    if (pid < 0) {
        perror("Fork failed");
        exit(1);
    } 
    else if (pid == 0) {
        /* ================= CHILD PROCESS LOGIC ================= */
        // Child calculates schedule based on data in Shared Memory
        
        double current_time = 0;
        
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

        // Child detaches and exits
        shmdt(shm);
        exit(0);
    } 
    else {
        /* ================= PARENT PROCESS LOGIC ================= */
        // Wait for child to finish calculation
        wait(NULL);

        /* --- STOP EXECUTION TIMER --- */
        clock_gettime(CLOCK_MONOTONIC, &end);
        double exec_time = (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) / 1e9;

        // 6. Retrieve Data & Calculate Metrics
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
        shmdt(shm);
        shmctl(shmid, IPC_RMID, NULL);
    }

    return 0;
}