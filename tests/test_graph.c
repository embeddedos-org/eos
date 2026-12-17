// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eos/graph.h"
#include "eos/log.h"

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg)                                         \
    do {                                                          \
        tests_run++;                                              \
        if (!(expr)) {                                            \
            printf("  FAIL: %s (line %d)\n", msg, __LINE__);     \
        } else {                                                  \
            tests_passed++;                                       \
            printf("  PASS: %s\n", msg);                         \
        }                                                         \
    } while (0)

static void test_graph_init(void) {
    printf("test_graph_init:\n");
    EosGraph g;
    eos_graph_init(&g);

    ASSERT(g.node_count == 0, "empty graph has no nodes");
    ASSERT(g.edge_count == 0, "empty graph has no edges");
    ASSERT(g.sorted_count == 0, "empty graph has no sorted order");
}

static void test_graph_add_nodes(void) {
    printf("test_graph_add_nodes:\n");
    EosGraph g;
    eos_graph_init(&g);

    int id1, id2, id3;
    EosResult r;

    r = eos_graph_add_node(&g, "zlib", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &id1);
    ASSERT(r == EOS_OK, "add zlib succeeds");
    ASSERT(id1 == 0, "first node id is 0");

    r = eos_graph_add_node(&g, "busybox", EOS_NODE_PACKAGE, EOS_BUILD_KBUILD, &id2);
    ASSERT(r == EOS_OK, "add busybox succeeds");
    ASSERT(id2 == 1, "second node id is 1");

    r = eos_graph_add_node(&g, "kernel", EOS_NODE_KERNEL, EOS_BUILD_KBUILD, &id3);
    ASSERT(r == EOS_OK, "add kernel succeeds");

    ASSERT(g.node_count == 3, "graph has 3 nodes");
}

static void test_graph_find_node(void) {
    printf("test_graph_find_node:\n");
    EosGraph g;
    eos_graph_init(&g);

    eos_graph_add_node(&g, "alpha", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, NULL);
    eos_graph_add_node(&g, "beta", EOS_NODE_PACKAGE, EOS_BUILD_MAKE, NULL);

    ASSERT(eos_graph_find_node(&g, "alpha") == 0, "find alpha returns 0");
    ASSERT(eos_graph_find_node(&g, "beta") == 1, "find beta returns 1");
    ASSERT(eos_graph_find_node(&g, "gamma") == -1, "find nonexistent returns -1");
}

static void test_topological_sort_linear(void) {
    printf("test_topological_sort_linear:\n");
    EosGraph g;
    eos_graph_init(&g);

    /* A -> B -> C (linear chain) */
    int a, b, c;
    eos_graph_add_node(&g, "A", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &a);
    eos_graph_add_node(&g, "B", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &b);
    eos_graph_add_node(&g, "C", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &c);

    eos_graph_add_edge(&g, a, b);
    eos_graph_add_edge(&g, b, c);

    EosResult r = eos_graph_topological_sort(&g);
    ASSERT(r == EOS_OK, "topological sort succeeds");
    ASSERT(g.sorted_count == 3, "all 3 nodes sorted");

    /* A must come before B, B before C */
    int pos_a = -1, pos_b = -1, pos_c = -1;
    for (int i = 0; i < g.sorted_count; i++) {
        if (g.sorted_order[i] == a) pos_a = i;
        if (g.sorted_order[i] == b) pos_b = i;
        if (g.sorted_order[i] == c) pos_c = i;
    }
    ASSERT(pos_a < pos_b, "A comes before B");
    ASSERT(pos_b < pos_c, "B comes before C");
}

static void test_topological_sort_diamond(void) {
    printf("test_topological_sort_diamond:\n");
    EosGraph g;
    eos_graph_init(&g);

    /*   A
        / \
       B   C
        \ /
         D   */
    int a, b, c, d;
    eos_graph_add_node(&g, "A", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &a);
    eos_graph_add_node(&g, "B", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &b);
    eos_graph_add_node(&g, "C", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &c);
    eos_graph_add_node(&g, "D", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &d);

    eos_graph_add_edge(&g, a, b);
    eos_graph_add_edge(&g, a, c);
    eos_graph_add_edge(&g, b, d);
    eos_graph_add_edge(&g, c, d);

    EosResult r = eos_graph_topological_sort(&g);
    ASSERT(r == EOS_OK, "diamond sort succeeds");

    int pos_a = -1, pos_d = -1;
    for (int i = 0; i < g.sorted_count; i++) {
        if (g.sorted_order[i] == a) pos_a = i;
        if (g.sorted_order[i] == d) pos_d = i;
    }
    ASSERT(pos_a < pos_d, "A comes before D in diamond");
}

static void test_cycle_detection(void) {
    printf("test_cycle_detection:\n");
    EosGraph g;
    eos_graph_init(&g);

    /* A -> B -> C -> A (cycle!) */
    int a, b, c;
    eos_graph_add_node(&g, "A", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &a);
    eos_graph_add_node(&g, "B", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &b);
    eos_graph_add_node(&g, "C", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, &c);

    eos_graph_add_edge(&g, a, b);
    eos_graph_add_edge(&g, b, c);
    eos_graph_add_edge(&g, c, a);

    EosResult r = eos_graph_topological_sort(&g);
    ASSERT(r == EOS_ERR_CYCLE, "cycle detected correctly");
}

static void test_independent_nodes(void) {
    printf("test_independent_nodes:\n");
    EosGraph g;
    eos_graph_init(&g);

    eos_graph_add_node(&g, "X", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, NULL);
    eos_graph_add_node(&g, "Y", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, NULL);
    eos_graph_add_node(&g, "Z", EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, NULL);

    EosResult r = eos_graph_topological_sort(&g);
    ASSERT(r == EOS_OK, "independent nodes sort succeeds");
    ASSERT(g.sorted_count == 3, "all 3 independent nodes sorted");
}

static void test_invalid_inputs(void) {
    printf("test_invalid_inputs:\n");
    EosGraph g;
    eos_graph_init(&g);

    ASSERT(eos_graph_add_node(NULL, "node", EOS_NODE_PACKAGE,
                              EOS_BUILD_CMAKE, NULL) == EOS_ERR_INVALID,
           "NULL graph is rejected");
    ASSERT(eos_graph_add_node(&g, NULL, EOS_NODE_PACKAGE,
                              EOS_BUILD_CMAKE, NULL) == EOS_ERR_INVALID,
           "NULL node name is rejected");
    ASSERT(eos_graph_add_node(&g, "", EOS_NODE_PACKAGE,
                              EOS_BUILD_CMAKE, NULL) == EOS_ERR_INVALID,
           "empty node name is rejected");

    char long_name[EOS_MAX_NAME + 1];
    memset(long_name, 'x', sizeof(long_name));
    long_name[sizeof(long_name) - 1] = '\0';
    ASSERT(eos_graph_add_node(&g, long_name, EOS_NODE_PACKAGE,
                              EOS_BUILD_CMAKE, NULL) == EOS_ERR_INVALID,
           "overlong node name is rejected instead of truncated");
    ASSERT(g.node_count == 0, "invalid nodes do not mutate the graph");

    ASSERT(eos_graph_add_edge(NULL, 0, 0) == EOS_ERR_INVALID,
           "NULL graph edge is rejected");
    ASSERT(eos_graph_find_node(NULL, "node") == -1,
           "find handles NULL graph");
    ASSERT(eos_graph_find_node(&g, NULL) == -1,
           "find handles NULL name");
    ASSERT(eos_graph_topological_sort(NULL) == EOS_ERR_INVALID,
           "sort handles NULL graph");

    eos_graph_init(NULL);
    eos_graph_dump(NULL);
}

/* The order Kahn's algorithm produced when it rescanned every edge for each
 * node it visited. The sort now walks per-node edge buckets instead; it must
 * still emit exactly this order, because the scheduler builds in it. */
static int reference_order(const EosGraph *g, int *order) {
    int in_degree[EOS_MAX_NODES] = {0};
    int queue[EOS_MAX_NODES];
    int front = 0, back = 0, n = 0;
    for (int i = 0; i < g->edge_count; i++) in_degree[g->edges[i].to]++;
    for (int i = 0; i < g->node_count; i++)
        if (in_degree[i] == 0) queue[back++] = i;
    while (front < back) {
        int node = queue[front++];
        order[n++] = node;
        for (int i = 0; i < g->edge_count; i++) {
            if (g->edges[i].from == node && --in_degree[g->edges[i].to] == 0)
                queue[back++] = g->edges[i].to;
        }
    }
    return n;
}

static void test_topological_sort_matches_reference(void) {
    printf("test_topological_sort_matches_reference:\n");
    static EosGraph g;
    unsigned seed = 12345u;
    int mismatches = 0, cycles = 0, sorted = 0;
    EosLogLevel saved = eos_log_get_level();
    eos_log_set_level(EOS_LOG_NONE); /* ~50 expected cycle errors */

    for (int round = 0; round < 200; round++) {
        eos_graph_init(&g);
        int nodes = 1 + (int)((seed = seed * 1103515245u + 12345u) >> 16) % EOS_MAX_NODES;
        for (int i = 0; i < nodes; i++) {
            char name[16];
            snprintf(name, sizeof(name), "n%d", i);
            eos_graph_add_node(&g, name, EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, NULL);
        }
        int edges = (int)((seed = seed * 1103515245u + 12345u) >> 16) % (EOS_MAX_EDGES + 1);
        for (int e = 0; e < edges; e++) {
            int a = (int)((seed = seed * 1103515245u + 12345u) >> 16) % nodes;
            int b = (int)((seed = seed * 1103515245u + 12345u) >> 16) % nodes;
            /* Mostly forward edges (a DAG, duplicates allowed), with an
             * occasional back edge so cycle detection is covered too. */
            if (a > b && (round % 4) != 3) { int t = a; a = b; b = t; }
            if (a == b) continue;
            eos_graph_add_edge(&g, a, b);
        }

        int expected[EOS_MAX_NODES];
        int expected_n = reference_order(&g, expected);
        EosResult r = eos_graph_topological_sort(&g);

        if (expected_n == g.node_count) {
            sorted++;
            if (r != EOS_OK || g.sorted_count != expected_n ||
                memcmp(g.sorted_order, expected, sizeof(int) * (size_t)expected_n) != 0)
                mismatches++;
        } else {
            cycles++;
            if (r != EOS_ERR_CYCLE || g.sorted_count != expected_n ||
                memcmp(g.sorted_order, expected, sizeof(int) * (size_t)expected_n) != 0)
                mismatches++;
        }
    }
    eos_log_set_level(saved);
    ASSERT(sorted > 0 && cycles > 0, "random graphs cover both DAGs and cycles");
    ASSERT(mismatches == 0, "sort order matches the edge-rescanning reference");
}

static void test_topological_sort_full_graph(void) {
    printf("test_topological_sort_full_graph:\n");
    static EosGraph g;
    eos_graph_init(&g);
    for (int i = 0; i < EOS_MAX_NODES; i++) {
        char name[16];
        snprintf(name, sizeof(name), "p%d", i);
        eos_graph_add_node(&g, name, EOS_NODE_PACKAGE, EOS_BUILD_CMAKE, NULL);
    }
    /* Edges added in reverse so the per-node buckets have to reorder them. */
    int added = 0;
    for (int i = EOS_MAX_NODES - 1; i > 0 && added < EOS_MAX_EDGES; i--) {
        if (eos_graph_add_edge(&g, i - 1, i) == EOS_OK) added++;
        if (i >= 2 && added < EOS_MAX_EDGES &&
            eos_graph_add_edge(&g, i - 2, i) == EOS_OK) added++;
    }
    /* Top up with i-3 -> i edges so the graph is at EOS_MAX_EDGES exactly. */
    for (int i = EOS_MAX_NODES - 1; i >= 3 && added < EOS_MAX_EDGES; i--) {
        if (eos_graph_add_edge(&g, i - 3, i) == EOS_OK) added++;
    }
    ASSERT(g.edge_count == EOS_MAX_EDGES, "graph is filled to EOS_MAX_EDGES");
    ASSERT(eos_graph_topological_sort(&g) == EOS_OK, "full graph sorts");
    int in_order = g.sorted_count == EOS_MAX_NODES;
    for (int i = 0; in_order && i < EOS_MAX_NODES; i++)
        in_order = g.sorted_order[i] == i;
    ASSERT(in_order, "a full chain sorts into chain order");
}

int main(void) {
    eos_log_set_level(EOS_LOG_ERROR);

    printf("=== EoS Graph Tests ===\n\n");

    test_graph_init();
    test_graph_add_nodes();
    test_graph_find_node();
    test_topological_sort_linear();
    test_topological_sort_diamond();
    test_cycle_detection();
    test_independent_nodes();
    test_invalid_inputs();
    test_topological_sort_matches_reference();
    test_topological_sort_full_graph();

    printf("\n=== Results: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
