/**
 * @file c_lowering_anon_agg.c
 * @brief Strict ISO C89 anonymous struct/union member flattening and aggregate
 * symbol lookup.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_anon_agg.c`. */
#define C_LOW_FILE_SALT 0x22000
#endif

/**
 * @brief Anonymous `struct`/`union` member mapping entry for strict ISO C89
 * lowering (`owner.member` -> `owner.__anon_N.member`).
 */
struct c_low_anon_map_t {
  char owner_tag[96]; /**< Enclosing struct/union tag (if named) */
  char owner_td[96];  /**< Enclosing typedef alias (if typedef'd) */
  char member[96];    /**< Direct or nested anonymous member identifier */
  char path[192];     /**< Replacement field chain (e.g. `__anon_0.score`) */
  int from_hdr;       /**< 1 if imported read-only from an included header */
};

/**
 * @brief Appends one anonymous-aggregate field mapping entry onto `*maps`.
 *
 * @param[in,out] maps Dynamic mapping array pointer.
 * @param[in,out] num_maps Current entry count.
 * @param[in,out] cap_maps Current allocated capacity.
 * @param[in] owner_tag Enclosing struct/union tag (or empty).
 * @param[in] owner_td Enclosing typedef name (or empty).
 * @param[in] prefix_path Lowered `__anon_N` prefix path.
 * @param[in] mstart Field identifier bytes.
 * @param[in] mlen Field identifier length (`< 95`).
 * @param[in] from_hdr 1 if imported read-only from an `#include` header.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t c_low_push_anon_map(
    struct c_low_anon_map_t **maps, size_t *num_maps, size_t *cap_maps,
    const char *owner_tag, const char *owner_td, const char *prefix_path,
    const uint8_t *mstart, size_t mlen, int from_hdr) {
  struct c_low_anon_map_t *ent;
  if (*num_maps == *cap_maps) {
    size_t ncap = (*cap_maps == 0) ? 16 : (*cap_maps * 2);
    struct c_low_anon_map_t *narr = NULL;
    cdd_c_error_t rc = gnu_malloc(ncap * sizeof(*narr), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*num_maps > 0)
      memcpy(narr, *maps, *num_maps * sizeof(*narr));
    C_CDD_FREE(*maps);
    *maps = narr;
    *cap_maps = ncap;
  }
  ent = &(*maps)[(*num_maps)++];
  CDD_SNPRINTF(ent->owner_tag, sizeof(ent->owner_tag), "%s", owner_tag);
  CDD_SNPRINTF(ent->owner_td, sizeof(ent->owner_td), "%s", owner_td);
  memcpy(ent->member, mstart, mlen);
  ent->member[mlen] = '\0';
  CDD_SNPRINTF(ent->path, sizeof(ent->path), "%s.%s", prefix_path, ent->member);
  ent->from_hdr = from_hdr;
  return CDD_C_SUCCESS;
}

/**
 * @brief Collects direct field names declared at depth 0 inside `[lb + 1 ..
 * rb)` of an anonymous `struct`/`union` and appends them to `maps`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] ctx Lowering context.
 * @param[in] lb Opening `{` token index of the aggregate body.
 * @param[in] rb Matching `}` token index of the aggregate body.
 * @param[in] owner_tag Enclosing outer struct/union tag (or empty).
 * @param[in] owner_td Enclosing outer typedef name (or empty).
 * @param[in] prefix_path Accumulated `__anon_K.` prefix for this body (empty at
 * top outer struct/union).
 * @param[in] mutate_tree 1 to insert `__cdd_anon_N` into `tree`, 0 read-only.
 * @param[in,out] maps Dynamic array of anonymous field mappings.
 * @param[in,out] num_maps Number of entries in `*maps`.
 * @param[in,out] cap_maps Capacity of `*maps`.
 * @param[in,out] io_changed Set to 1 if any anonymous member was lowered.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_anon_body(
    cdd_cst_tree_t *tree, struct c_lowering_ctx_t *ctx, size_t lb, size_t rb,
    const char *owner_tag, const char *owner_td, const char *prefix_path,
    int mutate_tree, struct c_low_anon_map_t **maps, size_t *num_maps,
    size_t *cap_maps, int *io_changed);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_scan_anon_body`. */
#define c_low_scan_anon_body(tree, ctx, lb, rb, ot, otd, pfx, mut, mp, nmp,    \
                             cmp, chg)                                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_scan_anon_body((tree), (ctx), (lb), (rb), (ot), (otd),   \
                                     (pfx), (mut), (mp), (nmp), (cmp), (chg)))
#endif

/* Recursively scans a struct/union body `toks[lb+1..rb)` for anonymous and
   nested aggregates. */
static NO_DISCARD cdd_c_error_t(c_low_scan_anon_body)(
    cdd_cst_tree_t *tree, struct c_lowering_ctx_t *ctx, size_t lb, size_t rb,
    const char *owner_tag, const char *owner_td, const char *prefix_path,
    int mutate_tree, struct c_low_anon_map_t **maps, size_t *num_maps,
    size_t *cap_maps, int *io_changed) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t cur = lb + 1;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif

  while (cur < rb) {
    size_t st_s, st_e;
    int is_sub_agg = 0;
    size_t sub_kw = 0, sub_lb = 0, sub_rb = 0;

    rc = c_low_next_code_tok(toks, cur, rb, &cur);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur >= rb)
      break;
    st_s = cur;
    st_e = cur;

    for (;; st_e++) {
      int agg_k = 0;
      if (!is_sub_agg) {
        rc = c_low_tok_is_agg_kw(&toks[st_e], &agg_k);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (agg_k) {
          int eq_en = 0;
          rc = c_low_tok_eq(&toks[st_e], "enum", &eq_en);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!eq_en) {
            size_t lk = 0;
            int lk_id = 0;
            rc = c_low_next_nz(toks, st_e + 1, rb, &lk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_is_ident_tok(&toks[lk], &lk_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (lk_id) {
              rc = c_low_next_nz(toks, lk + 1, rb, &lk);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (toks[lk].kind == CDD_TOKEN_LBRACE) {
              size_t mr = rb;
              rc = c_low_find_matching_rbrace(toks, lk, rb, &mr);
              if (rc != CDD_C_SUCCESS)
                return rc;
              is_sub_agg = 1;
              sub_kw = st_e;
              sub_lb = lk;
              sub_rb = mr;
              st_e = mr;
              continue;
            }
          }
        }
      }
      if (toks[st_e].kind == CDD_TOKEN_LBRACE) {
        rc = c_low_find_matching_rbrace(toks, st_e, rb, &st_e);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (toks[st_e].kind == CDD_TOKEN_SEMICOLON) {
        break;
      }
    }

    if (is_sub_agg) {
      /* Check if there is any member declarator between `sub_rb + 1` and `;` */
      size_t dk = sub_rb + 1;
      int has_decl = 0;
      while (dk < st_e) {
        int dk_id = 0;
        rc = c_low_is_ident_tok(&toks[dk], &dk_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (dk_id) {
          has_decl = 1;
          break;
        }
        dk++;
      }
      if (!has_decl ||
          (!mutate_tree && toks[dk].length > 11 && toks[dk].length < 32 &&
           memcmp(toks[dk].start, "__cdd_anon_", 11) == 0)) {
        /* Anonymous `struct`/`union` member! Name it `__cdd_anon_N`. */
        char anon_nm[32];
        char ins_s[40];
        char next_pfx[192];
        if (!has_decl) {
          CDD_SNPRINTF(anon_nm, sizeof(anon_nm), "__cdd_anon_%d",
                       ctx->anon_fld_idx++);
          if (mutate_tree) {
            size_t tk_tag = 0;
            rc = c_low_next_nz(toks, sub_kw + 1, sub_lb, &tk_tag);
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(ins_s, sizeof(ins_s), " %s", anon_nm);
            /* Strip synthetic `_cdd_anon_K` tag if GNU pass inserted one */
            if (tk_tag < sub_lb) {
              int sw_an = 0;
              rc = c_low_tok_starts_with(&toks[tk_tag], "_cdd_anon_", &sw_an);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (sw_an) {
                rc = replace_token_with_text(tree, &toks[tk_tag],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
            rc = c_low_append_tok(tree, &toks[sub_rb], ins_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            *io_changed = 1;
          }
        } else {
          memcpy(anon_nm, toks[dk].start, toks[dk].length);
          anon_nm[toks[dk].length] = '\0';
        }
        if (prefix_path[0] != '\0') {
          CDD_SNPRINTF(next_pfx, sizeof(next_pfx), "%s.%s", prefix_path,
                       anon_nm);
        } else {
          CDD_SNPRINTF(next_pfx, sizeof(next_pfx), "%s", anon_nm);
        }
        rc = c_low_scan_anon_body(tree, ctx, sub_lb, sub_rb, owner_tag,
                                  owner_td, next_pfx, mutate_tree, maps,
                                  num_maps, cap_maps, io_changed);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        /* Named nested struct/union member `struct { ... } str;`: recurse on
           its body as its own enclosing aggregate, and if `prefix_path != ""`
           also register `str` under `prefix_path.str`! */
        char sub_tag[96];
        size_t tk_tag = 0;
        int tag_id = 0;
        int saved_anon_idx = ctx->anon_fld_idx;
        rc = c_low_next_nz(toks, sub_kw + 1, sub_lb, &tk_tag);
        if (rc != CDD_C_SUCCESS)
          return rc;
        sub_tag[0] = '\0';
        rc = c_low_is_ident_tok(&toks[tk_tag], &tag_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tag_id) {
          rc = c_low_slice_text(toks, tk_tag, tk_tag + 1, sub_tag,
                                sizeof(sub_tag));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        ctx->anon_fld_idx = 0;
        rc = c_low_scan_anon_body(tree, ctx, sub_lb, sub_rb, sub_tag, "", "",
                                  mutate_tree, maps, num_maps, cap_maps,
                                  io_changed);
        if (rc != CDD_C_SUCCESS) {
          ctx->anon_fld_idx = saved_anon_idx;
          return rc;
        }
        ctx->anon_fld_idx = saved_anon_idx;
        if (prefix_path[0] != '\0') {
          size_t seg_s = sub_rb + 1;
          while (seg_s < st_e) {
            size_t seg_e = 0;
            size_t id_k = 0, sk;
            int found_id = 0, pd = 0;
            rc = c_low_scan_init_item_end(toks, seg_s, st_e, 0, &seg_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            for (sk = seg_s; sk < seg_e; sk++) {
              int dlt = C_LOW_TOK_NEST_DELTA(toks[sk].kind);
              if (dlt != 0)
                pd += dlt;
              else if (pd == 0) {
                int sk_id = 0;
                rc = c_low_is_ident_tok(&toks[sk], &sk_id);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (sk_id) {
                  id_k = sk;
                  found_id = 1;
                }
              }
            }
            if (found_id && toks[id_k].length < 95) {
              rc = c_low_push_anon_map(maps, num_maps, cap_maps, owner_tag,
                                       owner_td, prefix_path, toks[id_k].start,
                                       toks[id_k].length, !mutate_tree);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            seg_s = (seg_e < st_e) ? (seg_e + 1) : seg_e;
          }
        }
      }
    } else if (prefix_path[0] != '\0') {
      /* Direct scalar/pointer/array field inside an anonymous aggregate */
      size_t sp = st_s;
      for (;;) {
        int is_ts = 0;
        if (sp > st_s && toks[sp - 1].kind == CDD_TOKEN_KEYWORD_STRUCT) {
          sp++;
          continue;
        }
        rc = c_low_tok_is_type_starter(ctx, &toks[sp], &is_ts);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ts)
          break;
        if (strchr(";,[:", (char)toks[sp + 1].start[0]) != NULL)
          break;
        sp++;
      }
      while (sp < st_e) {
        size_t se = 0;
        size_t id_k = 0, sk;
        int found_id = 0, pd = 0;
        rc = c_low_scan_init_item_end(toks, sp, st_e, 0, &se);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (sk = sp; sk < se; sk++) {
          int dlt = C_LOW_TOK_NEST_DELTA(toks[sk].kind);
          if (dlt != 0)
            pd += dlt;
          else if (pd == 0 && toks[sk].kind == CDD_TOKEN_COLON)
            break;
          else if (pd == 0) {
            int sk_id = 0;
            rc = c_low_is_ident_tok(&toks[sk], &sk_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sk_id) {
              int sk_cvr = 0;
              rc = c_low_is_cvr_qual_tok(&toks[sk], &sk_cvr);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!sk_cvr) {
                id_k = sk;
                found_id = 1;
              }
            }
          }
        }
        if (found_id && toks[id_k].length < 95) {
          rc = c_low_push_anon_map(maps, num_maps, cap_maps, owner_tag,
                                   owner_td, prefix_path, toks[id_k].start,
                                   toks[id_k].length, !mutate_tree);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        sp = (se < st_e) ? (se + 1) : se;
      }
    }
    cur = st_e + 1;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Rebuilds `ctx->sem_env` after in-place CST token reparsing.
 */
cdd_c_error_t c_low_refresh_anon_sem_env(struct c_lowering_ctx_t *ctx) {
  cdd_c_error_t f_rc = cdd_cst_scope_env_free(ctx->sem_env);
  ctx->sem_env = NULL;
  return cdd_c_keep_err(
      f_rc, cdd_cst_build_semantic_info_ex(ctx->tree, ctx->config->include_dirs,
                                           ctx->config->num_include_dirs,
                                           &ctx->sem_env));
}

/**
 * @brief Scans all top-level `struct`/`union` definitions in `scan_tree` for
 * anonymous aggregate members and appends their field paths to `*maps`.
 *
 * @param[in,out] scan_tree CST tree to scan (mutated only when `mutate_tree`).
 * @param[in,out] ctx Lowering context.
 * @param[in] mutate_tree 1 to insert `__cdd_anon_N` into `scan_tree`, 0
 * read-only.
 * @param[in,out] maps Dynamic array of anonymous field mappings.
 * @param[in,out] num_maps Number of entries in `*maps`.
 * @param[in,out] cap_maps Capacity of `*maps`.
 * @param[in,out] io_changed Set to 1 if `scan_tree` was mutated.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_tree_anon_aggs(
    cdd_cst_tree_t *scan_tree, struct c_lowering_ctx_t *ctx, int mutate_tree,
    struct c_low_anon_map_t **maps, size_t *num_maps, size_t *cap_maps,
    int *io_changed) {
  cdd_token_t *toks;
  size_t n;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  toks = scan_tree->base_tokens->tokens;
  n = scan_tree->base_tokens->size;

  for (i = 0; i < n; i++) {
    int agg_k = 0;
    int eq_en = 0;
    size_t lk = 0, rb = 0, pk = 0;
    char o_tag[96];
    char o_td[96];
    int has_td = 0;
    if (toks[i].length == 0)
      continue;
    rc = c_low_tok_is_agg_kw(&toks[i], &agg_k);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!agg_k)
      continue;
    rc = c_low_tok_eq(&toks[i], "enum", &eq_en);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq_en)
      continue;
    rc = c_low_prev_nz(toks, i, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pk > 0) {
      int eq_td = 0;
      rc = c_low_tok_eq(&toks[pk - 1], "typedef", &eq_td);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_td)
        has_td = 1;
    }
    o_tag[0] = '\0';
    o_td[0] = '\0';
    rc = c_low_next_nz(toks, i + 1, n, &lk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (lk < n) {
      int lk_id = 0;
      rc = c_low_is_ident_tok(&toks[lk], &lk_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lk_id) {
        rc = c_low_slice_text(toks, lk, lk + 1, o_tag, sizeof(o_tag));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, lk + 1, n, &lk);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    if (lk >= n || toks[lk].kind != CDD_TOKEN_LBRACE)
      continue;
    rc = c_low_find_matching_rbrace(toks, lk, n, &rb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rb >= n)
      continue;
    if (has_td) {
      size_t tk = 0;
      rc = c_low_next_nz(toks, rb + 1, n, &tk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (tk < n) {
        int tk_id = 0;
        rc = c_low_is_ident_tok(&toks[tk], &tk_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tk_id) {
          rc = c_low_slice_text(toks, tk, tk + 1, o_td, sizeof(o_td));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
    ctx->anon_fld_idx = 0;
    rc =
        c_low_scan_anon_body(scan_tree, ctx, lk, rb, o_tag, o_td, "",
                             mutate_tree, maps, num_maps, cap_maps, io_changed);
    if (rc != CDD_C_SUCCESS)
      return rc;
    i = rb;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Reads, parses, and scans an included header file for anonymous
 * struct/union member rewrite paths without mutating the header.
 *
 * @param[in] fp Open readable file handle (closed before return).
 * @param[in,out] ctx Lowering context.
 * @param[in,out] maps Accumulated member-to-path rewrite entries.
 * @param[in,out] num_maps Active entry count in `*maps`.
 * @param[in,out] cap_maps Allocated entry capacity of `*maps`.
 * @return CDD_C_SUCCESS on success, or error code on IO/parse/allocation error.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_included_header_file(
    FILE *fp, struct c_lowering_ctx_t *ctx, struct c_low_anon_map_t **maps,
    size_t *num_maps, size_t *cap_maps) {
  char *hbuf = NULL;
  size_t hlen = 0;
  cdd_cst_tree_t *htree = NULL;
  int hdr_chg = 0;
  cdd_c_error_t rc = read_from_fh(fp, &hbuf, &hlen);
  if (rc != CDD_C_SUCCESS) {
    fclose(fp);
    return rc;
  }
  fclose(fp);
  rc = cdd_cst_parse(az_span_create_from_str(hbuf), &htree);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(hbuf);
    return rc;
  }
  rc = c_low_scan_tree_anon_aggs(htree, ctx, 0, maps, num_maps, cap_maps,
                                 &hdr_chg);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(hbuf);
    return cdd_c_keep_err(rc, cdd_cst_tree_free(htree));
  }
  C_CDD_FREE(hbuf);
  return cdd_cst_tree_free(htree);
}

/* See c_lowering_legacy_internal.h for `c_lower_anon_aggregates` documentation.
 */
NO_DISCARD cdd_c_error_t c_lower_anon_aggregates(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks;
  size_t n;
  size_t i;
  struct c_low_anon_map_t *maps = NULL;
  size_t num_maps = 0, cap_maps = 0;
  int changed = 0;
  int is_pure_c89;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  is_pure_c89 =
      ((ctx->is_iso_c89 &&
        ctx->config->target_profile != CDD_TARGET_PROFILE_WATCOM) ||
       ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
       (ctx->is_msvc && (ctx->config->target_c89 || ctx->config->target_c99)));
  if (!is_pure_c89)
    return CDD_C_SUCCESS;

  toks = tree->base_tokens->tokens;
  n = tree->base_tokens->size;

  rc = c_low_scan_tree_anon_aggs(tree, ctx, 1, &maps, &num_maps, &cap_maps,
                                 &changed);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (tree->source_dir != NULL || (ctx->config->include_dirs != NULL &&
                                   ctx->config->num_include_dirs > 0)) {
    size_t use_cur = (tree->source_dir != NULL && tree->source_dir[0] != '\0');
    size_t n_inc =
        (ctx->config->include_dirs != NULL) ? ctx->config->num_include_dirs : 0;
    for (i = 0; i < n; i++) {
      const cdd_token_t *it = &toks[i];
      if (it->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        const char *is = (const char *)it->start;
        const char *q1 = (const char *)memchr(is, '"', it->length);
        if (q1 != NULL) {
          size_t rem = it->length - (size_t)(q1 + 1 - is);
          const char *q2 = (const char *)memchr(q1 + 1, '"', rem);
          if (q2 != NULL && q2 > q1 + 1) {
            size_t di;
            for (di = 0; di < use_cur + n_inc; di++) {
              const char *dir = (use_cur && di == 0)
                                    ? tree->source_dir
                                    : ctx->config->include_dirs[di - use_cur];
              if (dir != NULL && dir[0] != '\0') {
                struct c_low_strbuf_t pb;
                FILE *fp = NULL;
                memset(&pb, 0, sizeof(pb));
                rc = c_low_sb_append_n(&pb, 2, dir, "/");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(pb.data);
                  goto cleanup;
                }
                rc = c_low_sb_append_len(&pb, q1 + 1, (size_t)(q2 - (q1 + 1)));
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(pb.data);
                  goto cleanup;
                }
#if defined(_MSC_VER)
                if (fopen_s(&fp, pb.data, "rb") != 0)
                  fp = NULL;
#else
                fp = fopen(pb.data, "rb");
#endif
                rc = c_low_sb_free(&pb);
                if (rc != CDD_C_SUCCESS) {
                  if (fp)
                    fclose(fp);
                  goto cleanup;
                }
                if (fp != NULL) {
                  rc = c_low_scan_included_header_file(fp, ctx, &maps,
                                                       &num_maps, &cap_maps);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  break;
                }
              }
            }
          }
        }
      }
    }
  }

  if (num_maps == 0)
    goto cleanup;

  /* Rewrite `p->member`, `s.member`, `arr[j].member`, and `.member` accesses */
  for (i = 0; i + 1 < n; i++) {
    size_t fld_idx = 0;
    int fld_id = 0;
    size_t mi;
    const struct c_low_anon_map_t *best = NULL;
    if (toks[i].kind != CDD_TOKEN_DOT && toks[i].kind != CDD_TOKEN_ARROW)
      continue;
    rc = c_low_next_nz(toks, i + 1, n, &fld_idx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (fld_idx >= n)
      continue;
    rc = c_low_is_ident_tok(&toks[fld_idx], &fld_id);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!fld_id)
      continue;

    for (mi = 0; mi < num_maps; mi++) {
      int eq_m = 0;
      rc = c_low_tok_eq(&toks[fld_idx], maps[mi].member, &eq_m);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (eq_m) {
        /* Extract postfix base expression `[bs .. i)` before `.` or `->` */
        size_t bs = i;
        for (;;) {
          size_t pk_nz = 0;
          size_t pk;
          int pk_id = 0;
          rc = c_low_prev_nz(toks, bs, &pk_nz);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          pk = pk_nz - 1;
          if (toks[pk].kind == CDD_TOKEN_RBRACKET ||
              toks[pk].kind == CDD_TOKEN_RPAREN) {
            int d = 1;
            while (d > 0) {
              pk--;
              d -= C_LOW_TOK_NEST_DELTA(toks[pk].kind);
            }
            bs = pk;
            continue;
          }
          rc = c_low_is_ident_tok(&toks[pk], &pk_id);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (pk_id || toks[pk].kind == CDD_TOKEN_DOT ||
              toks[pk].kind == CDD_TOKEN_ARROW) {
            bs = pk;
            continue;
          }
          break;
        }

        if (bs < i) {
          char bty[128];
          int is_tn = 0;
          const cdd_cst_scope_t *sc = NULL;
          int match_owner = 0;
          bty[0] = '\0';
          rc = c_low_scope_at_tok(ctx, ctx->sem_env->global_scope, bs, &sc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[bs], i - bs,
                                        CDD_CST_TYPE_MODE_RVALUE, bty,
                                        sizeof(bty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (maps[mi].owner_tag[0] != '\0' &&
              strstr(bty, maps[mi].owner_tag) != NULL)
            match_owner = 1;
          if (maps[mi].owner_td[0] != '\0' &&
              strstr(bty, maps[mi].owner_td) != NULL)
            match_owner = 1;
          if (match_owner) {
            best = &maps[mi];
            break;
          }
          if ((maps[mi].owner_tag[0] != '\0') |
              (maps[mi].owner_td[0] != '\0')) {
            continue;
          }
        }
        if (!best)
          best = &maps[mi];
      }
    }

    if (best) {
      const char *pre_pooled_p = NULL;
      rc = cdd_pool_string_safe(tree, best->path, &pre_pooled_p);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, &toks[fld_idx], CDD_TOKEN_IDENTIFIER,
                                   pre_pooled_p, strlen(pre_pooled_p));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      changed = 1;
      i = fld_idx;
    }
  }

  if (!changed)
    goto cleanup;

  /* Refresh CST & semantic environment so downstream passes see `__anon_N` */
  rc = cdd_cst_reparse_in_place(tree);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = c_low_refresh_anon_sem_env(ctx);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(maps);
    return rc;
  }

cleanup:
  C_CDD_FREE(maps);
  return rc;
}

cdd_c_error_t
c_lower_anon_aggregates_standalone(cdd_cst_tree_t *tree,
                                   const cdd_transform_config_t *config,
                                   cdd_cst_scope_env_t **io_sem_env) {
  struct c_lowering_ctx_t ctx;
  int caller_owns_sem;
  int need_flat;
  cdd_c_error_t rc;

  need_flat = (config != NULL &&
               (config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
                config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                (config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN &&
                 (config->target_c89 || config->target_c99)) ||
                (config->target_profile == CDD_TARGET_PROFILE_DEFAULT &&
                 config->target_c89)));
  if (!need_flat)
    return CDD_C_SUCCESS;

  memset(&ctx, 0, sizeof(ctx));
  ctx.tree = tree;
  ctx.config = config;
  ctx.is_legacy_c89 =
      (config->target_profile != CDD_TARGET_PROFILE_MSVC_MODERN ||
       config->target_c89 != 0);
  ctx.is_iso_c89 = (config->target_profile != CDD_TARGET_PROFILE_MSVC_LEGACY &&
                    config->target_profile != CDD_TARGET_PROFILE_MSVC_MODERN);
  ctx.is_msvc = (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                 config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN);

  caller_owns_sem = (*io_sem_env != NULL);
  if (caller_owns_sem) {
    ctx.sem_env = *io_sem_env;
  } else {
    rc = cdd_cst_build_semantic_info_ex(tree, config->include_dirs,
                                        config->num_include_dirs, &ctx.sem_env);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = c_lower_anon_aggregates(&ctx);

  if (caller_owns_sem) {
    *io_sem_env = ctx.sem_env;
    return rc;
  }
  return cdd_c_keep_err(rc, cdd_cst_scope_env_free(ctx.sem_env));
}

/*
 * @brief Resolves a `struct` or `union` type specifier (following `typedef`
 * aliases and ignoring storage/CV qualifiers) to its `cdd_cst_symbol_t` tag
 * entry in `ctx->sem_env`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] raw_type Type specifier string (e.g. `"struct Pt"` or `"ctx_t"`).
 * @param[out] out_sym Resolved struct/union tag symbol, or NULL if not an
 * aggregate.
 * @param[out] out_is_union Set to 1 if resolved aggregate is a `union`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_lookup_agg_sym)(const struct c_lowering_ctx_t *ctx,
                                    const char *raw_type,
                                    cdd_cst_symbol_t **out_sym,
                                    int *out_is_union) {
  char resolved[160];
  const char *tag = NULL;
  const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
  cdd_cst_symbol_t *sym = NULL;
  int hops = 0;
  size_t rlen;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  *out_is_union = 0;
  if (raw_type[0] == '\0')
    return CDD_C_SUCCESS;
  if (ctx->active_tok_idx > 0) {
    rc = c_low_scope_at_tok(ctx, sc, ctx->active_tok_idx, &sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  CDD_SNPRINTF(resolved, sizeof(resolved), "%s", raw_type);
  for (hops = 0; hops < 8; hops++) {
    static const char *const k_qpfx[] = {"static ",  "extern ",    "const ",
                                         "__const ", "__const__ ", "volatile ",
                                         " "};
    int stripped_q = 1;
    while (stripped_q) {
      size_t qi;
      stripped_q = 0;
      for (qi = 0; qi < sizeof(k_qpfx) / sizeof(k_qpfx[0]); qi++) {
        size_t ql = strlen(k_qpfx[qi]);
        if (strncmp(resolved, k_qpfx[qi], ql) == 0) {
          memmove(resolved, resolved + ql, strlen(resolved + ql) + 1);
          stripped_q = 1;
          break;
        }
      }
    }
    rlen = strlen(resolved);
    for (;;) {
      if (rlen >= 6 && strcmp(resolved + rlen - 6, " const") == 0) {
        rlen -= 6;
      } else if (rlen >= 8 && strcmp(resolved + rlen - 8, " __const") == 0) {
        rlen -= 8;
      } else if (rlen >= 10 &&
                 strcmp(resolved + rlen - 10, " __const__") == 0) {
        rlen -= 10;
      } else {
        break;
      }
      resolved[rlen] = '\0';
    }
    /* Pointer or array declarator is not a direct struct/union value */
    if (strchr(resolved, '*') != NULL || strchr(resolved, '[') != NULL)
      return CDD_C_SUCCESS;
    if (strncmp(resolved, "struct ", 7) == 0 ||
        strncmp(resolved, "union ", 6) == 0)
      break;
    {
      cdd_cst_symbol_t *td = NULL;
      rc = c_low_opt_scope_lookup(sc, resolved, CDD_CST_SYMBOL_TYPEDEF, &td);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!td) {
        const struct c_low_tu_macro_t *mm = NULL;
        size_t rl = strlen(resolved);
        rc = c_low_find_macro(ctx->active_tu_macros, resolved, rl, &mm);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!mm || mm->is_func || mm->body[0] == '\0')
          break;
        CDD_SNPRINTF(resolved, sizeof(resolved), "%s", mm->body);
        continue;
      }
      CDD_SNPRINTF(resolved, sizeof(resolved), "%s", td->type_str);
    }
  }

  if (strncmp(resolved, "struct ", 7) == 0) {
    tag = resolved + 7;
  } else if (strncmp(resolved, "union ", 6) == 0) {
    tag = resolved + 6;
    *out_is_union = 1;
  }
  if (!tag) {
    /* Register well-known external standard struct typedefs when unparsed */
    static const char *const k_ext_td[][5] = {
        {"ZSTD_outBuffer", "ZSTD_outBuffer_s", "dst", "size", "pos"},
        {"ZSTD_inBuffer", "ZSTD_inBuffer_s", "src", "size", "pos"}};
    size_t ei;
    for (ei = 0; ei < sizeof(k_ext_td) / sizeof(k_ext_td[0]); ei++) {
      if (strcmp(resolved, k_ext_td[ei][0]) == 0) {
        cdd_cst_scope_t *saved_sc = ctx->sem_env->current_scope;
        cdd_cst_symbol_t *nsym = NULL;
        size_t fi;
        ctx->sem_env->current_scope = ctx->sem_env->global_scope;
        rc = cdd_cst_scope_add_symbol(ctx->sem_env, k_ext_td[ei][1],
                                      CDD_CST_SYMBOL_STRUCT_TAG, NULL);
        if (rc != CDD_C_SUCCESS) {
          ctx->sem_env->current_scope = saved_sc;
          return rc;
        }
        ctx->sem_env->current_scope = saved_sc;
        nsym = ctx->sem_env->global_scope->symbols;
        for (fi = 2; fi < 5; fi++) {
          rc = cdd_cst_symbol_add_field(nsym, k_ext_td[ei][fi],
                                        fi == 2 ? "void *" : "unsigned long", 0,
                                        0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        *out_sym = nsym;
        return CDD_C_SUCCESS;
      }
    }
    return CDD_C_SUCCESS;
  }

  rc = c_low_opt_scope_lookup(sc, tag,
                              *out_is_union ? CDD_CST_SYMBOL_UNION_TAG
                                            : CDD_CST_SYMBOL_STRUCT_TAG,
                              &sym);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (sym) {
    if (sym->fields == NULL && !(*out_is_union)) {
      /* Populate fields of `#ifdef ... #else ... #endif` conditional struct
         bodies (e.g. `dash/src/output.h` `struct output`) using active TU
         macros */
      const cdd_token_t *stoks = ctx->tree->base_tokens->tokens;
      size_t sn = ctx->tree->base_tokens->size;
      size_t si;
      for (si = 0; si + 3 < sn; si++) {
        int eq_t = 0;
        if (stoks[si].kind != CDD_TOKEN_KEYWORD_STRUCT)
          continue;
        rc = c_low_tok_eq(&stoks[si + 1], tag, &eq_t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_t && stoks[si + 2].kind == CDD_TOKEN_LBRACE) {
          size_t srb = 0;
          size_t sk = si + 3;
          int act_stack[16];
          int taken_stack[16];
          int ppd = 0;
          int cur_act = 1;
          size_t last_id = (size_t)-1;
          rc = c_low_find_matching_rbrace(stoks, si + 2, sn, &srb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          for (; sk < srb; sk++) {
            const cdd_token_t *tk = &stoks[sk];
            int tk_pp = 0;
            rc = c_low_is_pp_tok(tk, &tk_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (tk_pp) {
              int par_act = (ppd == 0) ? 1 : act_stack[(ppd - 1) & 15];
              last_id = (size_t)-1;
              if (tk->kind == CDD_TOKEN_PREPROC_IFDEF ||
                  tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
                const char *ps = (const char *)tk->start;
                size_t pl = tk->length;
                size_t p = 0;
                int cond = 1;
                rc = c_low_skip_hspace(ps, 1, pl, &p);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
                  const struct c_low_tu_macro_t *m = NULL;
                  size_t ns;
                  rc = c_low_skip_hspace(ps, p + 6, pl, &p);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  ns = p;
                  while (C_LOW_IS_ID_CHAR(ps[p]))
                    p++;
                  rc = c_low_find_macro(ctx->active_tu_macros, ps + ns, p - ns,
                                        &m);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  cond = (m == NULL) ? 1 : 0;
                } else if (memcmp(ps + p, "ifdef", 5) == 0) {
                  const struct c_low_tu_macro_t *m = NULL;
                  size_t ns;
                  rc = c_low_skip_hspace(ps, p + 5, pl, &p);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  ns = p;
                  while (C_LOW_IS_ID_CHAR(ps[p]))
                    p++;
                  rc = c_low_find_macro(ctx->active_tu_macros, ps + ns, p - ns,
                                        &m);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  cond = (m != NULL) ? 1 : 0;
                } else {
                  rc = c_low_skip_hspace(ps, p + 2, pl, &p);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (ps[p] == '0')
                    cond = 0;
                }
                act_stack[ppd & 15] = (par_act && cond) ? 1 : 0;
                taken_stack[ppd & 15] = act_stack[ppd & 15];
                ppd++;
              } else if (tk->kind == CDD_TOKEN_PREPROC_ELSE) {
                int par2 = (ppd == 1) ? 1 : act_stack[(ppd - 2) & 15];
                act_stack[(ppd - 1) & 15] =
                    (par2 && !taken_stack[(ppd - 1) & 15]) ? 1 : 0;
                taken_stack[(ppd - 1) & 15] = 1;
              } else if (tk->kind == CDD_TOKEN_PREPROC_ENDIF) {
                ppd--;
              }
              cur_act = (ppd == 0) ? 1 : act_stack[(ppd - 1) & 15];
              continue;
            }
            if (!cur_act)
              continue;
            if (tk->kind == CDD_TOKEN_LBRACKET) {
              rc = c_low_find_matching_delim(stoks, sk, srb, &sk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              continue;
            }
            if (tk->kind == CDD_TOKEN_IDENTIFIER) {
              last_id = sk;
            } else if ((tk->kind == CDD_TOKEN_SEMICOLON ||
                        tk->kind == CDD_TOKEN_COMMA) &&
                       last_id != (size_t)-1) {
              char fnm[128];
              CDD_SNPRINTF(fnm, sizeof(fnm), "%.*s", (int)stoks[last_id].length,
                           (const char *)stoks[last_id].start);
              rc = cdd_cst_symbol_add_field(sym, fnm, "int", 0, 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              last_id = (size_t)-1;
            }
          }
          break;
        }
      }
    }
    *out_sym = sym;
  }
  return CDD_C_SUCCESS;
}
