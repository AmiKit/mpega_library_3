/* For the tests on the host: what struct Hook needs. */

#ifndef EXEC_NODES_H
#define EXEC_NODES_H

struct MinNode {
    struct MinNode *mln_Succ;
    struct MinNode *mln_Pred;
};

#endif /* EXEC_NODES_H */
