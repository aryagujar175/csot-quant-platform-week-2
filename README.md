This project simulates a fixed two-level cache over a hige memory trace, emits the exact reference counters, and runs as fast as fast as wall-clock allows.
This was created as part of CAIC Summer of Tech (CSOT) IIT Delhi, Low- Latency Track. This is (as of 16 June 2026), the second week's output.

Headline numbers (on judge):
Runtime: 1,207,934,442 ns
Thoroughput: 82.79 M acc/s

Build Steps (in Linux only):
cmake -B build -DCSOT_CACHE_SIM_SRC=cache_sim.cpp && cmake --build build -j
./build/cache_sim_runner data/large.trace

(large.trace hasn't been uploaded here- its too large to upload)

Performance on large.trace:
{
  "reads": 14169273,
  "writes": 5830727,
  "l1_hits": 9804428,
  "l1_misses": 10195572,
  "l2_hits": 1821672,
  "l2_misses": 8373900,
  "dirty_writebacks": 3179133
}
accesses = 20000000   run = 175391571 ns   throughput = 114.03 M acc/s

Performance counter stats for './build/cache_sim_runner data/large.trace':

                 5      context-switches                 #     14.8 cs/sec  cs_per_second     
                 2      cpu-migrations                   #      5.9 migrations/sec  migrations_per_second
            78,279      page-faults                      # 232288.6 faults/sec  page_faults_per_second
            336.99 msec task-clock                       #      1.0 CPUs  CPUs_utilized       
        13,049,688      cpu_core/branch-misses/          #      5.1 %  branch_miss_rate         (98.00%)
       256,070,446      cpu_core/branches/               #    759.9 M/sec  branch_frequency     (98.00%)
     1,309,707,297      cpu_core/cpu-cycles/             #      3.9 GHz  cycles_frequency       (98.00%)
     2,246,302,420      cpu_core/instructions/           #      1.7 instructions  insn_per_cycle  (98.00%)
         1,154,724      cpu_atom/branch-misses/          #      1.3 %  branch_miss_rate         (0.53%)
        99,798,430      cpu_atom/branches/               #    296.1 M/sec  branch_frequency     (0.53%)
       481,740,725      cpu_atom/cpu-cycles/             #      1.4 GHz  cycles_frequency       (0.78%)
       545,321,920      cpu_atom/instructions/           #      1.1 instructions  insn_per_cycle  (1.07%)
             TopdownL1 (cpu_core)                        #     26.5 %  tma_bad_speculation    
                                                         #      9.8 %  tma_frontend_bound       (98.00%)
                                                         #     33.2 %  tma_backend_bound      
                                                         #     30.5 %  tma_retiring             (98.00%)
             TopdownL1 (cpu_atom)                        #     47.4 %  tma_backend_bound        (1.51%)
                                                         #     12.9 %  tma_frontend_bound       (1.22%)
                                                         #      4.5 %  tma_bad_speculation    
                                                         #     35.2 %  tma_retiring             (0.93%)

       0.350428503 seconds time elapsed

       0.189431000 seconds user
       0.149340000 seconds sys


Things that surprised me:
1. I was really surprised by the improvement in time when I switched from vector to array. I hadn't really expected it to make much of a difference, but it did.
2. Instead of creating a set s and adding to it (like ++s.writes), creating 7 seperate variables and then returning them as a set really helped improve the latency.
       
Some things I noticed in a retrospective review of the code (dated 13 July 2026):
(I am not modifying the code because it should be kept as it was submitted, otherwise "82.79 M" will cease to be true)
1. get_victim can be completely replaced by just the following: return int(lru[set_idx] >> 28);
   In the current version of the code, the for loop runs for only the first time the function is called for the particular set_idx, and ifall[set_idx] is immediately set to 1. 
2. &~x is completely unnecessary at line 80. All nibbles are always <= 7, so it does no function whatsoever. 
