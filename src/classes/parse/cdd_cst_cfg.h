/**
 * @file cdd_cst_cfg.h
 * @brief Concrete Syntax Tree (CST) cfg implementation and utilities.
 */
#ifndef CDD_CST_CFG_H
#define CDD_CST_CFG_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */
/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_c_error.h"
#include "cdd_cst_node.h"
#include <stddef.h>
/* clang-format on */

/**
 * @brief Represents the kind of a basic block.
 */
enum cdd_cst_cfg_block_kind_t {
  CDD_CST_CFG_BLOCK_ENTRY,
  CDD_CST_CFG_BLOCK_NORMAL,
  CDD_CST_CFG_BLOCK_CONDITION,
  CDD_CST_CFG_BLOCK_EXIT
};

/** @brief Control Flow Graph directed edge typedef */
typedef struct cdd_cst_cfg_edge_t cdd_cst_cfg_edge_t;
/** @brief Control Flow Graph basic block typedef */
typedef struct cdd_cst_cfg_block_t cdd_cst_cfg_block_t;

/** @brief Struct definition */
struct cdd_cst_cfg_edge_t {
  /** @brief target field */
  cdd_cst_cfg_block_t *target;
  /** @brief condition_value field */
  int is_conditional;
  /** @brief condition_value field */
  int condition_value;      /* 1 for true branch, 0 for false branch */
  cdd_cst_cfg_edge_t *next; /**< next */
};

/** @brief Control Flow Graph basic block structure. */
struct cdd_cst_cfg_block_t {
  /** @brief Unique block identifier. */
  int id;
  /** @brief Block kind classification. */
  enum cdd_cst_cfg_block_kind_t kind;
  /** @brief Array of CST statement nodes in this block. */
  cdd_cst_node_t **statements;
  /** @brief Number of statements in `statements`. */
  size_t num_statements;
  /** @brief Allocated capacity of `statements`. */
  size_t capacity;
  /** @brief Linked list of outgoing CFG edges. */
  cdd_cst_cfg_edge_t *successors;
  /** @brief Linked list of incoming CFG edges. */
  cdd_cst_cfg_edge_t *predecessors;
};

/** @brief Control Flow Graph typedef. */
typedef struct cdd_cst_cfg_t cdd_cst_cfg_t;

/** @brief Control Flow Graph container structure. */
struct cdd_cst_cfg_t {
  /** @brief Function entry basic block. */
  cdd_cst_cfg_block_t *entry_block;
  /** @brief Function exit basic block. */
  cdd_cst_cfg_block_t *exit_block;
  /** @brief Array of all basic blocks owned by this CFG. */
  cdd_cst_cfg_block_t **blocks;
  /** @brief Number of basic blocks in `blocks`. */
  size_t num_blocks;
  /** @brief Allocated capacity of `blocks`. */
  size_t capacity;
};

/**
 * @brief Constructs a Control Flow Graph (CFG) from a function definition node.
 * @param[in,out] function_node The AST node representing the function.
 * @param[out] out_cfg Pointer to store the constructed CFG.
 * @return 0 on success.
 */
C_CDD_EXPORT cdd_c_error_t cdd_cst_cfg_build(cdd_cst_node_t *function_node,
                                             cdd_cst_cfg_t **out_cfg);

/**
 * @brief Frees a CFG and all its blocks and edges.
 * @param[in,out] cfg The CFG to free.
 * @return CDD_C_SUCCESS.
 */
C_CDD_EXPORT cdd_c_error_t cdd_cst_cfg_free(cdd_cst_cfg_t *cfg);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_CST_CFG_H */
