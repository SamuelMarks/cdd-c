/**
 * @file cdd_cst_mutate.c
 * @brief Concrete Syntax Tree (CST) mutate implementation and utilities.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_cst_mutate.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "cdd_cst_factory.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/*
 * @brief Finds the index of a child node within its parent's children array.
 *
 * @param[in] parent Parent CST node to search.
 * @param[in] child Child CST node to locate.
 * @param[out] out_index Output pointer receiving the child index.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_NOT_FOUND if not found.
 */
cdd_c_error_t find_child_index_mutate(cdd_cst_node_t *parent,
                                      cdd_cst_node_t *child,
                                      size_t *out_index) {
  size_t i;
  for (i = 0; i < parent->num_children; i++) {
    if (parent->children[i].kind == CDD_CST_CHILD_NODE &&
        parent->children[i].val.node == child) {
      *out_index = i;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/*
 * @brief Finds the first lexical token within a CST subtree.
 *
 * @param[in] node Root CST node of subtree.
 * @param[out] out_token Output pointer receiving the first lexical token.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_NOT_FOUND if none.
 */
cdd_c_error_t find_first_token_mutate(cdd_cst_node_t *node,
                                      cdd_token_t **out_token) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_token = NULL;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      *out_token = node->children[i].val.token;
      return CDD_C_SUCCESS;
    } else {
      cdd_token_t *t = NULL;
      rc = find_first_token_mutate(node->children[i].val.node, &t);
      if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
        return rc;
      if (rc == CDD_C_SUCCESS) {
        *out_token = t;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Finds the last lexical token within a CST subtree.
 *
 * @param[in] node Root CST node of subtree.
 * @param[out] out_tok Pointer to receive the last token.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_NOT_FOUND if none.
 */
static cdd_c_error_t find_last_token_mutate(cdd_cst_node_t *node,
                                            cdd_token_t **out_tok) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = NULL;
  for (i = node->num_children; i > 0; i--) {
    size_t idx = i - 1;
    if (node->children[idx].kind == CDD_CST_CHILD_TOKEN) {
      *out_tok = node->children[idx].val.token;
      return CDD_C_SUCCESS;
    } else {
      cdd_token_t *t = NULL;
      rc = find_last_token_mutate(node->children[idx].val.node, &t);
      if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
        return rc;
      if (rc == CDD_C_SUCCESS) {
        *out_tok = t;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Frees a linked list of trivia nodes.
 *
 * @param[in] t Head of the trivia list to free.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t trivia_list_mutate_free(cdd_trivia_t *t) {
  while (t) {
    cdd_trivia_t *next = t->next;
    C_CDD_FREE(t);
    t = next;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Deep-clones a linked list of lexical trivia.
 *
 * @param[in] head Head of the trivia list to clone.
 * @param[out] out_trivia Output pointer receiving the newly cloned trivia list.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t clone_trivia_list_mutate(cdd_trivia_t *head,
                                                    cdd_trivia_t **out_trivia) {
  cdd_trivia_t *new_head = NULL;
  cdd_trivia_t *tail = NULL;
  if (!out_trivia)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_trivia = NULL;
  while (head) {
    cdd_trivia_t *t = (cdd_trivia_t *)C_CDD_CALLOC(1, sizeof(cdd_trivia_t));
    if (!t) {
      C_CDD_LOG_DEBUG("ENOMEM: OOM");
      while (new_head) {
        cdd_trivia_t *tmp = new_head;
        new_head = new_head->next;
        C_CDD_FREE(tmp);
      }
      return CDD_C_ERROR_MEMORY;
    }
    t->kind = head->kind;
    t->start = head->start;
    t->length = head->length;
    if (!new_head) {
      new_head = t;
      tail = t;
    } else {
      tail->next = t;
      tail = t;
    }
    head = head->next;
  }
  *out_trivia = new_head;
  return CDD_C_SUCCESS;
}

/*
 * @brief Tracks a synthesized token in the CST tree's `synthesized_tokens`
 * array.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] tok Synthesized token to register.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
cdd_c_error_t track_synthesized_token_mutate(cdd_cst_tree_t *tree,
                                             cdd_token_t *tok) {
  if (tree->num_synthesized >= tree->synthesized_capacity) {
    size_t new_cap =
        tree->synthesized_capacity == 0 ? 16 : tree->synthesized_capacity * 2;
    cdd_token_t **new_arr = (cdd_token_t **)C_CDD_REALLOC(
        tree->synthesized_tokens, new_cap * sizeof(cdd_token_t *));
    if (!new_arr) {
      C_CDD_LOG_DEBUG("ENOMEM: OOM");
      return CDD_C_ERROR_MEMORY;
    }
    tree->synthesized_tokens = new_arr;
    tree->synthesized_capacity = new_cap;
  }
  tree->synthesized_tokens[tree->num_synthesized++] = tok;
  return CDD_C_SUCCESS;
}

/*
 * @brief Replaces `old_node` with `new_node` in its parent's children array,
 * preserving boundary trivia.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] old_node Existing CST node to replace.
 * @param[in,out] new_node Replacement CST node.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_replace_node(cdd_cst_tree_t *tree,
                                   cdd_cst_node_t *old_node,
                                   cdd_cst_node_t *new_node) {
  cdd_cst_node_t *parent;
  size_t idx;
  cdd_c_error_t rc;
  cdd_token_t *old_first, *old_last, *new_first, *new_last;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!tree || !old_node || !new_node)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  parent = old_node->parent;
  if (!parent)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = find_child_index_mutate(parent, old_node, &idx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Swap trivia */
  rc = find_first_token_mutate(old_node, &old_first);
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
    return rc;
  rc = find_first_token_mutate(new_node, &new_first);
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
    return rc;
  rc = find_last_token_mutate(old_node, &old_last);
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
    return rc;
  rc = find_last_token_mutate(new_node, &new_last);
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
    return rc;

  if (old_first && new_first && !new_first->leading_trivia) {
    new_first->leading_trivia = old_first->leading_trivia;
    old_first->leading_trivia = NULL;
  }
  if (old_last && new_last && !new_last->trailing_trivia) {
    new_last->trailing_trivia = old_last->trailing_trivia;
    old_last->trailing_trivia = NULL;
  }

  parent->children[idx].val.node = new_node;
  new_node->parent = parent;

  old_node->parent = NULL;

  return CDD_C_SUCCESS;
}

/*
 * @brief Ensures a newline trivia separates a preceding preprocessor token
 * child from a newly inserted or spliced AST child.
 *
 * @param[in] prev_ch Immediate preceding CST child entry.
 * @param[in,out] cur_ch Newly inserted CST child entry following `prev_ch`.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
cdd_c_error_t cst_ensure_newline_after_preproc(const cdd_cst_child_t *prev_ch,
                                               const cdd_cst_child_t *cur_ch) {
  cdd_token_t *prev_tok = NULL;
  cdd_token_t *cur_tok = NULL;
  cdd_trivia_t *nl_triv;
  cdd_c_error_t rc;

  if (prev_ch->kind == CDD_CST_CHILD_TOKEN) {
    prev_tok = prev_ch->val.token;
  } else {
    rc = find_last_token_mutate(prev_ch->val.node, &prev_tok);
    if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
      return rc;
  }
  if (!prev_tok)
    return CDD_C_SUCCESS;
  if (!((prev_tok->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
         prev_tok->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
        (prev_tok->kind == CDD_TOKEN_OTHER && prev_tok->length > 0 &&
         prev_tok->start[0] == '#'))) {
    return CDD_C_SUCCESS;
  }

  if (cur_ch->kind == CDD_CST_CHILD_TOKEN) {
    cur_tok = cur_ch->val.token;
  } else {
    rc = find_first_token_mutate(cur_ch->val.node, &cur_tok);
    if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
      return rc;
  }
  if (!cur_tok)
    return CDD_C_SUCCESS;
  if ((cur_tok->leading_trivia &&
       cur_tok->leading_trivia->kind == TRIVIA_NEWLINE) ||
      (cur_tok->length > 0 && cur_tok->start[0] == '\n')) {
    return CDD_C_SUCCESS;
  }

  nl_triv = (cdd_trivia_t *)C_CDD_CALLOC(1, sizeof(cdd_trivia_t));
  if (!nl_triv)
    return CDD_C_ERROR_MEMORY;
  nl_triv->kind = TRIVIA_NEWLINE;
  nl_triv->start = (const uint8_t *)"\n";
  nl_triv->length = 1;
  nl_triv->next = cur_tok->leading_trivia;
  cur_tok->leading_trivia = nl_triv;
  return CDD_C_SUCCESS;
}

/*
 * @brief Inserts a child CST node at a specific index in a parent node.
 *
 * @param[in,out] parent Parent CST node.
 * @param[in] idx Child index at which to insert `new_node`.
 * @param[in,out] new_node Child CST node to insert.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_insert_child_node_at(cdd_cst_node_t *parent, size_t idx,
                                           cdd_cst_node_t *new_node) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!parent || !new_node || idx > parent->num_children)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (parent->num_children >= parent->capacity) {
    size_t new_cap = parent->capacity + 1;
    cdd_cst_child_t *new_arr = (cdd_cst_child_t *)C_CDD_REALLOC(
        parent->children, new_cap * sizeof(cdd_cst_child_t));
    if (!new_arr) {
      C_CDD_LOG_DEBUG("ENOMEM: OOM");
      return CDD_C_ERROR_MEMORY;
    }
    parent->children = new_arr;
    parent->capacity = new_cap;
  }

  if (idx > 0) {
    cdd_cst_child_t tmp_ch;
    cdd_c_error_t nl_rc;
    tmp_ch.kind = CDD_CST_CHILD_NODE;
    tmp_ch.val.node = new_node;
    nl_rc =
        cst_ensure_newline_after_preproc(&parent->children[idx - 1], &tmp_ch);
    if (nl_rc != CDD_C_SUCCESS)
      return nl_rc;
  }

  if (idx < parent->num_children) {
    memmove(&parent->children[idx + 1], &parent->children[idx],
            (parent->num_children - idx) * sizeof(cdd_cst_child_t));
  }

  parent->children[idx].kind = CDD_CST_CHILD_NODE;
  parent->children[idx].val.node = new_node;
  new_node->parent = parent;
  parent->num_children++;

  return CDD_C_SUCCESS;
}

/*
 * @brief Inserts `new_node` into its parent's children array immediately before
 * `target_node`.
 *
 * @param[in,out] target_node Reference sibling CST node.
 * @param[in,out] new_node CST node to insert before `target_node`.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_insert_node_before(cdd_cst_node_t *target_node,
                                         cdd_cst_node_t *new_node) {
  size_t idx;
  cdd_c_error_t rc;
  if (!target_node || !new_node || !target_node->parent)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = find_child_index_mutate(target_node->parent, target_node, &idx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return cdd_cst_insert_child_node_at(target_node->parent, idx, new_node);
}

/*
 * @brief Inserts `new_node` into its parent's children array immediately after
 * `target_node`.
 *
 * @param[in,out] target_node Reference sibling CST node.
 * @param[in,out] new_node CST node to insert after `target_node`.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_insert_node_after(cdd_cst_node_t *target_node,
                                        cdd_cst_node_t *new_node) {
  size_t idx;
  cdd_c_error_t rc;
  if (!target_node || !new_node || !target_node->parent)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = find_child_index_mutate(target_node->parent, target_node, &idx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return cdd_cst_insert_child_node_at(target_node->parent, idx + 1, new_node);
}

/*
 * @brief Detaches `node` from its parent CST node and clears its boundary
 * trivia.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] node CST node to detach from its parent.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_detach_node(cdd_cst_tree_t *tree, cdd_cst_node_t *node) {
  size_t idx;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  cdd_cst_node_t *parent;
  cdd_token_t *first_tok = NULL, *last_tok = NULL;

  if (!tree || !node || !node->parent)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  parent = node->parent;

  rc = find_child_index_mutate(parent, node, &idx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = find_first_token_mutate(node, &first_tok);
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
    return rc;

  rc = find_last_token_mutate(node, &last_tok);
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_NOT_FOUND)
    return rc;

  if (first_tok && first_tok->leading_trivia) {
    rc_free = CDD_C_FIRST_ERR(
        rc_free, trivia_list_mutate_free(first_tok->leading_trivia));
    first_tok->leading_trivia = NULL;
  }

  if (last_tok && last_tok->trailing_trivia) {
    rc_free = CDD_C_FIRST_ERR(
        rc_free, trivia_list_mutate_free(last_tok->trailing_trivia));
    last_tok->trailing_trivia = NULL;
  }

  if (idx < parent->num_children - 1) {
    memmove(&parent->children[idx], &parent->children[idx + 1],
            (parent->num_children - idx - 1) * sizeof(cdd_cst_child_t));
  }
  parent->num_children--;

  node->parent = NULL;

  return rc_free;
}

/*
 * @brief Deep-clones a CST subtree (including tokens and trivia) and registers
 * synthesized tokens in `tree`.
 *
 * @param[in,out] tree Owning CST tree for synthesized tokens.
 * @param[in] root Root CST node of the subtree to clone.
 * @param[out] out_clone Output pointer receiving the newly cloned subtree root.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_clone_tree(cdd_cst_tree_t *tree, cdd_cst_node_t *root,
                                 cdd_cst_node_t **out_clone) {
  cdd_cst_node_t *clone;
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  if (!tree || !root || !out_clone)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  clone = (cdd_cst_node_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_node_t));
  if (!clone) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM");
    return CDD_C_ERROR_MEMORY;
  }

  clone->kind = root->kind;
  if (root->num_children > 0) {
    clone->capacity = root->capacity;
    clone->children = (cdd_cst_child_t *)C_CDD_REALLOC(
        NULL, clone->capacity * sizeof(cdd_cst_child_t));
    if (!clone->children) {
      C_CDD_FREE(clone);
      return CDD_C_ERROR_MEMORY;
    }

    for (i = 0; i < root->num_children; i++) {
      if (root->children[i].kind == CDD_CST_CHILD_TOKEN) {
        cdd_token_t *orig_tok = root->children[i].val.token;
        cdd_token_t *new_tok =
            (cdd_token_t *)C_CDD_CALLOC(1, sizeof(cdd_token_t));
        if (!new_tok) {
          rc = CDD_C_ERROR_MEMORY;
          goto err;
        }

        *new_tok = *orig_tok;
        rc = clone_trivia_list_mutate(orig_tok->leading_trivia,
                                      &new_tok->leading_trivia);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(new_tok);
          goto err;
        }
        rc = clone_trivia_list_mutate(orig_tok->trailing_trivia,
                                      &new_tok->trailing_trivia);
        if (rc != CDD_C_SUCCESS) {
          rc_free = CDD_C_FIRST_ERR(
              rc_free, trivia_list_mutate_free(new_tok->leading_trivia));
          C_CDD_FREE(new_tok);
          goto err;
        }

        rc = track_synthesized_token_mutate(tree, new_tok);
        if (rc != CDD_C_SUCCESS) {
          rc_free = CDD_C_FIRST_ERR(
              rc_free, trivia_list_mutate_free(new_tok->leading_trivia));
          rc_free = CDD_C_FIRST_ERR(
              rc_free, trivia_list_mutate_free(new_tok->trailing_trivia));
          C_CDD_FREE(new_tok);
          goto err;
        }

        clone->children[clone->num_children].kind = CDD_CST_CHILD_TOKEN;
        clone->children[clone->num_children].val.token = new_tok;
        clone->num_children++;
      } else {
        cdd_cst_node_t *child_clone;
        rc = cdd_cst_clone_tree(tree, root->children[i].val.node, &child_clone);
        if (rc != CDD_C_SUCCESS)
          goto err;

        child_clone->parent = clone;
        clone->children[clone->num_children].kind = CDD_CST_CHILD_NODE;
        clone->children[clone->num_children].val.node = child_clone;
        clone->num_children++;
      }
    }
  }

  *out_clone = clone;
  return rc_free;

err: {
  cdd_c_error_t rc_f = cdd_cst_node_free(clone);
  return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
}
}

/*
 * @brief Removes a child entry at index `idx` from a CST node's children array
 * in-place.
 *
 * @param[in,out] node Target CST node.
 * @param[in] idx Child index to remove.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if out of
 * bounds.
 */
cdd_c_error_t cdd_cst_remove_child(cdd_cst_node_t *node, size_t idx) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!node || idx >= node->num_children)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = idx; i + 1 < node->num_children; i++) {
    node->children[i] = node->children[i + 1];
  }
  node->num_children--;
  return CDD_C_SUCCESS;
}

/*
 * @brief Replaces a token child at index `idx` with `new_tok` in-place.
 *
 * @param[in,out] node Target CST node.
 * @param[in] idx Index of the token child to replace.
 * @param[in] new_tok Replacement lexical token.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
cdd_c_error_t cdd_cst_replace_token_child(cdd_cst_node_t *node, size_t idx,
                                          cdd_token_t *new_tok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!node || idx >= node->num_children || !new_tok)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (node->children[idx].kind != CDD_CST_CHILD_TOKEN)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  node->children[idx].val.token = new_tok;
  return CDD_C_SUCCESS;
}
