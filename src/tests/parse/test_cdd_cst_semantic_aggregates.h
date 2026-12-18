/**
 * @file test_cdd_cst_semantic_aggregates.h
 * @brief Guarded header, nested aggregate, lookahead, and macro semantic unit
 * tests.
 */

#ifndef TEST_CDD_CST_SEMANTIC_AGGREGATES_H
#define TEST_CDD_CST_SEMANTIC_AGGREGATES_H

/* clang-format off */
#include "parse/test_cdd_cst_semantic.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies guarded header aggregate typedefs, nested anonymous unions,
 * multi-declarator flexible array fields, inline helper functions, `extern "C"`
 * blocks, and `~` enum expressions in `cdd_cst_semantic.c`.
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_guarded_headers_and_nested_aggregates(void) {
  static const char *const k_guarded_lines[] = {
      "#ifndef GUARDED_H\n",
      "#define GUARDED_H\n",
      "#ifdef __cplusplus\n",
      "extern \"C\" {\n",
      "#endif\n",
      "typedef struct { int a; union { void *p; double number; } u; } jv;\n",
      "typedef struct inst { int op; } inst;\n",
      "typedef struct block { inst *first; inst *last; } block;\n",
      "struct dirtree { char again, name[]; };\n",
      "struct ext_blk { ext_unknown_t *first; ext_unknown_t second; };\n",
      "struct edge_mems { unk_single; *bad_m; mac_m(1); int; };\n",
      "enum TildeEn { TE_BASE = 2, TE_NOT = ~0x40, TE_CH = ~'A', ",
      "TE_REF = ~(TE_BASE) };\n",
      "static const int k_brace_arr[] = { 1, 2 };\n",
      "extern \"C\" { typedef int inner_ec_td_t; }\n",
      "extern \"C\" int ext_c_proto(void);\n",
      "static int helper(void) { return 0; }\n",
      "{ int naked_pp_blk_var = 1; }\n",
      "static x { int a; }\n",
      "extern x { int b; }\n",
      "struct TwoBlk { int m; } { int b; }\n",
      "struct UncOther { int m; } @;\n",
      "struct CapPost { int m; } p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,p10,p11,p12,",
      "p13,p14,p15,p16,p17,p18,p19,p20,p21,p22,p23,p24,p25,p26,p27,p28,p29,",
      "p30,p31,p32;\n",
      "int u0,u1,u2,u3,u4,u5,u6,u7,u8,u9,u10,u11,u12,u13,u14,u15,u16,u17,u18,",
      "u19,u20,u21,u22,u23,u24,u25,u26,u27,u28,u29,u30,u31,u32,u33,u34,u35,",
      "u36,u37,u38,u39,u40,u41,u42,u43,u44,u45,u46,u47,u48,u49,u50,u51,u52,",
      "u53,u54,u55,u56,u57,u58,u59,u60,u61,u62,u63,u64;\n",
      "typedef int stack_ptr;\n",
      "struct UnclosedBeforeEndif { int m; }\n",
      "#ifdef __cplusplus\n",
      "}\n",
      "#endif\n",
      "#endif\n"};
  char hdr_buf[2560];
  size_t pos = 0;
  size_t li;
  static const char *const k_tu_lines[] = {
      "#include \"sem_guarded_repro.h\"\n",
      "int **pp_dbl;\n",
      "extern fn_impl_int(void) { return 0; }\n",
      "int __cdecl fn_cc(void) { return 0; }\n",
      "int ",
      "f2345678901234567890123456789012345678901234567890123456789012345678",
      "90123456789012345678901234567890123456789012345678901234567890(void) ",
      "{ return 0; }\n",
      "extern \"C\" { typedef long top_ec_td_t; }\n",
      "extern non_str { int z; }\n",
      "extern;\nstruct;\n",
      "void for_edges(void) {\n",
      "  for (int x) { }\n",
      "  for (int; ;) { }\n",
      "}\n",
      "void use_jv(jv v, struct dirtree *dt) {\n",
      "  double d = v.u.number;\n",
      "  char *nm = dt->name;\n",
      "  (void)d; (void)nm;\n",
      "}\n"};
  char tu_src[1024];
  size_t tpos = 0;
  const char *inc_dirs[1];
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  cdd_token_list_t *expr_toks = NULL;
  char eval_ty[128];

  for (li = 0; li < sizeof(k_guarded_lines) / sizeof(k_guarded_lines[0]);
       li++) {
    size_t l = strlen(k_guarded_lines[li]);
    memcpy(hdr_buf + pos, k_guarded_lines[li], l);
    pos += l;
  }
  hdr_buf[pos] = '\0';
  for (li = 0; li < sizeof(k_tu_lines) / sizeof(k_tu_lines[0]); li++) {
    size_t l = strlen(k_tu_lines[li]);
    memcpy(tu_src + tpos, k_tu_lines[li], l);
    tpos += l;
  }
  tu_src[tpos] = '\0';

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("sem_guarded_repro.h", hdr_buf));
  inc_dirs[0] = ".";

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(tu_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &env));

  /* Verify `jv`, `stack_ptr`, `block`, `helper`, `top_ec_td_t`, `inner_ec_td_t`
   */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "jv", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "stack_ptr", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("int", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "block", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("struct block", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "helper", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("int", sym->type_str);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "ext_c_proto",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "inner_ec_td_t",
                                        CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "top_ec_td_t",
                                        CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "TE_NOT",
                                        CDD_CST_SYMBOL_ENUM_CONSTANT, &sym));
  ASSERT_EQ((long)(~0x40), sym->enum_value);

  /* Verify `dirtree` has both `again` ("char") and `name` ("char *") */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "dirtree",
                                        CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT(sym->fields != NULL && sym->fields->next != NULL);
  ASSERT_STR_EQ("again", sym->fields->name);
  ASSERT_STR_EQ("char", sym->fields->type_str);
  ASSERT_STR_EQ("name", sym->fields->next->name);
  ASSERT_STR_EQ("char *", sym->fields->next->type_str);

  /* Verify `ext_blk` unknown-typedef fields */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "ext_blk",
                                        CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT(sym->fields != NULL && sym->fields->next != NULL);
  ASSERT_STR_EQ("ext_unknown_t *", sym->fields->type_str);
  ASSERT_STR_EQ("ext_unknown_t", sym->fields->next->type_str);

  /* Verify nested `.a` and `.u.number` on `jv` via type evaluator */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_add_symbol(
                               env, "g_jv_val", CDD_CST_SYMBOL_VARIABLE, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_symbol_set_type(env->current_scope->symbols, "jv"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_lexer_tokenize(az_span_create_from_str("g_jv_val.a"), &expr_toks));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_tokens_type(env, env->global_scope, expr_toks->tokens,
                                     expr_toks->size, 0, eval_ty,
                                     sizeof(eval_ty), NULL));
  ASSERT_STR_EQ("int", eval_ty);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_lexer_free_token_list(expr_toks));

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_lexer_tokenize(az_span_create_from_str("g_jv_val.u.number"),
                               &expr_toks));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_tokens_type(env, env->global_scope, expr_toks->tokens,
                                     expr_toks->size, 0, eval_ty,
                                     sizeof(eval_ty), NULL));
  ASSERT_STR_EQ("double", eval_ty);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_lexer_free_token_list(expr_toks));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));

  /* Synthetic tree & unclosed-#ifdef edge branches */
  {
    cdd_cst_tree_t *syn_t = NULL;
    cdd_cst_node_t *id_n = NULL;
    cdd_cst_node_t *sub_n = NULL;
    cdd_cst_node_t *decl_n = NULL;
    cdd_cst_node_t *ts_n = NULL;
    cdd_cst_node_t *ec_fn = NULL;
    cdd_token_t *tk_ext = NULL;
    cdd_token_t *tk_str = NULL;
    cdd_cst_scope_env_t *u_env = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#ifdef U\nstruct SIf {\n#ifdef F\nint c;;\n"
                                "#endif\n};\nstruct Unc { int m; }"),
                            &syn_t));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_IDENTIFIER, &id_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(id_n, sub_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_DECLARATION, &decl_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(syn_t, CDD_TOKEN_KEYWORD_EXTERN, "extern",
                                   &tk_ext));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(syn_t, CDD_TOKEN_STRING, "\"C\"", &tk_str));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(decl_n, tk_ext));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(decl_n, id_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_TYPE_SPECIFIER, &ts_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &ec_fn));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ec_fn, tk_ext));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(ec_fn, tk_str));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_t->root, decl_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_t->root, ts_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_t->root, ec_fn));
    {
      cdd_token_list_t *saved_bt = syn_t->base_tokens;
      syn_t->base_tokens = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(syn_t, &u_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(u_env));
      u_env = NULL;
      syn_t->base_tokens = saved_bt;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(syn_t, NULL, 0, &u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(syn_t));

    /* Zero-length non-semicolon tokens before `;` and after `struct { }` inside
       #ifdef */
    syn_t = NULL;
    u_env = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#include \"no_inc_dirs.h\"\n"
                                "#ifdef Z\nstruct ZAg { int m; } zpost;\n"
                                "only_one;\n#endif\n"),
                            &syn_t));
    {
      size_t bi;
      for (bi = 0; bi < syn_t->base_tokens->size; bi++) {
        cdd_token_t *bt = &syn_t->base_tokens->tokens[bi];
        if ((bt->length == 5 && memcmp(bt->start, "zpost", 5) == 0) ||
            (bt->kind == CDD_TOKEN_SEMICOLON &&
             bi + 2 >= syn_t->base_tokens->size)) {
          bt->length = 0;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(syn_t, NULL, 0, &u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(u_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(syn_t));
  }

  /* Zero-length wiped token child directly inside CDD_CST_PREPROC_CONDITIONAL
   */
  {
    cdd_cst_tree_t *pt = NULL;
    cdd_cst_scope_env_t *p_env = NULL;
    cdd_cst_node_t *cond = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#ifdef FOO\nint x;\n#endif\n"),
                                           &pt));
    ASSERT(pt->root->num_children > 0 &&
           pt->root->children[0].kind == CDD_CST_CHILD_NODE);
    cond = pt->root->children[0].val.node;
    ASSERT(cond->kind == CDD_CST_PREPROC_CONDITIONAL && cond->num_children > 0);
    ASSERT(cond->children[0].kind == CDD_CST_CHILD_TOKEN);
    cond->children[0].val.token->length = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(pt, NULL, 0, &p_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(p_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(pt));
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 600; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
    for (sf = 1; sf <= 400; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_alloc_fail = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 1, &s_env);
      g_cdd_alloc_fail = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  remove("sem_guarded_repro.h");
  PASS();
}

/**
 * @brief Verifies multi-token declaration-specifier lookahead, wrapper and
 * attribute macro unwrapping (`ALWAYS_INLINE`, `FAST_FUNC`, `ALIGNED(16)`,
 * `LZMA_API(type)`, `NCURSES_EXPORT(char *)`), post-pointer CVR qualifiers,
 * standard C/POSIX typedefs, and wide pointer built-in return types.
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_spec_lookahead_and_builtins(void) {
  static const char *const k_s1 =
      "typedef int my_known_td_t;\n"
      "_Pragma(\"pack(1)\") _Alignas(16) __aligned(16) time_t g_tm;\n"
      "static ALWAYS_INLINE char *prefix(const char *s, const char *p) {\n"
      "  return (char *)s;\n"
      "}\n"
      "const char * FAST_FUNC bb_basename(const char *name) { return name; }\n"
      "char * const __attribute__((pure)) fn_post_cvr(void) { return 0; }\n";
  static const char *const k_s2 =
      "ALIGNED(16) char *fn_aligned_attr(void) { return 0; }\n"
      "LZMA_API(int) lzma_code(void) { return 0; }\n"
      "NCURSES_EXPORT(char *) tigetstr(const char *s) { return (char *)s; }\n"
      "CUSTOM_LEADING_MACRO const my_known_td_t *fn_custom_td(void) {\n"
      "  return 0;\n"
      "}\n";
  static const char *const k_s3 =
      "CUSTOM_LEADING_MACRO struct TagL *fn_custom_st(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO union UniL *fn_custom_un(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO unsigned long *fn_custom_ul(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO int *fn_custom_int(void) { return 0; }\n"
      "CUSTOM_LEADING_MACRO __int128 *fn_custom_i128(void) { return 0; }\n"
      "UNKNOWN_ONLY_MACRO *fn_unk_only(void) { return 0; }\n"
      "UNKNOWN_FN_MACRO(foo + bar) fn_bad_wrap(void) { return 0; }\n";
  static const char *const k_s4 =
      "CUSTOM_LEADING_MACRO "
      "LLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLL"
      "LLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLL "
      "*fn_over120(void) { return 0; }\n"
      "UNCLOSED_WRAP(int unclosed_x;\n";
  char k_src[2048];
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  char eval_ty[128];
  int is_ty = 0;

  CDD_SNPRINTF(k_src, sizeof(k_src), "%s%s%s%s", k_s1, k_s2, k_s3, k_s4);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(tree, &env));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "prefix", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "bb_basename",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("const char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_post_cvr",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *const", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_aligned_attr",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "lzma_code",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("int", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "tigetstr", CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_custom_td",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("const my_known_td_t *", sym->type_str);

  /* Verify `wcschr(...)` evaluates to `wchar_t *` in `cdd_cst_type_eval` */
  {
    cdd_cst_tree_t *et = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("wcschr(ws, 0)"), &et));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_eval_tokens_type(
                  env, env->global_scope, et->base_tokens->tokens,
                  et->base_tokens->size, CDD_CST_TYPE_MODE_RVALUE, eval_ty,
                  sizeof(eval_ty), &is_ty));
    ASSERT_STR_EQ("wchar_t *", eval_ty);
    ASSERT_EQ(0, is_ty);
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 20; fk++) {
        cdd_c_error_t trc;
        g_cdd_te_fail_step = fk;
        trc = cdd_cst_eval_tokens_type(
            env, env->global_scope, et->base_tokens->tokens,
            et->base_tokens->size, CDD_CST_TYPE_MODE_RVALUE, eval_ty,
            sizeof(eval_ty), &is_ty);
        g_cdd_te_fail_step = 0;
        if (trc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(et));
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 350; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info(tree, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Verifies `-I` header qualifier/attribute `#define` indexing (`3.3`)
 * and multi-hop (`>= 2` depth) transitive `#include` discovery with cycle
 * protection and including-header-directory priority (`3.4`).
 *
 * @return Greatest test result.
 */
TEST test_cdd_cst_semantic_header_qual_macros_and_multihop(void) {
  char hdr_q[2048];
  size_t qpos = 0;
  int qi;
  const char *inc_dirs[2];
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *env = NULL;
  cdd_cst_symbol_t *sym = NULL;
  static const char *const k_tu_parts[] = {
      "#include \"sed_hop.h\"\n"
      "#include \"server_hop.h\"\n"
      "#include \"qual_defs.h\"\n"
      "#include \"cyc_a.h\"\n"
      "#ifdef LOCAL_QUAL_G\n"
      "#define my_local_cond_q __inline\n"
      "#endif\n"
      "const char * my_attr_qual bb_custom_base(const char *name) {\n"
      "  return name;\n"
      "}\n",
      "char * my_empty_qual fn_empty_q(void) { return 0; }\n"
      "idx_t * my_chained_qual fn_idx_ptr(void) { return 0; }\n"
      "void (* my_local_cond_q g_fp_qual)(int);\n"
      "int (**g_fp_dbl)(int);\n"
      "char * my_empty_qual * g_pp_emp;\n"
      "char * my_stmt_blk * g_pp_not_qm;\n"
      "char * my_attr_qual g_p_qm;\n"
      "int * volatile g_p_vol;\n"
      "int my_empty_qual;\n"
      "int (*)(int);\n"
      "void f_for_fp(void) { for (int (**; 0; ) {} for (int (*f; 0; ) {} "
      "for (int (*; 0; ) {} }\n"
      "struct OuterTagA { struct __cdd_anon_tag_77 { int m; }; int b; };\n"};
  char k_tu_src[1024];
  CDD_SNPRINTF(k_tu_src, sizeof(k_tu_src), "%s%s", k_tu_parts[0],
               k_tu_parts[1]);

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_sem_mh/dir1/sub"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_sem_mh/dir2"));

  /* Build >18 qualifier macros in `qual_defs.h` to exercise table growth,
     duplicate re-indexing, empty object-like `#define`, chained `#define`,
     function-like `#define`, and non-qualifier `#define`. */
  qpos += (size_t)CDD_SNPRINTF(
      hdr_q + qpos, sizeof(hdr_q) - qpos,
      "#define\n"
      "#\tdefine\t123\n"
      "#define "
      "llllllllllllllllllllllllllllllllllllllllllllllllll"
      "lllllllllllllllllllllllllllllllllllllllllllllll const\n"
      "#define GUARD_ONE_H\n"
      "#define GUARD_TWO_H_\n"
      "#define GUARD_THREE_INCLUDED\n"
      "#define Q\n"
      "#define my_empty_qual\n"
      "#define my_empty_qual\n"
      "#define my_dup_e2c\n"
      "#define my_dup_e2c const\n"
      "#define my_dup_c2c const\n"
      "#define my_dup_c2c volatile\n"
      "#define my_stmt_blk { int z = 0; }\n"
      "#define my_stmt_blk { int z = 1; }\n"
      "#define my_stmt_semi ;\n"
      "#define my_bad_q_blk const { }\n");
  qpos += (size_t)CDD_SNPRINTF(
      hdr_q + qpos, sizeof(hdr_q) - qpos,
      "#define my_chained_emp my_empty_qual\n"
      "#define my_bs_lf \\\n  __inline /* a * b */ // trail\n"
      "#define my_bs_cr \\\r\n  const\r\n"
      "#define my_bs_sp const \\ x\n"
      "#define my_sl_q const / 2\n"
      "#define my_attr_sp __attribute__ \t ((pure))\n"
      "#define my_attr_id __attribute__ const\n"
      "#define my_attr_nop __attribute__\n");
  qpos +=
      (size_t)CDD_SNPRINTF(hdr_q + qpos, sizeof(hdr_q) - qpos,
                           "#define my_attr_unc __attribute__((pure)\n"
                           "#define my_attr_qual __attribute__((regparm(3)))\n"
                           "#define my_chained_qual my_attr_qual\n"
                           "#define my_non_qual 42\n"
                           "#define my_fn_like(x) __attribute__((aligned(x)))\n"
                           "#ifdef HDR_COND_Q\n"
                           "#define my_hdr_cond_q __restrict\n"
                           "#endif\n"
                           "#define my_eof_unterm const /* unterm");
  for (qi = 0; qi < 20; qi++) {
    qpos += (size_t)CDD_SNPRINTF(hdr_q + qpos, sizeof(hdr_q) - qpos,
                                 "#define my_q_extra_%d __inline\n", qi);
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_sem_mh/dir1/qual_defs.h", hdr_q));

  /* Multi-hop chain 1 (`sed.h -> sub/idx.h`, plus shadow test where `sub/idx.h`
     includes `"leaf_idx.h"` residing in `dir1/sub/` rather than `dir2/`). */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir1/sed_hop.h",
                                         "#include \"sub/idx_hop.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir1/sub/idx_hop.h",
                                         "#include \"leaf_idx.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir1/sub/leaf_idx.h",
                                         "typedef long idx_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir2/leaf_idx.h",
                                         "typedef char idx_t;\n"));

  /* Multi-hop chain 2 (`server_hop.h -> sds_hop.h -> robj_hop.h` with struct
     pointer fields `robj::ptr`, `listNode::value`, `Dl_info::dli_saddr`). */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir2/server_hop.h",
                                         "#include \"sds_hop.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_sem_mh/dir2/sds_hop.h",
                                         "#include \"robj_hop.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_sem_mh/dir2/robj_hop.h",
                          "struct robj { void *ptr; };\n"
                          "struct listNode { void *value; };\n"
                          "struct Dl_info { void *dli_saddr; };\n"));

  /* Mutual `#include` cycle (`cyc_a.h <-> cyc_b.h`) */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_sem_mh/dir1/cyc_a.h",
                          "#include \"cyc_b.h\"\ntypedef int cyc_a_t;\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_sem_mh/dir1/cyc_b.h",
                    "#include \"../dir1/cyc_a.h\"\ntypedef int cyc_b_t;\n"));

  inc_dirs[0] = "test_sem_mh/dir1";
  inc_dirs[1] = "test_sem_mh/dir2";

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &env));

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "bb_custom_base",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("const char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_empty_q",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("char *", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_scope_lookup_symbol(env, "fn_idx_ptr",
                                        CDD_CST_SYMBOL_FUNCTION, &sym));
  ASSERT_STR_EQ("idx_t *", sym->type_str);

  /* `dir1/sub/leaf_idx.h` (`long`) must win over `dir2/leaf_idx.h` (`char`) */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "idx_t", CDD_CST_SYMBOL_TYPEDEF, &sym));
  ASSERT_STR_EQ("long", sym->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "robj", CDD_CST_SYMBOL_STRUCT_TAG, &sym));
  ASSERT(sym->fields != NULL);
  ASSERT_STR_EQ("void *", sym->fields->type_str);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_lookup_symbol(
                               env, "cyc_b_t", CDD_CST_SYMBOL_TYPEDEF, &sym));

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 650; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_sem_fail_step = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &s_env);
      g_cdd_sem_fail_step = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
    for (sf = 1; sf <= 450; sf++) {
      cdd_cst_scope_env_t *s_env = NULL;
      cdd_c_error_t s_rc;
      g_cdd_alloc_fail = sf;
      s_rc = cdd_cst_build_semantic_info_ex(tree, inc_dirs, 2, &s_env);
      g_cdd_alloc_fail = 0;
      if (s_rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(s_env));
        break;
      }
    }
  }
#endif

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  /* EOF boundary `#define` tokens (`#define   ` and `#define x const \`) */
  {
    cdd_cst_tree_t *et1 = NULL;
    cdd_cst_scope_env_t *ee1 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("#define   "), &et1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(et1, &ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(et1));
    et1 = NULL;
    ee1 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("#define my_bs_eof const \\"), &et1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(et1, &ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(ee1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(et1));
  }

  remove("test_sem_mh/dir1/qual_defs.h");
  remove("test_sem_mh/dir1/sed_hop.h");
  remove("test_sem_mh/dir1/sub/idx_hop.h");
  remove("test_sem_mh/dir1/sub/leaf_idx.h");
  remove("test_sem_mh/dir1/cyc_a.h");
  remove("test_sem_mh/dir1/cyc_b.h");
  remove("test_sem_mh/dir2/leaf_idx.h");
  remove("test_sem_mh/dir2/server_hop.h");
  remove("test_sem_mh/dir2/sds_hop.h");
  remove("test_sem_mh/dir2/robj_hop.h");
#ifdef _WIN32
  _rmdir("test_sem_mh/dir1/sub");
  _rmdir("test_sem_mh/dir1");
  _rmdir("test_sem_mh/dir2");
  _rmdir("test_sem_mh");
#else
  rmdir("test_sem_mh/dir1/sub");
  rmdir("test_sem_mh/dir1");
  rmdir("test_sem_mh/dir2");
  rmdir("test_sem_mh");
#endif
  PASS();
}

/**
 * @brief Executes the cdd_cst_semantic_suite test suite.
 */
SUITE(cdd_cst_semantic_suite) {
  RUN_TEST(test_cdd_cst_semantic_extract_null);
  RUN_TEST(test_cdd_cst_semantic_scope_basic);
  RUN_TEST(test_cdd_cst_semantic_basic);
  RUN_TEST(test_cdd_cst_semantic_tree);
  RUN_TEST(test_cdd_cst_semantic_errors);
  RUN_TEST(test_cdd_cst_semantic_c_declarations_and_headers);
  RUN_TEST(test_cdd_cst_semantic_remaining_edge_branches);
  RUN_TEST(test_cdd_cst_semantic_guarded_headers_and_nested_aggregates);
  RUN_TEST(test_cdd_cst_semantic_spec_lookahead_and_builtins);
  RUN_TEST(test_cdd_cst_semantic_header_qual_macros_and_multihop);
#ifdef CDD_BUILD_TESTS
  RUN_TEST(test_cdd_cst_semantic_oom);
#endif
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_CST_SEMANTIC_AGGREGATES_H */
