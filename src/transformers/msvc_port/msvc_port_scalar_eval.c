/**
 * @file msvc_port_scalar_eval.c
 * @brief Scalar/pointer rank classification, 2-hop `#define` macro metadata
 * collection, and macro-aware expression span type inference for MSVC/Watcom
 * `/W4` narrowing and sign-compare passes.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_scalar_eval.c`. */
#define C_LOW_FILE_SALT 0x3B000
#endif

/*
 * @brief Strips leading C qualifiers/storage specifiers from `raw_ty` and
 * resolves `out_info` (`kind`, `rank`, `is_unsigned`, `surface`) across
 * built-in scalar types and `scope` typedef chains.
 */
NO_DISCARD
cdd_c_error_t(msvc_classify_type_str)(const cdd_cst_scope_t *scope,
                                      const char *raw_ty,
                                      struct msvc_scalar_type_t *out_info) {
  static const struct {
    const char *name;
    int kind;
    int rank;
    int is_u;
  } k_scalars[] = {{"long double", 2, 120, 0},
                   {"double", 2, 110, 0},
                   {"float", 2, 100, 0},
                   {"size_t", 1, 60, 1},
                   {"uintptr_t", 1, 60, 1},
                   {"uint64_t", 1, 60, 1},
                   {"u_int64_t", 1, 60, 1},
                   {"uintmax_t", 1, 60, 1},
                   {"unsigned long long", 1, 60, 1},
                   {"unsigned long long int", 1, 60, 1},
                   {"long long unsigned", 1, 60, 1},
                   {"long long unsigned int", 1, 60, 1},
                   {"unsigned __int64", 1, 60, 1},
                   {"ULONGLONG", 1, 60, 1},
                   {"DWORD64", 1, 60, 1},
                   {"ULONG_PTR", 1, 60, 1},
                   {"DWORD_PTR", 1, 60, 1},
                   {"SIZE_T", 1, 60, 1},
                   {"ptrdiff_t", 1, 60, 0},
                   {"ssize_t", 1, 60, 0},
                   {"SSIZE_T", 1, 60, 0},
                   {"intptr_t", 1, 60, 0},
                   {"idx_t", 1, 60, 0},
                   {"int64_t", 1, 60, 0},
                   {"posix_sig_atomic_t", 1, 60, 0},
                   {"intmax_t", 1, 60, 0},
                   {"off64_t", 1, 60, 0},
                   {"regoff_t", 1, 60, 0},
                   {"time_t", 1, 60, 0},
                   {"long long", 1, 60, 0},
                   {"long long int", 1, 60, 0},
                   {"signed long long", 1, 60, 0},
                   {"signed long long int", 1, 60, 0},
                   {"__int64", 1, 60, 0},
                   {"signed __int64", 1, 60, 0},
                   {"LONGLONG", 1, 60, 0},
                   {"LONG_PTR", 1, 60, 0},
                   {"INT_PTR", 1, 60, 0},
                   {"unsigned long", 1, 45, 1},
                   {"unsigned long int", 1, 45, 1},
                   {"long unsigned", 1, 45, 1},
                   {"long unsigned int", 1, 45, 1},
                   {"u_long", 1, 45, 1},
                   {"ULONG", 1, 45, 1},
                   {"DWORD", 1, 45, 1},
                   {"long", 1, 45, 0},
                   {"long int", 1, 45, 0},
                   {"signed long", 1, 45, 0},
                   {"signed long int", 1, 45, 0},
                   {"LONG", 1, 45, 0},
                   {"off_t", 1, 45, 0},
                   {"unsigned int", 1, 40, 1},
                   {"unsigned", 1, 40, 1},
                   {"uint32_t", 1, 40, 1},
                   {"u_int32_t", 1, 40, 1},
                   {"u_int", 1, 40, 1},
                   {"char32_t", 1, 40, 1},
                   {"uid_t", 1, 40, 1},
                   {"gid_t", 1, 40, 1},
                   {"id_t", 1, 40, 1},
                   {"mode_t", 1, 40, 1},
                   {"UINT", 1, 40, 1},
                   {"wctype_t", 1, 40, 1},
                   {"int", 1, 40, 0},
                   {"signed", 1, 40, 0},
                   {"signed int", 1, 40, 0},
                   {"int32_t", 1, 40, 0},
                   {"pid_t", 1, 40, 0},
                   {"socklen_t", 1, 40, 0},
                   {"sig_atomic_t", 1, 40, 0},
                   {"INT", 1, 40, 0},
                   {"BOOL", 1, 40, 0},
                   {"wint_t", 1, 20, 1},
                   {"unsigned short", 1, 20, 1},
                   {"unsigned short int", 1, 20, 1},
                   {"short unsigned", 1, 20, 1},
                   {"short unsigned int", 1, 20, 1},
                   {"uint16_t", 1, 20, 1},
                   {"u_int16_t", 1, 20, 1},
                   {"char16_t", 1, 20, 1},
                   {"wchar_t", 1, 20, 1},
                   {"USHORT", 1, 20, 1},
                   {"WORD", 1, 20, 1},
                   {"short", 1, 20, 0},
                   {"short int", 1, 20, 0},
                   {"signed short", 1, 20, 0},
                   {"signed short int", 1, 20, 0},
                   {"int16_t", 1, 20, 0},
                   {"SHORT", 1, 20, 0},
                   {"unsigned char", 1, 10, 1},
                   {"uint8_t", 1, 10, 1},
                   {"u_int8_t", 1, 10, 1},
                   {"char8_t", 1, 10, 1},
                   {"UCHAR", 1, 10, 1},
                   {"BYTE", 1, 10, 1},
                   {"char", 1, 10, 0},
                   {"signed char", 1, 10, 0},
                   {"int8_t", 1, 10, 0},
                   {"CHAR", 1, 10, 0},
                   {"_Bool", 1, 5, 1},
                   {"bool", 1, 5, 1},
                   {"BOOLEAN", 1, 5, 1}};
  static const char *const k_quals[] = {
      "const",    "volatile",   "restrict", "__restrict", "__restrict__",
      "static",   "extern",     "register", "auto",       "inline",
      "__inline", "__inline__", "_Atomic"};
  char cur_buf[256];
  const char *cur = raw_ty;
  int hops;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_info, 0, sizeof(*out_info));

  for (hops = 0; hops < 8; hops++) {
    size_t pos = 0;
    size_t out_l = 0;
    size_t slen = strlen(cur);
    size_t mi;
    cdd_cst_symbol_t *tsym = NULL;

    cur_buf[0] = '\0';
    rc = c_low_skip_hspace(cur, 0, slen, &pos);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (pos < slen) {
      size_t ws = pos;
      size_t wl;
      int is_q = 0;
      size_t qi;
      if (!C_LOW_IS_ID_START(cur[pos])) {
        while (pos < slen && !C_LOW_IS_ID_START(cur[pos]) && cur[pos] != ' ') {
          pos++;
        }
        rc = msvc_append_word_buf(cur_buf, sizeof(cur_buf), &out_l,
                                  (const uint8_t *)(cur + ws), pos - ws);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        while (pos < slen && C_LOW_IS_ID_CHAR(cur[pos]))
          pos++;
        wl = pos - ws;
        for (qi = 0; qi < sizeof(k_quals) / sizeof(k_quals[0]); qi++) {
          if (strlen(k_quals[qi]) == wl &&
              memcmp(cur + ws, k_quals[qi], wl) == 0) {
            is_q = 1;
            break;
          }
        }
        if (!is_q) {
          rc = msvc_append_word_buf(cur_buf, sizeof(cur_buf), &out_l,
                                    (const uint8_t *)(cur + ws), wl);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      rc = c_low_skip_hspace(cur, pos, slen, &pos);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (hops == 0) {
      CDD_SNPRINTF(out_info->surface, sizeof(out_info->surface), "%.95s",
                   cur_buf);
    }
    if (strcmp(cur_buf, "wint_t") == 0)
      out_info->is_wint = 1;

    if (strchr(cur_buf, '*') != NULL || strchr(cur_buf, '[') != NULL) {
      out_info->kind = 3;
      return CDD_C_SUCCESS;
    }
    if (strncmp(cur_buf, "enum ", 5) == 0) {
      out_info->kind = 1;
      out_info->rank = 40;
      return CDD_C_SUCCESS;
    }
    for (mi = 0; mi < sizeof(k_scalars) / sizeof(k_scalars[0]); mi++) {
      if (strcmp(cur_buf, k_scalars[mi].name) == 0) {
        out_info->kind = k_scalars[mi].kind;
        out_info->rank = k_scalars[mi].rank;
        out_info->is_unsigned = k_scalars[mi].is_u;
        return CDD_C_SUCCESS;
      }
    }

    rc = msvc_lookup_exact_sym(scope, cur_buf, CDD_CST_SYMBOL_TYPEDEF, &tsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tsym != NULL) {
      cur = tsym->type_str;
      continue;
    }
    break;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Strips trailing comments, trailing whitespace, and balanced outer
 * parentheses from `#define` replacement body slice `s[*io_bs .. *io_be)`.
 *
 * @param[in] s Raw `#define` line buffer.
 * @param[in,out] io_bs Inclusive body start offset.
 * @param[in,out] io_be Exclusive body end offset.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_trim_define_body(const char *s,
                                                      size_t *io_bs,
                                                      size_t *io_be) {
  size_t bs = *io_bs;
  size_t be = *io_be;
  size_t ck;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (ck = bs; ck + 1 < be; ck++) {
    if (s[ck] == '/' && (s[ck + 1] == '*' || s[ck + 1] == '/')) {
      be = ck;
      break;
    }
  }
  while (be > bs && isspace((unsigned char)s[be - 1]))
    be--;
  while (be >= bs + 2 && s[bs] == '(' && s[be - 1] == ')') {
    size_t pk;
    int pd = 0;
    int wraps = 1;
    for (pk = bs; pk < be; pk++) {
      if (s[pk] == '(') {
        pd++;
      } else if (s[pk] == ')') {
        pd--;
        if (pd == 0 && pk + 1 < be) {
          wraps = 0;
          break;
        }
      }
    }
    if (!wraps)
      break;
    bs++;
    be--;
    while (bs < be && isspace((unsigned char)s[bs]))
      bs++;
    while (be > bs && isspace((unsigned char)s[be - 1]))
      be--;
  }
  *io_bs = bs;
  *io_be = be;
  return CDD_C_SUCCESS;
}

#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_trim_define_body`. */
#define msvc_trim_define_body(s, io_bs, io_be)                                 \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_trim_define_body((s), (io_bs), (io_be)))
#endif

/**
 * @brief Parses a single `#define` directive slice `s[0..len)` and records
 * zero-constant macros (`#define M 0`), 0-arg variable-alias macros
 * (`#define M() var`), object-like aliases (`#define M ident([i])`), and
 * 2-arg pointer-store macros (`#define M(c, p) (*p++ = (c))`) into `out_info`.
 *
 * @param[in] s Raw `#define` directive bytes.
 * @param[in] len Byte length of `s`.
 * @param[in,out] out_info Destination macro metadata table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_define_line(
    const char *s, size_t len, struct msvc_tu_macro_info_t *out_info) {
  size_t p = 0;
  size_t ns;
  size_t ne;
  char nm[64];
  cdd_c_error_t rc;

  rc = c_low_skip_hspace(s, 0, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p >= len || s[p] != '#')
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, p + 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p + 6 >= len || memcmp(s + p, "define", 6) != 0 ||
      C_LOW_IS_ID_CHAR(s[p + 6])) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_skip_hspace(s, p + 6, len, &ns);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ne = ns;
  while (ne < len && C_LOW_IS_ID_CHAR(s[ne]))
    ne++;
  if (ne == ns || ne - ns >= sizeof(nm))
    return CDD_C_SUCCESS;
  memcpy(nm, s + ns, ne - ns);
  nm[ne - ns] = '\0';

  if (ne >= len || s[ne] != '(') {
    size_t bs = 0;
    size_t be = len;
    rc = c_low_skip_hspace(s, ne, len, &bs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_trim_define_body(s, &bs, &be);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (be - bs == 1 && s[bs] == '0') {
      size_t zi;
      int dup = 0;
      for (zi = 0; zi < out_info->num_zero_macros; zi++) {
        if (strcmp(out_info->zero_macros[zi], nm) == 0) {
          dup = 1;
          break;
        }
      }
      if (!dup) {
        size_t slot = out_info->num_zero_macros;
        CDD_SNPRINTF(out_info->zero_macros[slot],
                     sizeof(out_info->zero_macros[0]), "%s", nm);
        out_info->num_zero_macros += (slot < 32u);
      }
    } else if (be > bs && C_LOW_IS_ID_START(s[bs])) {
      size_t ik = bs + 1;
      size_t tcap = sizeof(out_info->obj_alias_targets[0]) - 1u;
      size_t tlen;
      int valid_oa = 0;
      unsigned char is_sub = 0;
      while (ik < be && C_LOW_IS_ID_CHAR(s[ik]))
        ik++;
      tlen = ik - bs;
      tlen -= (tlen > tcap) * (tlen - tcap);
      if (ik == be) {
        valid_oa = 1;
      } else if (ik + 2 < be && s[ik] == '[' && s[be - 1] == ']') {
        int bd = 0;
        size_t bk;
        valid_oa = 1;
        for (bk = ik; bk < be; bk++) {
          if (s[bk] == '[') {
            bd++;
          } else if (s[bk] == ']') {
            bd--;
            if (bd == 0 && bk + 1 < be) {
              valid_oa = 0;
              break;
            }
          }
        }
        if (bd != 0)
          valid_oa = 0;
        is_sub = 1;
      }
      if (valid_oa) {
        size_t oi;
        int dup = 0;
        for (oi = 0; oi < out_info->num_obj_alias; oi++) {
          if (strcmp(out_info->obj_alias_names[oi], nm) == 0) {
            dup = 1;
            break;
          }
        }
        if (!dup) {
          size_t slot = out_info->num_obj_alias;
          CDD_SNPRINTF(out_info->obj_alias_names[slot],
                       sizeof(out_info->obj_alias_names[0]), "%s", nm);
          memcpy(out_info->obj_alias_targets[slot], s + bs, tlen);
          out_info->obj_alias_targets[slot][tlen] = '\0';
          out_info->obj_alias_sub[slot] = is_sub;
          out_info->num_obj_alias += (slot < 32u);
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  /* Function-like `#define nm(...) ...` */
  {
    size_t rp = ne + 1;
    char pnames[2][64];
    size_t nparams = 0;
    size_t cur = ne + 1;
    size_t bs;
    size_t be = len;
    while (rp < len && s[rp] != ')' && s[rp] != '(' && s[rp] != '\n')
      rp++;
    if (rp >= len || s[rp] != ')')
      return CDD_C_SUCCESS;
    for (;;) {
      size_t ps = 0;
      size_t pe;
      size_t pcap = sizeof(pnames[0]) - 1u;
      size_t plen;
      rc = c_low_skip_hspace(s, cur, rp, &ps);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ps >= rp)
        break;
      if (!C_LOW_IS_ID_START(s[ps]) || nparams >= 2)
        return CDD_C_SUCCESS;
      pe = ps + 1;
      while (pe < rp && C_LOW_IS_ID_CHAR(s[pe]))
        pe++;
      plen = pe - ps;
      plen -= (plen > pcap) * (plen - pcap);
      memcpy(pnames[nparams], s + ps, plen);
      pnames[nparams][plen] = '\0';
      nparams++;
      rc = c_low_skip_hspace(s, pe, rp, &cur);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (cur < rp) {
        if (s[cur] != ',')
          return CDD_C_SUCCESS;
        cur++;
      }
    }

    rc = c_low_skip_hspace(s, rp + 1, len, &bs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_trim_define_body(s, &bs, &be);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (nparams == 0 && be > bs && C_LOW_IS_ID_START(s[bs])) {
      size_t ik = bs + 1;
      while (ik < be && C_LOW_IS_ID_CHAR(s[ik]))
        ik++;
      if (ik == be) {
        size_t ai;
        int dup = 0;
        size_t acap = sizeof(out_info->alias0_targets[0]) - 1u;
        size_t alen = be - bs;
        alen -= (alen > acap) * (alen - acap);
        for (ai = 0; ai < out_info->num_alias0; ai++) {
          if (strcmp(out_info->alias0_names[ai], nm) == 0) {
            dup = 1;
            break;
          }
        }
        if (!dup) {
          size_t slot = out_info->num_alias0;
          CDD_SNPRINTF(out_info->alias0_names[slot],
                       sizeof(out_info->alias0_names[0]), "%s", nm);
          memcpy(out_info->alias0_targets[slot], s + bs, alen);
          out_info->alias0_targets[slot][alen] = '\0';
          out_info->num_alias0 += (slot < 32u);
        }
      }
    } else if (nparams == 2 && be > bs + 3) {
      size_t eq_pos = (size_t)-1;
      size_t bk;
      for (bk = bs; bk < be; bk++) {
        if (s[bk] == ';')
          return CDD_C_SUCCESS;
        if (s[bk] == '=') {
          if ((bk > bs && strchr("=!<>+-*/%&|^", s[bk - 1]) != NULL) ||
              (bk + 1 < be && s[bk + 1] == '=')) {
            return CDD_C_SUCCESS;
          }
          if (eq_pos != (size_t)-1)
            return CDD_C_SUCCESS;
          eq_pos = bk;
        }
      }
      if (eq_pos != (size_t)-1 && eq_pos > bs && eq_pos + 1 < be) {
        int has_star = 0;
        int lhs_p0 = 0;
        int lhs_p1 = 0;
        int rhs_p0 = 0;
        int rhs_p1 = 0;
        for (bk = bs; bk < eq_pos; bk++) {
          int hw0 = 0;
          int hw1 = 0;
          if (s[bk] == '*')
            has_star = 1;
          rc = c_low_has_word_at(s, eq_pos, bk, pnames[0], &hw0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_has_word_at(s, eq_pos, bk, pnames[1], &hw1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (hw0 && has_star)
            lhs_p0 = 1;
          if (hw1 && has_star)
            lhs_p1 = 1;
        }
        for (bk = eq_pos + 1; bk < be; bk++) {
          int hw0 = 0;
          int hw1 = 0;
          rc = c_low_has_word_at(s, be, bk, pnames[0], &hw0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_has_word_at(s, be, bk, pnames[1], &hw1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (hw0)
            rhs_p0 = 1;
          if (hw1)
            rhs_p1 = 1;
        }
        if ((lhs_p1 && !lhs_p0 && rhs_p0 && !rhs_p1) ||
            (lhs_p0 && !lhs_p1 && rhs_p1 && !rhs_p0)) {
          size_t pi_idx;
          int dup = 0;
          for (pi_idx = 0; pi_idx < out_info->num_pstore; pi_idx++) {
            if (strcmp(out_info->pstore_names[pi_idx], nm) == 0) {
              dup = 1;
              break;
            }
          }
          if (!dup) {
            size_t slot = out_info->num_pstore;
            CDD_SNPRINTF(out_info->pstore_names[slot],
                         sizeof(out_info->pstore_names[0]), "%s", nm);
            out_info->pstore_ptr_idx[slot] = lhs_p1 ? 1u : 0u;
            out_info->pstore_val_idx[slot] = lhs_p1 ? 0u : 1u;
            out_info->num_pstore += (slot < 16u);
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a local `#include "..."` header (and up to 2-hop nested local
 * `#include "..."` headers such as `bltin.h` -> `../memalloc.h`) for `#define`
 * macro definitions.
 *
 * @param[in] rel_inc Quoted include path characters (without quotes).
 * @param[in] rel_len Length of `rel_inc` in bytes.
 * @param[in] cur_dir Directory of the including file, or NULL.
 * @param[in] inc_dirs Optional `-I` include search directories, or NULL.
 * @param[in] n_inc Number of entries in `inc_dirs`.
 * @param[in] depth Current include nesting depth (`0` = direct TU include).
 * @param[in,out] out_info Destination macro metadata table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_scan_local_header_macros(
    const char *rel_inc, size_t rel_len, const char *cur_dir,
    const char *const *inc_dirs, size_t n_inc, int depth,
    struct msvc_tu_macro_info_t *out_info) {
  size_t use_cur = (cur_dir != NULL && cur_dir[0] != '\0') ? 1u : 0u;
  size_t di;
  cdd_c_error_t rc;

  for (di = 0; di < use_cur + n_inc; di++) {
    const char *dir = (use_cur && di == 0) ? cur_dir : inc_dirs[di - use_cur];
    if (dir[0] != '\0') {
      struct c_low_strbuf_t pb;
      FILE *fp = NULL;
      char hdr_dir[512];
      const char *last_sep;
      size_t dcap = sizeof(hdr_dir) - 1u;
      size_t dlen;
      memset(&pb, 0, sizeof(pb));
      rc = c_low_sb_append_n(&pb, 2, dir, "/");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&pb));
      }
      rc = c_low_sb_append_len(&pb, rel_inc, rel_len);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&pb));
      }
      last_sep = strrchr(pb.data, '/');
#if defined(_WIN32)
      {
        const char *bs_sep = strrchr(pb.data, '\\');
        if (bs_sep != NULL && bs_sep > last_sep)
          last_sep = bs_sep;
      }
#endif
      dlen = (size_t)(last_sep - pb.data);
      dlen -= (dlen > dcap) * (dlen - dcap);
      memcpy(hdr_dir, pb.data, dlen);
      hdr_dir[dlen] = '\0';
#if defined(_MSC_VER)
      if (fopen_s(&fp, pb.data, "rb") != 0)
        fp = NULL;
#else
      fp = fopen(pb.data, "rb");
#endif
      rc = c_low_sb_free(&pb);
      if (rc != CDD_C_SUCCESS) {
        if (fp != NULL)
          fclose(fp);
        return rc;
      }
      if (fp != NULL) {
        char lbuf[512];
        while (fgets(lbuf, (int)sizeof(lbuf), fp) != NULL) {
          size_t llen = strlen(lbuf);
          rc = msvc_parse_define_line(lbuf, llen, out_info);
          if (rc != CDD_C_SUCCESS) {
            fclose(fp);
            return rc;
          }
          if (depth < 1) {
            size_t hp = 0;
            rc = c_low_skip_hspace(lbuf, 0, llen, &hp);
            if (rc != CDD_C_SUCCESS) {
              fclose(fp);
              return rc;
            }
            if (hp < llen && lbuf[hp] == '#') {
              rc = c_low_skip_hspace(lbuf, hp + 1, llen, &hp);
              if (rc != CDD_C_SUCCESS) {
                fclose(fp);
                return rc;
              }
              if (hp + 7 <= llen && memcmp(lbuf + hp, "include", 7) == 0) {
                const char *nq1 =
                    (const char *)memchr(lbuf + hp + 7, '"', llen - (hp + 7));
                if (nq1 != NULL) {
                  size_t nrem = llen - (size_t)(nq1 - lbuf) - 1u;
                  const char *nq2 = (const char *)memchr(nq1 + 1, '"', nrem);
                  if (nq2 != NULL && nq2 > nq1 + 1) {
                    rc = msvc_scan_local_header_macros(
                        nq1 + 1, (size_t)(nq2 - (nq1 + 1)), hdr_dir, inc_dirs,
                        n_inc, depth + 1, out_info);
                    if (rc != CDD_C_SUCCESS) {
                      fclose(fp);
                      return rc;
                    }
                  }
                }
              }
            }
          }
        }
        fclose(fp);
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Collects `#define` macro metadata across `tree` and up to 2-hop local
 * `#include "..."` headers.
 */
NO_DISCARD cdd_c_error_t msvc_collect_tu_macro_defs(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct msvc_tu_macro_info_t *out_info) {
  size_t i;
  size_t n = tree->base_tokens->size;
  size_t use_cur = (tree->source_dir != NULL) ? 1u : 0u;
  const char *const *inc_dirs = (config != NULL) ? config->include_dirs : NULL;
  size_t n_inc = (inc_dirs != NULL) ? config->num_include_dirs : 0u;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_info, 0, sizeof(*out_info));
  out_info->with_awm = (config != NULL &&
                        (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0)
                           ? 1
                           : 0;

  for (i = 0; i < n; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc =
          msvc_parse_define_line((const char *)tk->start, tk->length, out_info);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE &&
               (use_cur + n_inc) > 0u) {
      const char *raw = (const char *)tk->start;
      const char *q1 = (const char *)memchr(raw, '"', tk->length);
      if (q1 != NULL) {
        size_t rem = tk->length - (size_t)(q1 - raw) - 1u;
        const char *q2 = (const char *)memchr(q1 + 1, '"', rem);
        if (q2 != NULL && q2 > q1 + 1) {
          rc = msvc_scan_local_header_macros(q1 + 1, (size_t)(q2 - (q1 + 1)),
                                             tree->source_dir, inc_dirs, n_inc,
                                             0, out_info);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `field_tok` matches a declared `struct`/`union` member
 * in `cur_sc` or its enclosing scopes (and, when `require_int` is non-zero,
 * classifies as a 32-bit signed `int`), distinguishing genuine `int` members
 * from unresolved field-alias macros (`#define ahcode hs.code`) that fall back
 * to `"int"` in `cdd_cst_eval_token_ptrs_type`.
 *
 * @param[in] cur_sc Active lexical scope.
 * @param[in] field_tok Member identifier token after `.` or `->`.
 * @param[in] require_int 1 if the matched field must classify to signed `int`.
 * @param[out] out_found Set to 1 if a matching `struct`/`union` member exists.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_has_known_member_field(
    const cdd_cst_scope_t *cur_sc, const cdd_token_t *field_tok,
    int require_int, int *out_found) {
  const cdd_cst_scope_t *sc;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  for (sc = cur_sc; sc != NULL; sc = sc->parent) {
    const cdd_cst_symbol_t *sym;
    for (sym = sc->symbols; sym != NULL; sym = sym->next) {
      if (sym->kind == CDD_CST_SYMBOL_STRUCT_TAG ||
          sym->kind == CDD_CST_SYMBOL_UNION_TAG) {
        const cdd_cst_field_info_t *fi;
        for (fi = sym->fields; fi != NULL; fi = fi->next) {
          if (strlen(fi->name) == field_tok->length &&
              memcmp(fi->name, field_tok->start, field_tok->length) == 0) {
            if (!require_int) {
              *out_found = 1;
              return CDD_C_SUCCESS;
            }
            {
              struct msvc_scalar_type_t f_ty;
              rc = msvc_classify_type_str(cur_sc, fi->type_str, &f_ty);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (((int)(f_ty.kind == 1) & (int)(!f_ty.is_unsigned) &
                   (int)(f_ty.rank == 40)) != 0) {
                *out_found = 1;
                return CDD_C_SUCCESS;
              }
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_has_known_member_field`. */
#define msvc_has_known_member_field(cur_sc, field_tok, require_int, out_found) \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_has_known_member_field((cur_sc), (field_tok),             \
                                            (require_int), (out_found)))
#endif

/*
 * @brief Internal macro-aware implementation of `msvc_eval_span_scalar_type`.
 */
NO_DISCARD cdd_c_error_t(msvc_eval_span_scalar_type_ex)(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo, size_t es, size_t ee,
    struct msvc_scalar_type_t *out_info, int *out_is_const_nonneg,
    int *out_is_neg_lit) {
  static const struct {
    const char *fn;
    const char *ret;
  } k_crt_rets[] = {{"strlen", "size_t"},
                    {"strnlen", "size_t"},
                    {"strspn", "size_t"},
                    {"strcspn", "size_t"},
                    {"mbrlen", "size_t"},
                    {"mbrtowc", "size_t"},
                    {"wcrtomb", "size_t"},
                    {"mbstowcs", "size_t"},
                    {"wcstombs", "size_t"},
                    {"fread", "size_t"},
                    {"fwrite", "size_t"},
                    {"strftime", "size_t"},
                    {"strtod", "double"},
                    {"atof", "double"},
                    {"strtof", "float"},
                    {"strtol", "long"},
                    {"atol", "long"},
                    {"ftell", "long"},
                    {"strtoul", "unsigned long"},
                    {"strtoll", "long long"},
                    {"atoll", "long long"},
                    {"strtoull", "unsigned long long"},
                    {"getline", "ssize_t"},
                    {"getdelim", "ssize_t"},
                    {"read", "ssize_t"},
                    {"write", "ssize_t"},
                    {"pread", "ssize_t"},
                    {"pwrite", "ssize_t"},
                    {"recv", "ssize_t"},
                    {"send", "ssize_t"},
                    {"readlink", "ssize_t"},
                    {"UINT64_C", "uint64_t"},
                    {"INT64_C", "int64_t"}};
  size_t us = es;
  size_t ue = ee;
  const cdd_token_t *stack_ptrs[64];
  const cdd_token_t **ptrs = stack_ptrs;
  void *heap_ptrs = NULL;
  size_t n_ptrs = 0;
  size_t k;
  cdd_cst_scope_t *cur_sc = sem_env->global_scope;
  char ety[160];
  int is_tn = 0;
  int is_sz_kw = 0;
  int has_top_rel_or_bool = 0;
  size_t top_bin_idx = 0;
  size_t top_bin_rhs_s = 0;
  char top_bin_ch = '\0';
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_info, 0, sizeof(*out_info));
  *out_is_const_nonneg = 0;
  *out_is_neg_lit = 0;

  rc = msvc_unwrap_outer_parens(toks, &us, &ue);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_next_nz(toks, us, ue, &us);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_prev_nz(toks, ue, &ue);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (us >= ue)
    return CDD_C_SUCCESS;

  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[us], &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = us; k < ue; k++) {
    if (toks[k].length > 0)
      n_ptrs++;
  }
  if (n_ptrs > 64) {
    rc = gnu_malloc(n_ptrs * sizeof(const cdd_token_t *), &heap_ptrs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    ptrs = (const cdd_token_t **)heap_ptrs;
  }
  n_ptrs = 0;
  for (k = us; k < ue; k++) {
    if (toks[k].length > 0)
      ptrs[n_ptrs++] = &toks[k];
  }

  /* Detect non-negative integer/char constants & negative integer sentinels */
  if (n_ptrs == 1 && ptrs[0]->kind == CDD_TOKEN_CHAR) {
    *out_is_const_nonneg = 1;
  } else if (n_ptrs == 1 && ptrs[0]->kind == CDD_TOKEN_NUMBER &&
             memchr(ptrs[0]->start, '.', ptrs[0]->length) == NULL &&
             memchr(ptrs[0]->start, 'e', ptrs[0]->length) == NULL &&
             memchr(ptrs[0]->start, 'E', ptrs[0]->length) == NULL) {
    *out_is_const_nonneg = 1;
  } else if (n_ptrs == 2 && ptrs[0]->kind == CDD_TOKEN_MINUS &&
             ptrs[1]->kind == CDD_TOKEN_NUMBER &&
             memchr(ptrs[1]->start, '.', ptrs[1]->length) == NULL) {
    *out_is_neg_lit = 1;
  }

  if (ptrs[0]->length == 1 && ptrs[0]->start[0] == '!') {
    *out_is_const_nonneg = 2;
    C_CDD_FREE(heap_ptrs);
    return msvc_classify_type_str(cur_sc, "int", out_info);
  }
  if (ptrs[0]->kind == CDD_TOKEN_TILDE) {
    struct msvc_scalar_type_t sub_ty;
    int sub_nn = 0;
    int sub_neg = 0;
    size_t op_s = (size_t)(ptrs[0] - toks) + 1u;
    C_CDD_FREE(heap_ptrs);
    rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env, minfo,
                                       op_s, ue, &sub_ty, &sub_nn, &sub_neg);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sub_ty.kind == 1 && (sub_ty.rank > 40 || sub_ty.is_unsigned)) {
      *out_info = sub_ty;
      return CDD_C_SUCCESS;
    }
    {
      int is_const_mask = 1;
      size_t mk;
      for (mk = op_s; mk < ue; mk++) {
        if (toks[mk].kind == CDD_TOKEN_IDENTIFIER) {
          char mnm[96];
          cdd_cst_symbol_t *mvs = NULL;
          cdd_cst_symbol_t *mfs = NULL;
          int mwk = 0;
          size_t mcap = sizeof(mnm) - 1u;
          size_t mlen = toks[mk].length;
          mlen -= (mlen > mcap) * (mlen - mcap);
          memcpy(mnm, toks[mk].start, mlen);
          mnm[mlen] = '\0';
          rc =
              msvc_lookup_exact_sym(cur_sc, mnm, CDD_CST_SYMBOL_VARIABLE, &mvs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc =
              msvc_lookup_exact_sym(cur_sc, mnm, CDD_CST_SYMBOL_FUNCTION, &mfs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, mk,
                                         &toks[mk], &mwk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (mvs != NULL || mfs != NULL || mwk != 0) {
            is_const_mask = 0;
            break;
          }
        }
      }
      if (is_const_mask)
        *out_is_neg_lit = 1;
    }
    return msvc_classify_type_str(cur_sc, "int", out_info);
  }

  /* Synthetic cast-prefixed token from earlier LLP64 or Section 7.6 pass */
  if (ptrs[0]->length > 3 && ptrs[0]->start[0] == '(') {
    const char *p0 = (const char *)ptrs[0]->start;
    if (strncmp(p0, "(0U - (", 7) == 0) {
      C_CDD_FREE(heap_ptrs);
      return msvc_classify_type_str(cur_sc, "unsigned int", out_info);
    }
    {
      size_t skip_lp = (p0[1] == '(') ? 2 : 1;
      const char *rp_c =
          (const char *)memchr(p0 + skip_lp, ')', ptrs[0]->length - skip_lp);
      if (rp_c != NULL) {
        CDD_SNPRINTF(ety, sizeof(ety), "%.*s", (int)(rp_c - (p0 + skip_lp)),
                     p0 + skip_lp);
        C_CDD_FREE(heap_ptrs);
        return msvc_classify_type_str(cur_sc, ety, out_info);
      }
    }
  }

  /* Check direct call to standard CRT function (`strlen(s)`, `strtod(...)`) */
  if (n_ptrs >= 3 && ptrs[0]->kind == CDD_TOKEN_IDENTIFIER &&
      ptrs[1]->kind == CDD_TOKEN_LPAREN &&
      ptrs[n_ptrs - 1]->kind == CDD_TOKEN_RPAREN && ptrs[0]->length < 96) {
    int pd = 0;
    int single_call = 1;
    size_t ci;
    for (ci = 1; ci < n_ptrs; ci++) {
      pd += C_LOW_TOK_NEST_DELTA(ptrs[ci]->kind);
      if (pd == 0 && ci + 1 < n_ptrs) {
        single_call = 0;
        break;
      }
    }
    if (single_call) {
      cdd_cst_symbol_t *fsym = NULL;
      char fnm[96];
      memcpy(fnm, ptrs[0]->start, ptrs[0]->length);
      fnm[ptrs[0]->length] = '\0';
      rc = msvc_lookup_exact_sym(cur_sc, fnm, CDD_CST_SYMBOL_FUNCTION, &fsym);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(heap_ptrs);
        return rc;
      }
      if (fsym == NULL) {
        size_t ri;
        for (ri = 0; ri < sizeof(k_crt_rets) / sizeof(k_crt_rets[0]); ri++) {
          if (strcmp(fnm, k_crt_rets[ri].fn) == 0) {
            C_CDD_FREE(heap_ptrs);
            return msvc_classify_type_str(cur_sc, k_crt_rets[ri].ret, out_info);
          }
        }
        if (n_ptrs == 3 && minfo != NULL) {
          for (ri = 0; ri < minfo->num_alias0; ri++) {
            if (strcmp(fnm, minfo->alias0_names[ri]) == 0) {
              cdd_cst_symbol_t *asym = NULL;
              rc = msvc_lookup_exact_sym(cur_sc, minfo->alias0_targets[ri],
                                         CDD_CST_SYMBOL_VARIABLE, &asym);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(heap_ptrs);
                return rc;
              }
              if (asym != NULL) {
                C_CDD_FREE(heap_ptrs);
                return msvc_classify_type_str(cur_sc, asym->type_str, out_info);
              }
              break;
            }
          }
        }
      }
    }
  }

  /* Check top-level assignment `E1 = E2` (`mflag = on = 0`) and ternary
     `cond ? arm1 : arm2` before relational/boolean */
  {
    int pd = 0;
    int qd = 0;
    size_t eq_lhs_e = 0;
    size_t q_idx = 0;
    size_t c_idx = 0;
    size_t ti;
    for (ti = us; ti < ue; ti++) {
      const cdd_token_t *tk = &toks[ti];
      int delta;
      if (tk->length == 0)
        continue;
      delta = C_LOW_TOK_NEST_DELTA(tk->kind);
      if (delta > 0) {
        pd++;
      } else if (delta < 0) {
        pd -= (pd > 0);
      } else if (pd == 0) {
        if (qd == 0 && ti > us && tk->kind == CDD_TOKEN_ASSIGN) {
          int is_rel_eq = 0;
          size_t lhs_e = ti;
          if (toks[ti - 1].offset + 1 == tk->offset) {
            const cdd_token_t *pt = &toks[ti - 1];
            size_t p2 = ti - 1u - (ti > 1u);
            if (pt->kind == CDD_TOKEN_LT || pt->kind == CDD_TOKEN_GT) {
              if (ti >= us + 2 && toks[ti - 2].kind == pt->kind) {
                lhs_e = ti - 2;
              } else {
                is_rel_eq = 1;
              }
            } else if (strchr("+-*/%&|^", (char)pt->start[0]) != NULL &&
                       !((pt->kind == CDD_TOKEN_PLUS ||
                          pt->kind == CDD_TOKEN_MINUS) &&
                         toks[p2].kind == pt->kind &&
                         toks[p2].offset + 1 == pt->offset)) {
              lhs_e = ti - 1;
            }
          }
          if (!is_rel_eq) {
            eq_lhs_e = lhs_e;
            break;
          }
        }
        if (tk->length == 1 && tk->start[0] == '?') {
          if (qd == 0)
            q_idx = ti;
          qd++;
        } else if (tk->kind == CDD_TOKEN_COLON && qd > 0) {
          qd--;
          if (qd == 0) {
            c_idx = ti;
            break;
          }
        }
      }
    }
    if (eq_lhs_e > us) {
      int lnn = 0;
      int lneg = 0;
      C_CDD_FREE(heap_ptrs);
      *out_is_const_nonneg = 0;
      *out_is_neg_lit = 0;
      return msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env,
                                           minfo, us, eq_lhs_e, out_info, &lnn,
                                           &lneg);
    }
    if (c_idx > q_idx + 1) {
      struct msvc_scalar_type_t t1;
      struct msvc_scalar_type_t t2;
      int nn1 = 0;
      int neg1 = 0;
      int nn2 = 0;
      int neg2 = 0;
      C_CDD_FREE(heap_ptrs);
      rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env,
                                         minfo, q_idx + 1, c_idx, &t1, &nn1,
                                         &neg1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc =
          msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env,
                                        minfo, c_idx + 1, ue, &t2, &nn2, &neg2);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_is_const_nonneg = (nn1 && nn2) * 2;
      if ((t1.kind == 1 || t1.kind == 2) && (t2.kind == 1 || t2.kind == 2)) {
        if (t1.kind == 2 || t2.kind == 2) {
          *out_info = (t1.rank >= t2.rank) ? t1 : t2;
        } else if (t1.rank < 40 && t2.rank < 40) {
          return msvc_classify_type_str(cur_sc, "int", out_info);
        } else if (t1.rank > t2.rank) {
          *out_info = t1;
        } else if (t2.rank > t1.rank) {
          *out_info = t2;
        } else {
          *out_info = t1.is_unsigned ? t1 : t2;
        }
        return CDD_C_SUCCESS;
      }
      if (t1.kind == 3 || t2.kind == 3) {
        *out_info = (t1.kind == 3) ? t1 : t2;
      }
      return CDD_C_SUCCESS;
    }
  }

  /* Inspect top-level operators for boolean results, binary `-` pointer diff,
     and propagated binary types */
  {
    int pd = 0;
    size_t ti;
    size_t nz_idx = 0;
    for (ti = us; ti < ue; ti++) {
      const cdd_token_t *tk = &toks[ti];
      char ch;
      int delta;
      if (tk->length == 0)
        continue;
      ch = (tk->length == 1) ? (char)tk->start[0] : '\0';
      delta = C_LOW_TOK_NEST_DELTA(tk->kind);
      if (delta > 0) {
        pd++;
      } else if (delta < 0) {
        pd -= (pd > 0);
      } else if (pd == 0) {
        size_t nxi = 0;
        char nx_ch = '\0';
        rc = c_low_next_nz(toks, ti + 1, ue, &nxi);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(heap_ptrs);
          return rc;
        }
        if (nxi < ue && toks[nxi].length == 1 &&
            toks[nxi].leading_trivia == NULL) {
          nx_ch = (char)toks[nxi].start[0];
        }
        if (tk->kind == CDD_TOKEN_EQ || tk->kind == CDD_TOKEN_NEQ ||
            ((ch == '&' || ch == '|') && nx_ch == ch)) {
          has_top_rel_or_bool = 1;
          if (nx_ch == ch)
            ti = nxi;
        } else if (tk->kind == CDD_TOKEN_LT || tk->kind == CDD_TOKEN_GT) {
          if (nx_ch == ch) {
            top_bin_idx = ti;
            top_bin_rhs_s = nxi + 1;
            top_bin_ch = ch;
            ti = nxi;
          } else {
            has_top_rel_or_bool = 1;
            if (nx_ch == '=')
              ti = nxi;
          }
        } else if ((ch == '+' || ch == '-') && nx_ch == ch) {
          ti = nxi;
        } else if (ch != '\0' && strchr("+-*/%&|^", ch) != NULL && nz_idx > 0) {
          enum cdd_token_kind_t pk = ptrs[nz_idx - 1]->kind;
          if (pk == CDD_TOKEN_IDENTIFIER || pk == CDD_TOKEN_NUMBER ||
              pk == CDD_TOKEN_CHAR || pk == CDD_TOKEN_STRING ||
              pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_RBRACKET) {
            int is_pfx_cast = 0;
            if (pk == CDD_TOKEN_RPAREN && strchr("+-*&", ch) != NULL) {
              size_t lp_k = nz_idx - 1;
              int cpd = 1;
              while (lp_k > 0 && cpd > 0) {
                lp_k--;
                cpd += (ptrs[lp_k]->kind == CDD_TOKEN_RPAREN) -
                       (ptrs[lp_k]->kind == CDD_TOKEN_LPAREN);
              }
              if (lp_k + 1 < nz_idx - 1 &&
                  (lp_k == 0 || ptrs[lp_k - 1]->kind != CDD_TOKEN_IDENTIFIER)) {
                char cty[128];
                rc = cdd_cst_eval_token_ptrs_type(
                    sem_env, cur_sc, &ptrs[lp_k + 1], (nz_idx - 1) - (lp_k + 1),
                    CDD_CST_TYPE_MODE_RVALUE, cty, sizeof(cty), &is_pfx_cast);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(heap_ptrs);
                  return rc;
                }
              }
            }
            if (!is_pfx_cast) {
              top_bin_idx = ti;
              top_bin_rhs_s = ti + 1;
              top_bin_ch = ch;
            }
          }
        }
      }
      nz_idx++;
    }
  }

  if (has_top_rel_or_bool) {
    *out_is_const_nonneg = 2;
    C_CDD_FREE(heap_ptrs);
    return msvc_classify_type_str(cur_sc, "int", out_info);
  }

  /* Recursive binary arithmetic evaluation */
  if (top_bin_idx > us && top_bin_rhs_s < ue) {
    struct msvc_scalar_type_t lty;
    struct msvc_scalar_type_t rty;
    int lnn = 0;
    int lneg = 0;
    int rnn = 0;
    int rneg = 0;
    rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env, minfo,
                                       us, top_bin_idx, &lty, &lnn, &lneg);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    if (top_bin_ch == '<' || top_bin_ch == '>') {
      C_CDD_FREE(heap_ptrs);
      if (lty.rank < 40) {
        return msvc_classify_type_str(cur_sc, "int", out_info);
      }
      *out_info = lty;
      return CDD_C_SUCCESS;
    }
    rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env, minfo,
                                       top_bin_rhs_s, ue, &rty, &rnn, &rneg);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    if (lty.kind == 3 && rty.kind == 3 && top_bin_ch == '-') {
      C_CDD_FREE(heap_ptrs);
      return msvc_classify_type_str(cur_sc, "ptrdiff_t", out_info);
    }
    if (lty.kind == 3 && (top_bin_ch == '+' || top_bin_ch == '-')) {
      *out_info = lty;
      C_CDD_FREE(heap_ptrs);
      return CDD_C_SUCCESS;
    }
    if (rty.kind == 3 && top_bin_ch == '+') {
      *out_info = rty;
      C_CDD_FREE(heap_ptrs);
      return CDD_C_SUCCESS;
    }
    if ((lty.kind == 1 && lty.rank >= 60 && rty.kind == 0) ||
        (rty.kind == 1 && rty.rank >= 60 && lty.kind == 0)) {
      *out_info = (lty.kind == 1) ? lty : rty;
      C_CDD_FREE(heap_ptrs);
      return CDD_C_SUCCESS;
    }
    if ((lty.kind == 1 || lty.kind == 2) && (rty.kind == 1 || rty.kind == 2)) {
      C_CDD_FREE(heap_ptrs);
      if (lty.kind == 2 || rty.kind == 2) {
        *out_info = (lty.rank >= rty.rank) ? lty : rty;
        return CDD_C_SUCCESS;
      }
      if (lty.rank < 40 && rty.rank < 40) {
        return msvc_classify_type_str(cur_sc, "int", out_info);
      }
      if (lty.rank > rty.rank) {
        *out_info = lty;
      } else if (rty.rank > lty.rank) {
        *out_info = rty;
      } else {
        *out_info = lty.is_unsigned ? lty : rty;
      }
      return CDD_C_SUCCESS;
    }
  }

  rc = c_low_tok_eq(ptrs[0], "sizeof", &is_sz_kw);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(heap_ptrs);
    return rc;
  }
  if (is_sz_kw) {
    C_CDD_FREE(heap_ptrs);
    return msvc_classify_type_str(cur_sc, "size_t", out_info);
  }

  ety[0] = '\0';
  rc = cdd_cst_eval_token_ptrs_type(sem_env, cur_sc, ptrs, n_ptrs,
                                    CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                    &is_tn);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(heap_ptrs);
    return rc;
  }

  if (ptrs[0]->kind == CDD_TOKEN_STAR && strcmp(ety, "int") == 0) {
    struct msvc_scalar_type_t sub_ty;
    int sub_nn = 0;
    int sub_neg = 0;
    rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env, minfo,
                                       (size_t)(ptrs[0] - toks) + 1u, ue,
                                       &sub_ty, &sub_nn, &sub_neg);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    if (sub_ty.kind != 3)
      ety[0] = '\0';
  } else if (ptrs[0]->kind == CDD_TOKEN_IDENTIFIER && ptrs[0]->length < 96 &&
             n_ptrs > 1 && ptrs[1]->kind == CDD_TOKEN_LPAREN &&
             strcmp(ety, "int") == 0) {
    char fnm[96];
    cdd_cst_symbol_t *fsym = NULL;
    cdd_cst_symbol_t *fvsym = NULL;
    memcpy(fnm, ptrs[0]->start, ptrs[0]->length);
    fnm[ptrs[0]->length] = '\0';
    rc = msvc_lookup_exact_sym(cur_sc, fnm, CDD_CST_SYMBOL_FUNCTION, &fsym);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    rc = msvc_lookup_exact_sym(cur_sc, fnm, CDD_CST_SYMBOL_VARIABLE, &fvsym);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    if (fsym == NULL && fvsym == NULL)
      ety[0] = '\0';
  }

  if (ptrs[0]->kind == CDD_TOKEN_IDENTIFIER && ptrs[0]->length < 96 &&
      (n_ptrs == 1 || ptrs[1]->kind == CDD_TOKEN_DOT ||
       ptrs[1]->kind == CDD_TOKEN_ARROW ||
       ptrs[1]->kind == CDD_TOKEN_LBRACKET)) {
    static const char *const k_long_tys[] = {
        "long", "long int", "unsigned long", "unsigned long int"};
    char vnm[96];
    cdd_cst_symbol_t *vsym = NULL;
    int has_vsym = 0;
    int is_lty = 0;
    size_t li;
    memcpy(vnm, ptrs[0]->start, ptrs[0]->length);
    vnm[ptrs[0]->length] = '\0';
    rc = msvc_lookup_exact_sym(cur_sc, vnm, CDD_CST_SYMBOL_VARIABLE, &vsym);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(heap_ptrs);
      return rc;
    }
    has_vsym = (vsym != NULL);
    if (n_ptrs == 1 && !has_vsym && minfo != NULL) {
      size_t oi;
      for (oi = 0; oi < minfo->num_obj_alias; oi++) {
        if (strcmp(vnm, minfo->obj_alias_names[oi]) == 0) {
          cdd_cst_symbol_t *asym = NULL;
          rc = msvc_lookup_exact_sym(cur_sc, minfo->obj_alias_targets[oi],
                                     CDD_CST_SYMBOL_VARIABLE, &asym);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(heap_ptrs);
            return rc;
          }
          if (asym != NULL) {
            if (!minfo->obj_alias_sub[oi]) {
              CDD_SNPRINTF(ety, sizeof(ety), "%s", asym->type_str);
              has_vsym = 1;
            } else {
              const char *br = strchr(asym->type_str, '[');
              const char *st = strrchr(asym->type_str, '*');
              const char *cut = (br != NULL) ? br : st;
              if (cut != NULL) {
                size_t ecap = sizeof(ety) - 1u;
                size_t el = (size_t)(cut - asym->type_str);
                while (asym->type_str[el - 1] == ' ')
                  el--;
                el -= (el > ecap) * (el - ecap);
                memcpy(ety, asym->type_str, el);
                ety[el] = '\0';
                has_vsym = 1;
              }
            }
          }
          break;
        }
      }
    }
    if (n_ptrs > 1) {
      if (!has_vsym) {
        ety[0] = '\0';
      } else if (strcmp(ety, "int") == 0) {
        size_t pk;
        for (pk = 1; pk + 1 < n_ptrs; pk++) {
          if ((((int)(ptrs[pk]->kind == CDD_TOKEN_DOT) |
                (int)(ptrs[pk]->kind == CDD_TOKEN_ARROW)) &
               (int)(ptrs[pk + 1]->kind == CDD_TOKEN_IDENTIFIER)) != 0) {
            int has_mf = 0;
            rc = msvc_has_known_member_field(cur_sc, ptrs[pk + 1],
                                             (pk + 2 == n_ptrs), &has_mf);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(heap_ptrs);
              return rc;
            }
            if (!has_mf) {
              ety[0] = '\0';
              break;
            }
          }
        }
      }
    } else if (strcmp(ety, "void *") != 0) {
      for (li = 0; li < 4; li++) {
        if (strcmp(ety, k_long_tys[li]) == 0)
          is_lty = 1;
      }
      if (!has_vsym || is_lty) {
        int wk = 0;
        rc = msvc_lookup_var_int_width(toks, fn_ranges, num_fns, us, ptrs[0],
                                       &wk);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(heap_ptrs);
          return rc;
        }
        if (wk == 4) {
          CDD_SNPRINTF(ety, sizeof(ety), "uintptr_t");
        } else if (wk == 5) {
          CDD_SNPRINTF(ety, sizeof(ety), "intptr_t");
        } else if (!has_vsym && wk >= 3) {
          static const char *const k_wk_tys[] = {
              "size_t", "uintptr_t", "intptr_t", "uint64_t", "intptr_t"};
          CDD_SNPRINTF(ety, sizeof(ety), "%s", k_wk_tys[wk - 3]);
        } else if (!has_vsym && wk == 2) {
          CDD_SNPRINTF(ety, sizeof(ety), "unsigned int");
        } else if (!has_vsym && wk == 0) {
          cdd_cst_symbol_t *esym = NULL;
          rc = msvc_lookup_exact_sym(cur_sc, vnm, CDD_CST_SYMBOL_ENUM_CONSTANT,
                                     &esym);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(heap_ptrs);
            return rc;
          }
          if (esym == NULL && strcmp(vnm, "true") != 0 &&
              strcmp(vnm, "false") != 0) {
            ety[0] = '\0';
          }
        }
      }
    }
  }

  C_CDD_FREE(heap_ptrs);
  rc = msvc_classify_type_str(cur_sc, ety, out_info);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (minfo != NULL && minfo->with_awm && out_info->kind == 1 &&
      strcmp(out_info->surface, "sig_atomic_t") == 0) {
    out_info->rank = 60;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Evaluates the scalar/pointer classification of expression span
 * `toks[es..ee)` with standard-library return-type enrichment (`strlen` ->
 * `size_t`, `strtod` -> `double`, `getline` -> `ssize_t`), pointer-subtraction
 * `p1 - p2` -> `ptrdiff_t`, and ISO C integer promotion on narrow `char`/
 * `short` arithmetic (`c1 + c2` -> `int`).
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t(msvc_eval_span_scalar_type)(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, size_t es, size_t ee,
    struct msvc_scalar_type_t *out_info, int *out_is_const_nonneg,
    int *out_is_neg_lit) {
  return (msvc_eval_span_scalar_type_ex)(toks, fn_ranges, num_fns, sem_env,
                                         NULL, es, ee, out_info,
                                         out_is_const_nonneg, out_is_neg_lit);
}
