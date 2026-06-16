// bfs_bench.cpp

#include <bits/stdc++.h>

using namespace std;

// ============================================================================
// 1. POINTER GRAPH LAYOUT (The Trap)
// ============================================================================

struct Edge {
    int dest;
    Edge* next;
};

struct Vertex {
    int id;
    Edge* head = nullptr;
};

// Loads the graph format into a scattered, heap-allocated linked list structure
vector<Vertex> load_graph(const string& filename) {
    ifstream fin(filename);
    if (!fin) {
        cerr << "Error opening " << filename << "\n";
        exit(1);
    }

    int n;
    fin >> n;
    vector<Vertex> ptr_graph(n);

    for (int i = 0; i < n; ++i) {
        ptr_graph[i].id = i;
        int deg;
        fin >> deg;

        Edge* tail = nullptr;
        for (int d = 0; d < deg; ++d) {
            int neighbor;
            fin >> neighbor;
            
            // Deliberate allocation per edge: destroys spatial locality
            Edge* e = new Edge{neighbor, nullptr}; 
            
            if (!ptr_graph[i].head) {
                ptr_graph[i].head = e;
            } else {
                tail->next = e;
            }
            tail = e;
        }
    }
    return ptr_graph;
}

int bfs_pointer(const vector<Vertex>& graph, int src, vector<int>& dist) {
    int visited = 0;
    queue<int> q;
    
    dist[src] = 0;
    q.push(src);
    visited++;

    while (!q.empty()) {
        int u = q.front();
        q.pop();

        // Pointer chasing through DRAM
        for (Edge* e = graph[u].head; e != nullptr; e = e->next) {
            int v = e->dest;
            if (dist[v] == -1) {
                dist[v] = dist[u] + 1;
                q.push(v);
                visited++;
            }
        }
    }
    return visited;
}

// ============================================================================
// 2. CSR GRAPH LAYOUT (The Optimized Target)
// ============================================================================

void convert_to_csr(const vector<Vertex>& ptr_graph, vector<int>& row_ptr, vector<int>& col_idx) {
    int n = ptr_graph.size();
    row_ptr.assign(n + 1, 0);

    // Pass 1: Count degrees for prefix sum
    for (int i = 0; i < n; ++i) {
        int deg = 0;
        for (Edge* e = ptr_graph[i].head; e != nullptr; e = e->next) {
            deg++;
        }
        row_ptr[i + 1] = deg;
    }

    // Prefix sum
    for (int i = 0; i < n; ++i) {
        row_ptr[i + 1] += row_ptr[i];
    }

    int total_edges = row_ptr[n];
    col_idx.assign(total_edges, 0);

    // Pass 2: Scatter destinations into dense array
    for (int i = 0; i < n; ++i) {
        int offset = row_ptr[i];
        for (Edge* e = ptr_graph[i].head; e != nullptr; e = e->next) {
            col_idx[offset++] = e->dest;
        }
    }
}

int bfs_csr(int n, const vector<int>& row_ptr, const vector<int>& col_idx, int src, vector<int>& dist) {
    int visited = 0;
    queue<int> q;
    
    dist[src] = 0;
    q.push(src);
    visited++;

    while (!q.empty()) {
        int u = q.front();
        q.pop();

        // Sequential memory scan: hardware prefetcher masks latency
        int start = row_ptr[u];
        int end = row_ptr[u + 1];
        
        for (int i = start; i < end; ++i) {
            int v = col_idx[i];
            if (dist[v] == -1) {
                dist[v] = dist[u] + 1;
                q.push(v);
                visited++;
            }
        }
    }
    return visited;
}

// ============================================================================
// 3. BENCHMARK DRIVER
// ============================================================================

int main(int argc, char** argv) {
    string impl = "pointer";
    string graph_file = "";
    int source = 0;
    int repeat = 1;

    // Basic arg parsing
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        if (arg.starts_with("--impl=")) impl = arg.substr(7);
        else if (arg.starts_with("--graph=")) graph_file = arg.substr(8);
        else if (arg.starts_with("--source=")) source = stoi(arg.substr(9));
        else if (arg.starts_with("--repeat=")) repeat = stoi(arg.substr(9));
    }

    if (graph_file.empty()) {
        cerr << "Usage: ./bfs_bench --impl=[pointer|csr] --graph=<file> [--source=0] [--repeat=1]\n";
        return 1;
    }

    // Cold-path work (not timed)
    vector<Vertex> ptr_graph = load_graph(graph_file);
    int n = ptr_graph.size();
    
    vector<int> row_ptr, col_idx;
    if (impl == "csr") {
        convert_to_csr(ptr_graph, row_ptr, col_idx);
    }

    vector<int> dist(n, -1);
    int visited = 0;

    // Hot-path timing loop
    auto start = chrono::high_resolution_clock::now();
    
    for (int r = 0; r < repeat; ++r) {
        fill(dist.begin(), dist.end(), -1);
        
        if (impl == "pointer") {
            visited = bfs_pointer(ptr_graph, source, dist);
        } else if (impl == "csr") {
            visited = bfs_csr(n, row_ptr, col_idx, source, dist);
        }
    }
    
    auto end = chrono::high_resolution_clock::now();
    auto total_us = chrono::duration_cast<chrono::microseconds>(end - start).count();
    double us_per_bfs = static_cast<double>(total_us) / repeat;

    // Output stats to stderr (leaves stdout free for CSV piping if needed)
    cerr << "Impl: " << impl 
         << " | Visited: " << visited 
         << " | Time/BFS: " << us_per_bfs << " us\n";

    return 0;
}