/**
 * @file test_codegen_struct_reflect_edges_p2.h
 * @brief Unit tests for reflection edge cases, JSON Schema, form/CLI, and JSON
 * Patch (part 2).
 *
 * @author Samuel Marks
 */

#ifndef TEST_CODEGEN_STRUCT_REFLECT_EDGES_P2_H
#define TEST_CODEGEN_STRUCT_REFLECT_EDGES_P2_H

/* clang-format off */
#include "emit/test_codegen_struct_reflect_edges.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Tests exhaustive reflection edge cases, OOM paths, and error branches
 * (part 2).
 *
 * @return Greatest test result.
 */
TEST test_reflection_edge_cases_and_oom_p2(void) {
  struct cdd_field_info *child_fields = g_reflect_edges_st.child_fields;
  struct cdd_type_info *child_ti_p = &g_reflect_edges_st.child_ti;
  struct cdd_field_info *parent_fields = g_reflect_edges_st.parent_fields;
  struct cdd_type_info *parent_ti_p = &g_reflect_edges_st.parent_ti;
  struct AdvParent *p1_p = &g_reflect_edges_st.p1;
  struct AdvParent *p_def = NULL;
  struct AdvParent *p_copy = NULL;
  char *json_out = NULL;
  int is_eq = 0;
  const struct cdd_field_info *res_f = NULL;
  const void *res_parent = NULL;
  const void *res_ptr = NULL;
  struct AdvParent *p_cmp = NULL;
  void *oom_tmp = NULL;
  char *oom_j = NULL;
  int oom_step;
  struct AdvParent *p_flat = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, ensure_reflect_edges_fixture_init());
  p_def = g_reflect_edges_st.p_def;
  p_copy = g_reflect_edges_st.p_copy;
  {
    {
      /* Unregistered ref_name error branches across deepcopy, eq, to_json,
       * from_json, merge_patch, apply_merge_patch */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 1));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(
                                   p_def, (void **)&p_cmp, parent_ti_p));
      parent_fields[11].ref_name = "UnregChild";
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_struct_deepcopy(p_def, &oom_tmp, parent_ti_p));
      p_cmp->inline_child.id = 9999;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_struct_eq(p_def, p_cmp, parent_ti_p, &is_eq));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_to_json(p_def, parent_ti_p, &oom_j));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_from_json("{\"inline_child\":{\"id\":1}}",
                                      parent_ti_p, &oom_tmp));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_merge_patch(p_def, p_cmp, parent_ti_p, &oom_j));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                              "{\"inline_child\":{\"id\":1}}"));
      parent_fields[11].flatten = 1;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_from_json("{\"id\":1}", parent_ti_p, &oom_tmp));
      parent_fields[11].flatten = 0;
      parent_fields[11].ref_name = "AdvChild";
      p_cmp->inline_child.id = p_def->inline_child.id;

      parent_fields[18].ref_name = "UnregChild";
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_struct_deepcopy(p_def, &oom_tmp, parent_ti_p));
      p_cmp->val_obj_arr[0].id = 9999;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_struct_eq(p_def, p_cmp, parent_ti_p, &is_eq));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_to_json(p_def, parent_ti_p, &oom_j));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_from_json("{\"val_obj_arr\":[{\"id\":1}]}",
                                      parent_ti_p, &oom_tmp));
      parent_fields[18].ref_name = "AdvChild";
      p_cmp->val_obj_arr[0].id = p_def->val_obj_arr[0].id;

      parent_fields[9].ref_name = "UnregEnum";
      ASSERT_EQ(
          CDD_C_ERROR_NOT_FOUND,
          cdd_reflect_from_json("{\"eval\":\"alpha\"}", parent_ti_p, &oom_tmp));
      parent_fields[9].ref_name = "AdvEnum";

      parent_fields[16].ref_name = "UnregEnum";
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_from_json("{\"enum_arr\":[\"alpha\"]}", parent_ti_p,
                                      &oom_tmp));
      parent_fields[16].ref_name = "AdvEnum";

      /* Nested child error during serialize_field_to_json /
       * build_merge_patch_obj / apply_merge_patch_obj */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 0));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 1));
      child_fields[2].kind = CDD_FIELD_KIND_OBJECT;
      child_fields[2].ref_name = "UnregNested";
      child_fields[2].is_pointer = 0;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_to_json(p_def, parent_ti_p, &oom_j));
      parent_fields[11].skip = 1;
      parent_fields[12].skip = 1;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_to_json(p_def, parent_ti_p, &oom_j));
      parent_fields[11].skip = 0;
      parent_fields[12].skip = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 0));
      p_cmp->inline_child.id = 8888;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_merge_patch(p_def, p_cmp, parent_ti_p, &oom_j));
      p_cmp->inline_child.id = p_def->inline_child.id;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_apply_merge_patch(
                    p_def, parent_ti_p, "{\"inline_child\":{\"label\":{}}}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(
                    p_def, parent_ti_p, "{\"inline_child\":{\"id\":\"bad\"}}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{\"inline_child\":{\"id\":\"bad\"}}",
                                      parent_ti_p, &oom_tmp));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{\"ptr_child\":{\"id\":\"bad\"}}",
                                      parent_ti_p, &oom_tmp));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{\"val_obj_arr\":[{\"id\":\"bad\"}]}",
                                      parent_ti_p, &oom_tmp));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{\"ptr_obj_arr\":[{\"id\":\"bad\"}]}",
                                      parent_ti_p, &oom_tmp));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{\"u8\":999}", parent_ti_p, &oom_tmp));
      parent_fields[13].c_type = "uint8_t *";
      parent_fields[13].elem_size = sizeof(uint8_t);
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_json("{\"int_arr\":[999]}", parent_ti_p, &oom_tmp));
      parent_fields[13].c_type = "int *";
      parent_fields[13].elem_size = sizeof(int);
      child_fields[2].kind = CDD_FIELD_KIND_STRING;
      child_fields[2].ref_name = NULL;
      child_fields[2].is_pointer = 1;

      /* Deserialization overwriting existing string/null in fixed/dynamic
       * arrays and flatten pointer object */
      parent_fields[12].flatten = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_from_json("{\"id\":42,\"str_arr\":[\"a\",null],"
                                      "\"ptr_obj_arr\":[{\"id\":3},null]}",
                                      parent_ti_p, (void **)&p_flat));
      ASSERT(p_flat != NULL && p_flat->ptr_child != NULL);
      ASSERT_EQ(42, p_flat->ptr_child->id);
      /* Apply merge patch onto p_flat where str_arr[0] and ptr_obj_arr[0]
       * are already non-NULL */
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(
                                   p_flat, parent_ti_p,
                                   "{\"id\":43,\"str_arr\":[null,\"b\"],"
                                   "\"ptr_obj_arr\":[null,{\"id\":4}]}"));
      parent_fields[12].flatten = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_flat, parent_ti_p));
      C_CDD_FREE(p_flat);

      /* Exhaustive OOM step loop for deepcopy, from_json, apply_merge_patch
       */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 1));
      g_cdd_last_alloc_err =
          c_cdd_strdup("vo_lbl", &p_def->val_obj_arr[0].label);
      p_def->opt_int = (int *)C_CDD_MALLOC(sizeof(int));
      *p_def->opt_int = 55;
      for (oom_step = 1; oom_step <= 25; ++oom_step) {
        void *d_out = NULL;
        g_cdd_alloc_fail = oom_step;
        if (cdd_reflect_struct_deepcopy(p_def, &d_out, parent_ti_p) ==
            CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_reflect_struct_cleanup(d_out, parent_ti_p);
          C_CDD_FREE(d_out);
          break;
        }
      }
      for (oom_step = 1; oom_step <= 25; ++oom_step) {
        void *j_out = NULL;
        g_cdd_alloc_fail = oom_step;
        if (cdd_reflect_from_json("{\"opt_int\":1,\"ptr_child\":{\"id\":1},"
                                  "\"int_arr\":[1],\"str_arr\":[\"s\"],"
                                  "\"ptr_obj_arr\":[{\"id\":2}]}",
                                  parent_ti_p, &j_out) == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_reflect_struct_cleanup(j_out, parent_ti_p);
          C_CDD_FREE(j_out);
          break;
        }
      }
      parent_fields[12].flatten = 1;
      for (oom_step = 1; oom_step <= 10; ++oom_step) {
        void *j_out = NULL;
        g_cdd_alloc_fail = oom_step;
        if (cdd_reflect_from_json("{\"id\":1}", parent_ti_p, &j_out) ==
            CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_reflect_struct_cleanup(j_out, parent_ti_p);
          C_CDD_FREE(j_out);
          break;
        }
      }
      parent_fields[12].flatten = 0;
      if (p_cmp->ptr_child) {
        g_cdd_last_alloc_err =
            cdd_reflect_struct_cleanup(p_cmp->ptr_child, child_ti_p);
        C_CDD_FREE(p_cmp->ptr_child);
        p_cmp->ptr_child = NULL;
      }
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                cdd_reflect_apply_merge_patch(p_cmp, parent_ti_p,
                                              "{\"ptr_child\":{\"id\":7}}"));
      g_cdd_alloc_fail = 0;
    }

    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_cmp, parent_ti_p));
    C_CDD_FREE(p_cmp);
  }

  /* 10. Test cdd_reflect_get/set_uint64_by_path,
   * cdd_reflect_get/set_bool_by_path, uint64_t > INT64_MAX, grouped regex
   * patterns, depth >= 16 guard, and cdd_reflect_to_json_schema */
  {
    int b_out = 0;
    uint64_t u_out = 0;
    uint64_t big_u64 = ((uint64_t)1U << 63) + 1024U;
    char *schema_json = NULL;
    struct AdvParent *p_u64 = NULL;

    /* uint64_by_path & bool_by_path */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_get_uint64_by_path(p_def, parent_ti_p, "/u64", NULL));
    ASSERT_EQ(
        CDD_C_ERROR_NOT_FOUND,
        cdd_reflect_get_uint64_by_path(p_def, parent_ti_p, "/missing", &u_out));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_reflect_set_uint64_by_path(
                                         p_def, parent_ti_p, "/missing", 1U));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_get_uint64_by_path(p_def, parent_ti_p, "/dbl_arr/0",
                                             &u_out));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_reflect_set_uint64_by_path(p_def, parent_ti_p, "/dbl_arr/0", 1U));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_uint64_by_path(p_def, parent_ti_p,
                                                            "/u64", big_u64));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_get_uint64_by_path(p_def, parent_ti_p,
                                                            "/u64", &u_out));
    ASSERT(u_out == big_u64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_uint64_by_path(p_def, parent_ti_p,
                                                            "/int_arr/0", 77U));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_get_uint64_by_path(
                                 p_def, parent_ti_p, "/int_arr/0", &u_out));
    ASSERT_EQ(77U, u_out);

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_get_bool_by_path(p_def, parent_ti_p, "/bval", NULL));
    ASSERT_EQ(
        CDD_C_ERROR_NOT_FOUND,
        cdd_reflect_get_bool_by_path(p_def, parent_ti_p, "/missing", &b_out));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_reflect_set_bool_by_path(p_def, parent_ti_p, "/missing", 1));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_reflect_get_bool_by_path(p_def, parent_ti_p, "/int_arr/0", &b_out));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_reflect_set_bool_by_path(p_def, parent_ti_p, "/int_arr/0", 1));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_bool_by_path(p_def, parent_ti_p, "/bval", 0));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_get_bool_by_path(p_def, parent_ti_p,
                                                          "/bval", &b_out));
    ASSERT_EQ(0, b_out);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[15], 2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_bool_by_path(p_def, parent_ti_p,
                                                          "/bool_arr/1", 1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_get_bool_by_path(
                                 p_def, parent_ti_p, "/bool_arr/1", &b_out));
    ASSERT_EQ(1, b_out);

    /* uint64_t > INT64_MAX validation, eq, and JSON round-trip */
    parent_fields[1].has_min = 1;
    parent_fields[1].min_val = 0.0;
    parent_fields[1].format = "uint64";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[1]));
    parent_fields[1].format = "int32";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[1]));
    parent_fields[1].format = "uint32";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[1]));
    parent_fields[1].format = NULL;
    parent_fields[1].has_min = 0;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_struct_deepcopy(p_def, (void **)&p_u64, parent_ti_p));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_struct_eq(p_def, p_u64, parent_ti_p, &is_eq));
    ASSERT_EQ(1, is_eq);
    p_u64->u64 = 42U;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_struct_eq(p_def, p_u64, parent_ti_p, &is_eq));
    ASSERT_EQ(0, is_eq);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_to_json(p_def, parent_ti_p, &json_out));
    ASSERT(json_out != NULL);
    C_CDD_FREE(json_out);
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_reflect_apply_merge_patch(p_u64, parent_ti_p, "{\"u64\":-5}"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(p_u64, parent_ti_p,
                                                           "{\"u64\":12345}"));
    ASSERT_EQ(12345U, p_u64->u64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_u64, parent_ti_p));
    C_CDD_FREE(p_u64);
    p_def->u64 = 100U;

    /* Parenthesized regex groups and quantifiers on groups */
    parent_fields[10].pattern = "^(foo|bar)+_((ab){2,3})?\\)$";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p1_p, &parent_fields[10], "foobar_abab)"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p1_p, &parent_fields[10], "foo_)"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p1_p, &parent_fields[10], "baz_)"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    parent_fields[10].pattern = "^([a-z)]+)\\*$";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p1_p, &parent_fields[10], "ab)*"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    /* Unbalanced parentheses error branches */
    parent_fields[10].pattern = "^(abc$";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    parent_fields[10].pattern = "^abc)$";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    parent_fields[10].pattern = "^(abc){x}$";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p1_p, &parent_fields[10]));
    parent_fields[10].pattern = NULL;

    /* Depth >= 16 recursion guard in visit_deep, visit_deep_mut, validate
     */
    {
      struct DeepChainNode {
        struct DeepChainNode *next;
      } nodes[18];
      static struct cdd_field_info nf;
      static struct cdd_type_info nti;
      int d_idx;
      int d_cnt = 0;
      memset(nodes, 0, sizeof(nodes));
      for (d_idx = 0; d_idx < 17; ++d_idx) {
        nodes[d_idx].next = &nodes[d_idx + 1];
      }
      memset(&nf, 0, sizeof(nf));
      nf.name = "next";
      nf.ref_name = "DeepChainNode";
      nf.kind = CDD_FIELD_KIND_OBJECT;
      nf.offset = 0;
      nf.size = sizeof(void *);
      nf.is_pointer = 1;
      memset(&nti, 0, sizeof(nti));
      nti.name = "DeepChainNode";
      nti.size = sizeof(struct DeepChainNode);
      nti.fields = &nf;
      nti.n_fields = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_register_type(&nti));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep(&nodes[0], &nti, test_reflect_visitor_cb,
                                       &d_cnt));
      ASSERT_EQ(16, d_cnt);
      d_cnt = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep_mut(
                    &nodes[0], &nti, test_reflect_mut_visitor_cb, &d_cnt));
      ASSERT_EQ(16, d_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_validate(&nodes[0], &nti));
    }

    /* cdd_reflect_to_json_schema tests */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_to_json_schema(NULL, &schema_json));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_to_json_schema(parent_ti_p, NULL));
    parent_fields[0].required = 1;
    parent_fields[0].doc = "Primary ID";
    parent_fields[0].deprecated = 1;
    parent_fields[0].read_only = 1;
    parent_fields[1].write_only = 1;
    parent_fields[1].has_min = 1;
    parent_fields[1].exclusive_min = 1;
    parent_fields[1].min_val = 0.0;
    parent_fields[1].has_max = 1;
    parent_fields[1].exclusive_max = 1;
    parent_fields[1].max_val = 1000.0;
    parent_fields[2].skip = 1;
    parent_fields[10].has_min_len = 1;
    parent_fields[10].min_len = 1;
    parent_fields[10].has_max_len = 1;
    parent_fields[10].max_len = 64;
    parent_fields[10].pattern = "^[a-z]+$";
    parent_fields[10].format = "hostname";
    parent_fields[13].has_min_len = 1;
    parent_fields[13].min_len = 1;
    parent_fields[13].has_max_len = 1;
    parent_fields[13].max_len = 10;
    parent_fields[13].unique_items = 1;
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY,
              cdd_reflect_to_json_schema(parent_ti_p, &schema_json));
    g_cdd_alloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_to_json_schema(parent_ti_p, &schema_json));
    ASSERT(schema_json != NULL);
    ASSERT(strstr(schema_json, "\"title\":\"AdvParent\"") != NULL);
    ASSERT(strstr(schema_json, "\"required\":[\"i64\"]") != NULL);
    C_CDD_FREE(schema_json);
    parent_fields[0].required = 0;
    parent_fields[0].doc = NULL;
    parent_fields[0].deprecated = 0;
    parent_fields[0].read_only = 0;
    parent_fields[1].write_only = 0;
    parent_fields[1].has_min = 0;
    parent_fields[1].exclusive_min = 0;
    parent_fields[1].has_max = 0;
    parent_fields[1].exclusive_max = 0;
    parent_fields[2].skip = 0;
    parent_fields[10].has_min_len = 0;
    parent_fields[10].has_max_len = 0;
    parent_fields[10].pattern = NULL;
    parent_fields[10].format = NULL;
    parent_fields[13].has_min_len = 0;
    parent_fields[13].has_max_len = 0;
    parent_fields[13].unique_items = 0;

    /* Test cdd_reflect_to_form_urlencoded,
     * cdd_reflect_from_form_urlencoded, cdd_reflect_from_cli, and
     * cdd_reflect_apply_json_patch */
    {
      char *form_out = NULL;
      struct AdvParent *p_form = NULL;
      struct AdvParent *p_cli = NULL;
      const char *cli_argv[8];

      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_to_form_urlencoded(NULL, parent_ti_p, &form_out));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_to_form_urlencoded(p_def, NULL, &form_out));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_to_form_urlencoded(p_def, parent_ti_p, NULL));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                cdd_reflect_to_form_urlencoded(p_def, parent_ti_p, &form_out));
      g_cdd_alloc_fail = 2;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                cdd_reflect_to_form_urlencoded(p_def, parent_ti_p, &form_out));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_to_form_urlencoded(p_def, parent_ti_p, &form_out));
      ASSERT(form_out != NULL);

      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_form_urlencoded(NULL, parent_ti_p,
                                                 (void **)&p_form));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_form_urlencoded(form_out, NULL, (void **)&p_form));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_form_urlencoded(form_out, parent_ti_p, NULL));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                cdd_reflect_from_form_urlencoded(form_out, parent_ti_p,
                                                 (void **)&p_form));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_from_form_urlencoded(
                                   "&&i64=42&num=2.5&bval=true&eval=alpha&"
                                   "str=hello+world&unknown=1&&",
                                   parent_ti_p, (void **)&p_form));
      ASSERT(p_form != NULL);
      ASSERT_EQ(42, p_form->i64);
      ASSERT_EQ(1, p_form->bval);
      ASSERT_STR_EQ("hello world", p_form->str);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_form, parent_ti_p));
      C_CDD_FREE(p_form);
      C_CDD_FREE(form_out);

      /* Invalid form scalar values */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_form_urlencoded("i64=not_an_int", parent_ti_p,
                                                 (void **)&p_form));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_form_urlencoded("num=not_a_num", parent_ti_p,
                                                 (void **)&p_form));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_from_form_urlencoded("eval=bad_enum", parent_ti_p,
                                                 (void **)&p_form));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_form_urlencoded(
                    "inline_child=bad_obj", parent_ti_p, (void **)&p_form));
      parent_fields[9].ref_name = "UnregisteredEnum";
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_from_form_urlencoded("eval=alpha", parent_ti_p,
                                                 (void **)&p_form));
      parent_fields[9].ref_name = "AdvEnum";

      /* CLI reflection tests */
      cli_argv[0] = "prog";
      cli_argv[1] = "--i64=99";
      cli_argv[2] = "--bval";
      cli_argv[3] = "--str";
      cli_argv[4] = "cli_val";
      cli_argv[5] = "--unknown=skip";
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_cli(-1, cli_argv, parent_ti_p, (void **)&p_cli));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_cli(1, NULL, parent_ti_p, (void **)&p_cli));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_cli(1, cli_argv, NULL, (void **)&p_cli));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_cli(1, cli_argv, parent_ti_p, NULL));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(
          CDD_C_ERROR_MEMORY,
          cdd_reflect_from_cli(6, cli_argv, parent_ti_p, (void **)&p_cli));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_from_cli(6, cli_argv, parent_ti_p,
                                                    (void **)&p_cli));
      ASSERT(p_cli != NULL);
      ASSERT_EQ(99, p_cli->i64);
      ASSERT_EQ(1, p_cli->bval);
      ASSERT_STR_EQ("cli_val", p_cli->str);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_cli, parent_ti_p));
      C_CDD_FREE(p_cli);

      cli_argv[0] = "--str";
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_cli(1, cli_argv, parent_ti_p, (void **)&p_cli));
      cli_argv[0] = "--i64=bad";
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_cli(1, cli_argv, parent_ti_p, (void **)&p_cli));

      /* RFC 6902 JSON Patch tests */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(NULL, parent_ti_p, "[]"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, NULL, "[]"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, parent_ti_p, NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, parent_ti_p, "{}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, parent_ti_p, "[{}]"));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"replace\",\"path\":\"/nope\",\"value\":1}]"));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_apply_json_patch(
              p_def, parent_ti_p, "[{\"op\":\"replace\",\"path\":\"/i64\"}]"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"replace\",\"path\":\"/i64\",\"value\":[]}]"));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_apply_json_patch(
              p_def, parent_ti_p, "[{\"op\":\"test\",\"path\":\"/i64\"}]"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"test\",\"path\":\"/i64\",\"value\":[]}]"));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_apply_json_patch(
              p_def, parent_ti_p, "[{\"op\":\"copy\",\"path\":\"/i64\"}]"));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_apply_json_patch(
              p_def, parent_ti_p, "[{\"op\":\"unknown\",\"path\":\"/i64\"}]"));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"replace\",\"path\":\"/i64\",\"value\":321},"
                    "{\"op\":\"replace\",\"path\":\"/num\",\"value\":9.5},"
                    "{\"op\":\"replace\",\"path\":\"/bval\",\"value\":true},"
                    "{\"op\":\"replace\",\"path\":\"/"
                    "str\",\"value\":\"patched\"}]"));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_reflect_apply_json_patch(
              p_def, parent_ti_p,
              "[{\"op\":\"test\",\"path\":\"/i64\",\"value\":321},"
              "{\"op\":\"test\",\"path\":\"/str\",\"value\":\"patched\"},"
              "{\"op\":\"copy\",\"from\":\"/i64\",\"path\":\"/u32\"},"
              "{\"op\":\"move\",\"from\":\"/str\",\"path\":\"/inline_child/"
              "label\"},"
              "{\"op\":\"remove\",\"path\":\"/opt_int\"}]"));
      ASSERT_EQ(321, p_def->i64);
      ASSERT_EQ(321U, p_def->u32);
      ASSERT(p_def->str == NULL);
      ASSERT_STR_EQ("patched", p_def->inline_child.label);
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"test\",\"path\":\"/i64\",\"value\":999}]"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"test\",\"path\":\"/inline_child/"
                    "label\",\"value\":\"wrong\"}]"));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_reflect_apply_json_patch(
              p_def, parent_ti_p,
              "[{\"op\":\"add\",\"path\":\"/dbl_arr/0\",\"value\":7.75}]"));

      /* Cover negative int64 write on uint64 field, non-nullable NULL
       * pointer in serialize_field_to_json, and resolve_path_mut NULL */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_set_int64(p_def, &parent_fields[1], -1));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_set_int64_by_path(NULL, parent_ti_p, "/i64", 1));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(
                    p_def, parent_ti_p,
                    "/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                    &res_f, &res_parent, &res_ptr));
      parent_fields[21].is_nullable = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_to_json(p_def, parent_ti_p, &json_out));
      C_CDD_FREE(json_out);
      parent_fields[21].is_nullable = 1;

      /* Cover deepcopy_single_field when child_ti is NULL on object field
       * and when unknown field kind is compared */
      parent_fields[11].ref_name = "";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(
                                   p_def, (void **)&p_form, parent_ti_p));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_form, parent_ti_p));
      C_CDD_FREE(p_form);
      parent_fields[11].ref_name = "AdvChild";

      parent_fields[0].kind = CDD_FIELD_KIND_UNKNOWN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_struct_eq(p_def, p_copy, parent_ti_p, &is_eq));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_to_json(p_def, parent_ti_p, &json_out));
      C_CDD_FREE(json_out);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_from_json("{}", parent_ti_p, (void **)&p_form));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_form, parent_ti_p));
      C_CDD_FREE(p_form);
      parent_fields[0].kind = CDD_FIELD_KIND_INTEGER;

      /* Cover oversized bracket segment, hostname trailing '-', '\S' regex
       * atom, and number enum JSON deserialization */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(
                    p_def, parent_ti_p,
                    "/[aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa]",
                    &res_f, &res_parent, &res_ptr));

      parent_fields[10].format = "hostname";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_string(p_def, &parent_fields[10], "bad-host-"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_validate_field(p_def, &parent_fields[10]));
      parent_fields[10].format = NULL;
      parent_fields[10].pattern = "^\\S+$";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_validate_field(p_def, &parent_fields[10]));
      parent_fields[10].pattern = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_from_json("{\"eval\":20}", parent_ti_p,
                                      (void **)&p_form));
      ASSERT_EQ(20, p_form->eval);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_form, parent_ti_p));
      C_CDD_FREE(p_form);

      /* Cover pointer uint64 set when *pptr is non-NULL, oversized path
       * segment without leading '/' */
      {
        uint64_t tmp_u64 = 10U;
        p_def->opt_int = (int *)(void *)&tmp_u64;
        parent_fields[21].c_type = "uint64_t *";
        parent_fields[21].size = sizeof(void *);
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_set_uint64(p_def, &parent_fields[21], 88U));
        parent_fields[21].c_type = "int *";
        p_def->opt_int = NULL;
      }

      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(
                    p_def, parent_ti_p,
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                    &res_f, &res_parent, &res_ptr));

      parent_fields[10].format = "date-time";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                      "2026-11-06T25:00:00Z"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_validate_field(p_def, &parent_fields[10]));
      parent_fields[10].format = NULL;

      /* Cover set_uint64 > max_i64 on narrower field, regex_match_atom at
       * c == '\0', and ~0 escape in bracket path segment */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_set_uint64(p_def, &parent_fields[6], big_u64));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_uint64(p_def, &parent_fields[1], big_u64));
      parent_fields[10].pattern = "^\\d+\\d$";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_string(p_def, &parent_fields[10], "12"));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_validate_field(p_def, &parent_fields[10]));
      parent_fields[10].pattern = NULL;
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/int_arr/[~1]",
                                         &res_f, &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_apply_merge_patch(
                    p_def, parent_ti_p, "{\"inline_child\":{\"id\":77}}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_set_uint64(NULL, &parent_fields[1], 1U));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("[]", parent_ti_p, (void **)&p_form));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p, "[]"));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_resolve_path(
                                   p_def, parent_ti_p, "/inline_child//id",
                                   &res_f, &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, NULL, "/i64", &res_f,
                                         &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, NULL, &res_f,
                                         &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/int_arr/[0",
                                         &res_f, &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/i64", NULL,
                                         &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/i64", &res_f,
                                         NULL, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/i64", &res_f,
                                         &res_parent, NULL));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/~2", &res_f,
                                         &res_parent, &res_ptr));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/[]", &res_f,
                                         &res_parent, &res_ptr));
      parent_fields[0].bit_width = 4;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_resolve_path(p_def, parent_ti_p, "/i64", &res_f,
                                         &res_parent, &res_ptr));
      ASSERT_EQ((void *)NULL, res_ptr);
      parent_fields[0].bit_width = 0;
      {
        const char *saved_ref = parent_fields[11].ref_name;
        parent_fields[11].ref_name = NULL;
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_resolve_path(p_def, parent_ti_p,
                                           "/inline_child/id", &res_f,
                                           &res_parent, &res_ptr));
        parent_fields[11].ref_name = saved_ref;

        saved_ref = parent_fields[18].ref_name;
        parent_fields[18].ref_name = NULL;
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_resolve_path(p_def, parent_ti_p,
                                           "/val_obj_arr/0/id", &res_f,
                                           &res_parent, &res_ptr));
        parent_fields[18].ref_name = "";
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_resolve_path(p_def, parent_ti_p,
                                           "/val_obj_arr/0/id", &res_f,
                                           &res_parent, &res_ptr));
        parent_fields[18].ref_name = saved_ref;
      }
      {
        const char *null_al[2] = {NULL, "valid_al"};
        struct cdd_enum_variant_info ev_null_al;
        struct cdd_enum_info ei_null_al;
        const struct cdd_enum_variant_info *found_ev = NULL;
        struct cdd_param_info fp_null_name;
        struct cdd_func_info fi_zero;
        const struct cdd_param_info *found_fp = NULL;
        memset(&ev_null_al, 0, sizeof(ev_null_al));
        memset(&ei_null_al, 0, sizeof(ei_null_al));
        ev_null_al.name = "V";
        ev_null_al.wire_name = "v";
        ev_null_al.aliases = null_al;
        ev_null_al.n_aliases = 2;
        ei_null_al.name = "ENullAl";
        ei_null_al.variants = &ev_null_al;
        ei_null_al.n_variants = 1;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_find_enum_variant(
                                     &ei_null_al, "valid_al", &found_ev));
        memset(&fp_null_name, 0, sizeof(fp_null_name));
        memset(&fi_zero, 0, sizeof(fi_zero));
        fi_zero.name = "f_zero";
        fi_zero.params = &fp_null_name;
        fi_zero.n_params = 1;
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_find_param(&fi_zero, "x", &found_fp));
        fi_zero.n_params = 0;
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_invoke_func(&fi_zero, NULL, NULL));
      }
      {
        unsigned int bw_out = 0;
        FILE *fp_ref = cdd_test_tmpfile_global();
        struct StructFields sf_ref;
        struct FuncSignature fsig;
        struct FuncParamReflection fparams[8];
        struct CodegenStructConfig cfg_empty;
        char fn_name_buf[] = "fn_void_zero";
        int k_io;
        ASSERT(fp_ref != NULL);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str(NULL, &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("/", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str(":", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("(4", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("'", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("'a", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_struct_eval_bitwidth_str("0x1aF9uUlL", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("0B10", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str(
                                     "8 / 0 + 8 % 0 + 5 % 3", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_struct_eval_bitwidth_str("4 < 1", &bw_out));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_struct_eval_bitwidth_str("4 > 1", &bw_out));

        ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_ref));
        ASSERT_EQ(CDD_C_SUCCESS,
                  struct_fields_add(&sf_ref, "f1", "string", NULL, NULL, NULL));
        sf_ref.fields[0].n_serde_aliases = 1;
        sf_ref.fields[0].serde_aliases = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  write_struct_reflect_func(fp_ref, "RefEdge", &sf_ref, NULL));
        sf_ref.fields[0].n_serde_aliases = 0;
        g_cdd_last_alloc_err = struct_fields_free(&sf_ref);

        memset(&cfg_empty, 0, sizeof(cfg_empty));
        memset(&fsig, 0, sizeof(fsig));
        memset(fparams, 0, sizeof(fparams));
        fsig.name = fn_name_buf;
        ASSERT_EQ(CDD_C_SUCCESS, write_func_reflect_func(fp_ref, &fsig, NULL));
        CDD_STRCPY(fsig.return_type, sizeof(fsig.return_type), "void");
        for (k_io = 0; k_io < 20; ++k_io) {
          cdd_c_error_t rc_io;
          g_fail_io_after = k_io;
          g_io_calls = 0;
          rc_io = write_func_reflect_func(fp_ref, &fsig, &cfg_empty);
          g_fail_io_after = -1;
          if (rc_io == CDD_C_SUCCESS)
            break;
        }
        fsig.is_variadic = 1;
        CDD_STRCPY(fparams[0].name, sizeof(fparams[0].name), "p0");
        CDD_STRCPY(fparams[0].type, sizeof(fparams[0].type), "char");
        CDD_STRCPY(fparams[1].name, sizeof(fparams[1].name), "p1");
        CDD_STRCPY(fparams[1].type, sizeof(fparams[1].type), "float");
        CDD_STRCPY(fparams[2].name, sizeof(fparams[2].name), "p2");
        CDD_STRCPY(fparams[2].type, sizeof(fparams[2].type), "bool");
        CDD_STRCPY(fparams[3].name, sizeof(fparams[3].name), "p3");
        CDD_STRCPY(fparams[3].type, sizeof(fparams[3].type), "union U");
        CDD_STRCPY(fparams[4].name, sizeof(fparams[4].name), "p4");
        CDD_STRCPY(fparams[4].type, sizeof(fparams[4].type), "long");
        CDD_STRCPY(fparams[5].name, sizeof(fparams[5].name), "p5");
        CDD_STRCPY(fparams[5].type, sizeof(fparams[5].type), "short");
        CDD_STRCPY(fparams[6].name, sizeof(fparams[6].name), "p6");
        CDD_STRCPY(fparams[6].type, sizeof(fparams[6].type), "size_t");
        CDD_STRCPY(fparams[7].name, sizeof(fparams[7].name), "p7");
        CDD_STRCPY(fparams[7].type, sizeof(fparams[7].type), "const int **");
        fsig.params = fparams;
        fsig.n_params = 8;
        ASSERT_EQ(CDD_C_SUCCESS,
                  write_func_reflect_func(fp_ref, &fsig, &cfg_empty));
        fclose(fp_ref);
      }
      {
        struct LifeEdge {
          int *ptr_int;
          int enum_v;
          char fix_str[8];
          void *unreg_ptr_obj;
          int unreg_val_obj;
          int flex_arr[2];
          int fix_int_arr[2];
          char *fix_str_arr[2];
          void **obj_ptr_arr;
          size_t n_obj_ptr_arr;
          const char *str_p;
          int *dyn_arr;
          size_t n_dyn_arr;
          int inline_obj;
          int scalar_i;
          struct AdvChild fix_obj_arr[1];
        };
        struct cdd_field_info lfields[14];
        struct cdd_type_info lti;
        struct cdd_type_info uti;
        struct cdd_field_info ufield;
        struct LifeEdge le1, le2;
        void *l_out = NULL;
        void *child_null_arr[1] = {NULL};
        const char *s_arr1[2] = {NULL, "a"};
        const char *s_arr2[2] = {"a", NULL};
        int eq_res = 0;
        int u1[2] = {99, 10};
        int u2[2] = {99, 10};
        memset(lfields, 0, sizeof(lfields));
        memset(&lti, 0, sizeof(lti));
        memset(&le1, 0, sizeof(le1));
        memset(&le2, 0, sizeof(le2));

        lfields[0].name = "ptr_int";
        lfields[0].kind = CDD_FIELD_KIND_INTEGER;
        lfields[0].is_pointer = 1;
        lfields[0].default_val = "1";
        lfields[0].offset = offsetof(struct LifeEdge, ptr_int);
        lfields[0].size = sizeof(int *);

        lfields[1].name = "enum_v";
        lfields[1].kind = CDD_FIELD_KIND_ENUM;
        lfields[1].ref_name = NULL;
        lfields[1].default_val = "-2";
        lfields[1].offset = offsetof(struct LifeEdge, enum_v);
        lfields[1].size = sizeof(int);

        lfields[2].name = "fix_str";
        lfields[2].kind = CDD_FIELD_KIND_STRING;
        lfields[2].is_pointer = 0;
        lfields[2].default_val = "";
        lfields[2].fixed_array_len = 8;
        lfields[2].offset = offsetof(struct LifeEdge, fix_str);
        lfields[2].size = 8;

        lfields[3].name = "unreg_ptr_obj";
        lfields[3].kind = CDD_FIELD_KIND_OBJECT;
        lfields[3].is_pointer = 1;
        lfields[3].ref_name = NULL;
        lfields[3].offset = offsetof(struct LifeEdge, unreg_ptr_obj);
        lfields[3].size = sizeof(void *);

        lfields[4].name = "unreg_val_obj";
        lfields[4].kind = CDD_FIELD_KIND_OBJECT;
        lfields[4].is_pointer = 0;
        lfields[4].ref_name = "";
        lfields[4].offset = offsetof(struct LifeEdge, unreg_val_obj);
        lfields[4].size = sizeof(int);

        lfields[5].name = "flex_arr";
        lfields[5].kind = CDD_FIELD_KIND_ARRAY;
        lfields[5].is_pointer = 0;
        lfields[5].is_flexible_array = 1;
        lfields[5].elem_kind = CDD_FIELD_KIND_INTEGER;
        lfields[5].elem_size = sizeof(int);
        lfields[5].offset = offsetof(struct LifeEdge, flex_arr);

        lfields[6].name = "fix_int_arr";
        lfields[6].kind = CDD_FIELD_KIND_ARRAY;
        lfields[6].fixed_array_len = 2;
        lfields[6].elem_kind = CDD_FIELD_KIND_INTEGER;
        lfields[6].elem_size = sizeof(int);
        lfields[6].offset = offsetof(struct LifeEdge, fix_int_arr);
        lfields[6].size = sizeof(le1.fix_int_arr);

        lfields[7].name = "obj_ptr_arr";
        lfields[7].kind = CDD_FIELD_KIND_ARRAY;
        lfields[7].is_pointer = 1;
        lfields[7].elem_kind = CDD_FIELD_KIND_OBJECT;
        lfields[7].elem_size = sizeof(void *);
        lfields[7].ref_name = "AdvChild";
        lfields[7].offset = offsetof(struct LifeEdge, obj_ptr_arr);
        lfields[7].array_len_offset = offsetof(struct LifeEdge, n_obj_ptr_arr);
        lfields[7].size = sizeof(void *);

        lfields[8].name = "str_p";
        lfields[8].kind = CDD_FIELD_KIND_STRING;
        lfields[8].is_pointer = 1;
        lfields[8].offset = offsetof(struct LifeEdge, str_p);
        lfields[8].size = sizeof(char *);

        lfields[9].name = "dyn_arr";
        lfields[9].kind = CDD_FIELD_KIND_ARRAY;
        lfields[9].is_pointer = 1;
        lfields[9].elem_kind = CDD_FIELD_KIND_STRING;
        lfields[9].elem_size = sizeof(char *);
        lfields[9].offset = offsetof(struct LifeEdge, dyn_arr);
        lfields[9].array_len_offset = offsetof(struct LifeEdge, n_dyn_arr);
        lfields[9].size = sizeof(int *);

        lfields[10].name = "fix_str_arr";
        lfields[10].kind = CDD_FIELD_KIND_ARRAY;
        lfields[10].fixed_array_len = 2;
        lfields[10].elem_kind = CDD_FIELD_KIND_STRING;
        lfields[10].elem_size = sizeof(char *);
        lfields[10].offset = offsetof(struct LifeEdge, fix_str_arr);
        lfields[10].size = sizeof(le1.fix_str_arr);

        lfields[11].name = "inline_obj";
        lfields[11].kind = CDD_FIELD_KIND_OBJECT;
        lfields[11].is_pointer = 0;
        lfields[11].ref_name = "";
        lfields[11].offset = offsetof(struct LifeEdge, inline_obj);
        lfields[11].size = sizeof(int);

        lfields[12].name = "scalar_i";
        lfields[12].kind = CDD_FIELD_KIND_INTEGER;
        lfields[12].offset = offsetof(struct LifeEdge, scalar_i);
        lfields[12].size = sizeof(int);

        lfields[13].name = "fix_obj_arr";
        lfields[13].kind = CDD_FIELD_KIND_ARRAY;
        lfields[13].fixed_array_len = 1;
        lfields[13].elem_kind = CDD_FIELD_KIND_OBJECT;
        lfields[13].elem_size = sizeof(struct AdvChild);
        lfields[13].ref_name = "AdvChild";
        lfields[13].offset = offsetof(struct LifeEdge, fix_obj_arr);
        lfields[13].size = sizeof(le1.fix_obj_arr);

        lti.name = "LifeEdge";
        lti.size = 0;
        lti.fields = lfields;
        lti.n_fields = 14;
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_reflect_struct_default(&lti, NULL));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_reflect_struct_default(&lti, &l_out));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_reflect_struct_deepcopy(&le1, NULL, &lti));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_reflect_struct_deepcopy(&le1, &l_out, NULL));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_reflect_struct_deepcopy(&le1, &l_out, &lti));
        lti.size = sizeof(struct LifeEdge);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_default(&lti, &l_out));
        lfields[1].ref_name = "";
        C_CDD_FREE(l_out);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_default(&lti, &l_out));
        ((struct LifeEdge *)l_out)->unreg_ptr_obj = C_CDD_MALLOC(4);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(l_out, &lti));
        C_CDD_FREE(l_out);

        le1.unreg_ptr_obj = NULL;
        le1.obj_ptr_arr = child_null_arr;
        le1.n_obj_ptr_arr = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_deepcopy(&le1, &l_out, &lti));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(l_out, &lti));
        C_CDD_FREE(l_out);

        le1.unreg_ptr_obj = &eq_res;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_deepcopy(&le1, &l_out, &lti));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(l_out, &lti));
        C_CDD_FREE(l_out);

        lfields[3].ref_name = "MissingType";
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_struct_deepcopy(&le1, &l_out, &lti));
        lfields[3].ref_name = NULL;

        le1.str_p = "hello";
        le2.str_p = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le1, &le2, &lfields[8], &eq_res));
        ASSERT_EQ(0, eq_res);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le2, &le1, &lfields[8], &eq_res));
        ASSERT_EQ(0, eq_res);

        le1.unreg_ptr_obj = NULL;
        le2.unreg_ptr_obj = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le1, &le2, &lfields[3], &eq_res));
        ASSERT_EQ(1, eq_res);
        le1.unreg_ptr_obj = &eq_res;
        le2.unreg_ptr_obj = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le1, &le2, &lfields[3], &eq_res));
        ASSERT_EQ(0, eq_res);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le2, &le1, &lfields[3], &eq_res));
        ASSERT_EQ(0, eq_res);

        {
          const char **s_ptr1 = s_arr1;
          const char **s_ptr2 = s_arr2;
          memcpy(&le1.dyn_arr, &s_ptr1, sizeof(le1.dyn_arr));
          le1.n_dyn_arr = 2;
          memcpy(&le2.dyn_arr, &s_ptr2, sizeof(le2.dyn_arr));
          le2.n_dyn_arr = 2;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le1, &le2, &lfields[9], &eq_res));
        ASSERT_EQ(0, eq_res);
        s_arr1[0] = "a";
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_eq_single_field(
                                     &le1, &le2, &lfields[9], &eq_res));
        ASSERT_EQ(0, eq_res);

        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_reflect_struct_eq(&le1, &le2, &lti, NULL));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_eq(&le1, &le1, &lti, &eq_res));
        ASSERT_EQ(1, eq_res);
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_eq(NULL, &le2, &lti, &eq_res));
        ASSERT_EQ(0, eq_res);
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_eq(&le1, NULL, &lti, &eq_res));
        ASSERT_EQ(0, eq_res);

        memset(&ufield, 0, sizeof(ufield));
        memset(&uti, 0, sizeof(uti));
        ufield.name = "val";
        ufield.kind = CDD_FIELD_KIND_INTEGER;
        ufield.offset = sizeof(int);
        ufield.size = sizeof(int);
        uti.name = "UEdge";
        uti.size = sizeof(u1);
        uti.is_union = 1;
        uti.tag_offset = 0;
        uti.fields = &ufield;
        uti.n_fields = 1;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(u1, &uti));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(u1, &l_out, &uti));
        C_CDD_FREE(l_out);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_eq(u1, u2, &uti, &eq_res));
        u1[0] = 1;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(u1, &l_out, &uti));
        C_CDD_FREE(l_out);
        u1[0] = 99;
        {
          int v_cnt = 0;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_reflect_visit_fields(u1, &uti, test_reflect_visitor_cb,
                                             &v_cnt));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_reflect_visit_fields_mut(
                        u1, &uti, test_reflect_mut_visitor_cb, &v_cnt));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_reflect_visit_deep_mut(
                        u1, NULL, test_reflect_mut_visitor_cb, &v_cnt));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_reflect_visit_deep_mut(u1, &uti, NULL, &v_cnt));
        }
        {
          char *u_json = NULL;
          void *u_obj = NULL;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_to_json(u1, &uti, &u_json));
          C_CDD_FREE(u_json);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_from_json("{}", &uti, &u_obj));
          C_CDD_FREE(u_obj);
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_reflect_from_json("{\"val\":\"bad\"}", &uti, &u_obj));
        }
      }
    }
  }
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_STRUCT_REFLECT_EDGES_P2_H */
