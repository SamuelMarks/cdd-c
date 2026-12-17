/**
 * @file test_codegen_struct_reflect_edges_p3.h
 * @brief Unit tests for reflection remaining branches and step-failure
 * percolation sweeps (part 3).
 *
 * @author Samuel Marks
 */

#ifndef TEST_CODEGEN_STRUCT_REFLECT_EDGES_P3_H
#define TEST_CODEGEN_STRUCT_REFLECT_EDGES_P3_H

/* clang-format off */
#include "emit/test_codegen_struct_reflect_edges_p2.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Tests exhaustive reflection edge cases, OOM paths, and step-failure
 * sweeps (part 3).
 *
 * @return Greatest test result.
 */
TEST test_reflection_edge_cases_and_oom_p3(void) {
  struct cdd_field_info *child_fields = g_reflect_edges_st.child_fields;
  struct cdd_type_info *child_ti_p = &g_reflect_edges_st.child_ti;
  struct cdd_field_info *parent_fields = g_reflect_edges_st.parent_fields;
  struct cdd_type_info *parent_ti_p = &g_reflect_edges_st.parent_ti;
  struct cdd_type_info *union_ti_p = &g_reflect_edges_st.union_ti;
  struct cdd_enum_variant_info *enum_vars = g_reflect_edges_st.enum_vars;
  const char **child_aliases = g_reflect_edges_st.child_aliases;
  struct AdvParent *p1_p = &g_reflect_edges_st.p1;
  struct AdvParent *p_def = NULL;
  struct AdvParent *p_copy = NULL;
  int64_t v_i64 = 0;
  uint64_t v_u64 = 0;
  double v_dbl = 0.0;
  const struct cdd_field_info *res_f = NULL;
  const void *res_parent = NULL;
  const void *res_ptr = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, ensure_reflect_edges_fixture_init());
  p_def = g_reflect_edges_st.p_def;
  p_copy = g_reflect_edges_st.p_copy;
  /* 12. Remaining branch coverage for struct.c, struct_reflect_emit.c,
   * struct_reflect_registry.c, struct_reflect_access.c,
   * struct_reflect_validate.c, and struct_reflect_json.c */
  {
    unsigned int bw_out = 0;
    FILE *fp_extra = cdd_test_tmpfile_global();
    struct StructFields sf_ex;
    struct FuncSignature fsig_ex;
    struct FuncParamReflection fparam_ex;
    char fn_ex_name[] = "fn_out_const";
    size_t sc_w = 0;
    int sc_u = 0;
    struct cdd_field_info f_sc;
    struct cdd_field_info bf_tmp_u32;
    struct cdd_field_info bf_tmp_s4;
    int out_i = 0;
    int64_t out_i64 = 0;

    ASSERT(fp_extra != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_struct_eval_bitwidth_str("\t4", &bw_out));
    ASSERT_EQ(4U, bw_out);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_ex));
    ASSERT_EQ(CDD_C_SUCCESS,
              struct_fields_add(&sf_ex, "fix_children", "array",
                                "#/components/schemas/Child", NULL, NULL));
    sf_ex.fields[0].fixed_array_len = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              struct_fields_add(&sf_ex, "flex_s", "string", NULL, NULL, NULL));
    sf_ex.fields[1].is_flexible_array = 1;
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf_ex, "ptr_sub", "object",
                                               "Sub", NULL, NULL));
    CDD_STRCPY(sf_ex.fields[2].c_type, sizeof(sf_ex.fields[2].c_type),
               "struct Sub *");
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_deepcopy_func(fp_extra, "ExS", &sf_ex, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_reflect_func(fp_extra, "ExS", &sf_ex, NULL));
    g_cdd_last_alloc_err = struct_fields_free(&sf_ex);

    memset(&fsig_ex, 0, sizeof(fsig_ex));
    memset(&fparam_ex, 0, sizeof(fparam_ex));
    fsig_ex.name = fn_ex_name;
    CDD_STRCPY(fsig_ex.return_type, sizeof(fsig_ex.return_type), "int");
    CDD_STRCPY(fparam_ex.name, sizeof(fparam_ex.name), "out_val");
    CDD_STRCPY(fparam_ex.type, sizeof(fparam_ex.type), "const char *");
    fsig_ex.params = &fparam_ex;
    fsig_ex.n_params = 1;
    ASSERT_EQ(CDD_C_SUCCESS, write_func_reflect_func(fp_extra, &fsig_ex, NULL));
    fclose(fp_extra);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_resolve_path(p_def, parent_ti_p, ".i64", &res_f,
                                       &res_parent, &res_ptr));

    memset(&f_sc, 0, sizeof(f_sc));
    f_sc.is_pointer = 1;
    f_sc.c_type = "char *";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_resolve_field_scalar_width(&f_sc, &sc_w, &sc_u));
    ASSERT_EQ(1U, sc_w);
    f_sc.c_type = "short *";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_resolve_field_scalar_width(&f_sc, &sc_w, &sc_u));
    ASSERT_EQ(2U, sc_w);

    p_def->i64 = (int64_t)INT_MIN - 100;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_get_int(p_def, &parent_fields[0], &out_i));
    p_def->i64 = 10;

    /* Unsigned 4-bit bitfield in get_int64, 32-bit bitfield bounds */
    memset(&bf_tmp_s4, 0, sizeof(bf_tmp_s4));
    bf_tmp_s4.name = "bf_s4";
    bf_tmp_s4.c_type = "unsigned int";
    bf_tmp_s4.kind = CDD_FIELD_KIND_INTEGER;
    bf_tmp_s4.bit_width = 4;
    bf_tmp_s4.get_bitfield = test_bf_get;
    bf_tmp_s4.set_bitfield = test_bf_set;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_get_int64(p_def, &bf_tmp_s4, &out_i64));

    memset(&bf_tmp_u32, 0, sizeof(bf_tmp_u32));
    bf_tmp_u32.name = "bf_u32";
    bf_tmp_u32.c_type = "unsigned int";
    bf_tmp_u32.kind = CDD_FIELD_KIND_INTEGER;
    bf_tmp_u32.bit_width = 32;
    bf_tmp_u32.get_bitfield = test_bf_get;
    bf_tmp_u32.set_bitfield = test_bf_set;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_int64(p_def, &bf_tmp_u32, ((int64_t)1 << 33)));
    bf_tmp_u32.c_type = "int";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_int64(p_def, &bf_tmp_u32, (int64_t)INT_MIN - 10));

    /* Narrow integer negative bounds in set_int64 */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_int64(p_def, &parent_fields[3], -1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_int64(p_def, &parent_fields[2], -129));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_int64(p_def, &parent_fields[5], -1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_int64(p_def, &parent_fields[4], -40000));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_reflect_set_int64(p_def, &parent_fields[6], ((int64_t)1 << 33)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_set_uint64(p_def, NULL, 1U));

    /* Array resize elem_size == 0 & unregistered pointer object shrink
     */
    parent_fields[13].elem_size = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_array_resize(p_def, &parent_fields[13], 1));
    parent_fields[13].elem_size = sizeof(int);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 0));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 1));
    p_def->ptr_obj_arr[0] =
        (struct AdvChild *)C_CDD_CALLOC(1, sizeof(struct AdvChild));
    parent_fields[19].ref_name = "MissingType";
    {
      int dv_cnt = 0;
      void *saved_pchild = p_def->ptr_child;
      p_def->ptr_child = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep_mut(
                    p_def, parent_ti_p, test_reflect_mut_visitor_cb, &dv_cnt));
      p_def->ptr_child = (struct AdvChild *)saved_pchild;
      parent_fields[11].ref_name = "MissingType";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep(p_def, parent_ti_p,
                                       test_reflect_visitor_cb, &dv_cnt));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep_mut(
                    p_def, parent_ti_p, test_reflect_mut_visitor_cb, &dv_cnt));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_validate(p_def, parent_ti_p));
      parent_fields[11].ref_name = "AdvChild";
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 0));
    parent_fields[19].ref_name = "AdvChild";

    /* NULL element in ptr_obj_arr during visit_deep and visit_deep_mut,
     * and visitor failure inside object array */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 2));
    p_def->ptr_obj_arr[0] = NULL;
    p_def->ptr_obj_arr[1] =
        (struct AdvChild *)C_CDD_CALLOC(1, sizeof(struct AdvChild));
    {
      int dv_cnt = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep(p_def, parent_ti_p,
                                       test_reflect_visitor_cb, &dv_cnt));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_visit_deep_mut(
                    p_def, parent_ti_p, test_reflect_mut_visitor_cb, &dv_cnt));
      dv_cnt = -22;
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_visit_deep_mut(
                    p_def, parent_ti_p, test_reflect_mut_visitor_cb, &dv_cnt));
    }
    /* Failing child element inside ptr_obj_arr during validate */
    child_fields[0].has_min = 1;
    child_fields[0].min_val = 100.0;
    p_def->ptr_obj_arr[1]->id = 5;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate(p_def, parent_ti_p));
    child_fields[0].has_min = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 0));

    /* Regex & format validation edge cases */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "a"));
    parent_fields[10].pattern = "^[]a]$";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "_"));
    parent_fields[10].pattern = "^[\\w]$";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "-"));
    parent_fields[10].pattern = "^[\\-]$";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    parent_fields[10].pattern = "(a)?[b";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "a"));
    parent_fields[10].pattern = "(a)+[b";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "a\\"));
    parent_fields[10].pattern = "a\\";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    parent_fields[10].pattern = "a{x}|b";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    parent_fields[10].pattern = NULL;

    parent_fields[10].format = "email";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "@b.com"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "a@b@c.com"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "a@.com"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "a@b."));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));

    parent_fields[10].format = "date";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "2026"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "2026X01-01"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "2026-01X01"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "2026-00-01"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "2026-01-00"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "2026-01-32"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));

    parent_fields[10].format = "date-time";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                    "2026-01-01T12:00"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                    "2026-01-01T12X00:00Z"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                    "2026-01-01T12:00X00Z"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                    "2026-01-01T12:60:00Z"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                    "2026-01-01T12:00:61Z"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));

    parent_fields[10].format = "ipv4";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "0001.1.1.1"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "1.2.3"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));

    parent_fields[10].format = "ipv6";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], ":"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));

    parent_fields[10].format = "uri";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "nocolon"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "://foo"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], "1http://foo"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));

    parent_fields[10].format = "hostname";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_set_string(p_def, &parent_fields[10], ""));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_set_string(p_def, &parent_fields[10],
                                                    "my-host.example.com"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[10]));
    parent_fields[10].format = NULL;

    /* Integer format & number max-only & enum MissingEnum validation */
    parent_fields[0].format = "int32";
    p_def->i64 = 10;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[0]));
    p_def->i64 = (int64_t)INT_MIN - 10;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[0]));
    parent_fields[0].format = "uint32";
    p_def->i64 = 10;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[0]));
    parent_fields[0].format = "uint64";
    p_def->i64 = -1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[0]));
    p_def->i64 = 10;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[0]));
    parent_fields[0].format = NULL;

    parent_fields[9].ref_name = "MissingEnum";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[9]));
    parent_fields[9].ref_name = "AdvEnum";

    parent_fields[7].has_min = 0;
    parent_fields[7].has_max = 1;
    parent_fields[7].max_val = 100.0;
    p_def->num = 5.0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[7]));
    parent_fields[7].has_max = 0;

    /* Unique items on str_arr, ptr_obj_arr, and 1-element int_arr */
    parent_fields[17].unique_items = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[17], 0));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[17], 2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_validate_field(p_def, &parent_fields[17]));
    g_cdd_last_alloc_err = c_cdd_strdup("s2", &p_def->str_arr[1]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[17]));
    C_CDD_FREE(p_def->str_arr[1]);
    p_def->str_arr[1] = NULL;
    g_cdd_last_alloc_err = c_cdd_strdup("s1", &p_def->str_arr[0]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[17]));
    g_cdd_last_alloc_err = c_cdd_strdup("s2", &p_def->str_arr[1]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[17]));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[17], 0));
    parent_fields[17].unique_items = 0;

    parent_fields[19].unique_items = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 2));
    p_def->ptr_obj_arr[0] =
        (struct AdvChild *)C_CDD_CALLOC(1, sizeof(struct AdvChild));
    p_def->ptr_obj_arr[1] =
        (struct AdvChild *)C_CDD_CALLOC(1, sizeof(struct AdvChild));
    p_def->ptr_obj_arr[0]->id = 1;
    p_def->ptr_obj_arr[1]->id = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[19]));
    parent_fields[19].ref_name = "MissingType";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[19]));
    parent_fields[19].ref_name = "AdvChild";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[19], 0));
    parent_fields[19].unique_items = 0;

    parent_fields[13].unique_items = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_array_resize(p_def, &parent_fields[13], 1));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_validate_field(p_def, &parent_fields[13]));
    parent_fields[13].unique_items = 0;

    /* JSON, Merge Patch, Schema, Form, CLI, and JSON Patch edge cases
     */
    {
      char *j_str = NULL;
      void *j_obj = NULL;
      int dummy_obj = 0;
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json_object(NULL, parent_ti_p, p_def));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json_object(&dummy_obj, NULL, p_def));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json_object(&dummy_obj, parent_ti_p, NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_to_json(p_def, NULL, &j_str));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_to_json(p_def, parent_ti_p, NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{}", NULL, &j_obj));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_json("{}", parent_ti_p, NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_merge_patch(p_def, NULL, parent_ti_p, &j_str));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_merge_patch(p_def, p1_p, NULL, &j_str));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_merge_patch(p_def, p1_p, parent_ti_p, NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, NULL, "{}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p, NULL));

      /* wire_name == NULL, skip_serializing, skip_deserializing,
       * enum wire_name == NULL and MissingEnum in to_json & schema */
      parent_fields[1].skip_serializing = 1;
      parent_fields[1].skip_deserializing = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                                             "{\"u64\":1}"));
      parent_fields[0].wire_name = NULL;
      enum_vars[0].wire_name = NULL;
      enum_vars[1].skip = 1;
      p_def->eval = 10;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[16], 1));
      p_def->enum_arr[0] = 10;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_to_json(p_def, parent_ti_p, &j_str));
      C_CDD_FREE(j_str);

      parent_fields[9].ref_name = "MissingEnum";
      parent_fields[16].ref_name = "MissingEnum";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_to_json(p_def, parent_ti_p, &j_str));
      C_CDD_FREE(j_str);

      parent_fields[0].required = 1;
      parent_fields[1].required = 1;
      parent_fields[7].has_min = 1;
      parent_fields[7].exclusive_min = 1;
      parent_fields[7].has_max = 1;
      parent_fields[7].exclusive_max = 1;
      parent_fields[10].has_min_len = 0;
      parent_fields[10].has_max_len = 0;
      parent_fields[10].pattern = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_to_json_schema(parent_ti_p, &j_str));
      C_CDD_FREE(j_str);
      parent_fields[7].exclusive_min = 0;
      parent_fields[7].exclusive_max = 0;
      parent_fields[9].ref_name = "AdvEnum";
      parent_fields[16].ref_name = "AdvEnum";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_to_json_schema(parent_ti_p, &j_str));
      C_CDD_FREE(j_str);
      parent_fields[0].required = 0;
      parent_fields[1].required = 0;

      enum_vars[0].wire_name = "alpha";
      enum_vars[1].skip = 0;
      parent_fields[7].has_min = 0;
      parent_fields[7].has_max = 0;
      parent_fields[1].skip_serializing = 0;
      parent_fields[1].skip_deserializing = 0;

      /* Schema with no required fields */
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_to_json_schema(child_ti_p, &j_str));
      C_CDD_FREE(j_str);

      /* Merge patch with wire_name == NULL, skip, skip_serializing */
      parent_fields[2].skip = 1;
      parent_fields[3].skip_serializing = 1;
      p_def->i64 = 999;
      p1_p->i64 = 111;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_merge_patch(p1_p, p_def, parent_ti_p, &j_str));
      C_CDD_FREE(j_str);
      parent_fields[0].wire_name = "i64";
      parent_fields[2].skip = 0;
      parent_fields[3].skip_serializing = 0;

      /* apply_merge_patch with non-object for object field, and
       * multi-key where first key fails */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                              "{\"inline_child\":123}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                              "{\"i64\":\"bad\",\"u64\":2}"));

      /* deserialize_field_from_json edge cases:
       * - flattened pointer child when NULL and when already non-NULL
       * - required = 1 with default_val != NULL in from_json
       * - non-nullable optional pointer field with null in JSON
       * - non-nullable required pointer field with null in JSON
       * - opt_int and ptr_child already allocated before merge patch
       * - ptr_obj_arr with null when element is already NULL
       * - val_obj_arr with null element (invalid) */
      parent_fields[12].flatten = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                                             "{\"id\":88}"));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                                             "{\"id\":89}"));
      parent_fields[12].flatten = 0;

      parent_fields[0].required = 1;
      parent_fields[0].default_val = "0";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_from_json("{}", parent_ti_p, &j_obj));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
      C_CDD_FREE(j_obj);
      parent_fields[0].required = 0;
      parent_fields[0].default_val = "42";

      parent_fields[21].required = 0;
      parent_fields[21].is_nullable = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(
                                   p_def, parent_ti_p, "{\"opt_int\":null}"));
      parent_fields[21].required = 1;
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                              "{\"opt_int\":null}"));
      parent_fields[21].required = 0;
      parent_fields[21].is_nullable = 1;

      p_def->opt_int = (int *)C_CDD_CALLOC(1, sizeof(int));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(
                                   p_def, parent_ti_p,
                                   "{\"opt_int\":7,\"ptr_child\":{\"id\":9},"
                                   "\"ptr_obj_arr\":[null]}"));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                              "{\"ptr_child\":{\"id\":10}}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_merge_patch(p_def, parent_ti_p,
                                              "{\"val_obj_arr\":[null]}"));

      /* Form URL-encoded & CLI edge cases */
      parent_fields[0].wire_name = NULL;
      parent_fields[2].skip = 1;
      parent_fields[3].skip_serializing = 1;
      parent_fields[10].is_pointer = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_to_form_urlencoded(p_def, parent_ti_p, &j_str));
      C_CDD_FREE(j_str);
      parent_fields[0].wire_name = "i64";
      parent_fields[2].skip = 0;
      parent_fields[3].skip_serializing = 0;
      parent_fields[10].is_pointer = 1;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_from_form_urlencoded("", parent_ti_p, &j_obj));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
      C_CDD_FREE(j_obj);

      parent_fields[2].skip = 1;
      parent_fields[3].skip_deserializing = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_from_form_urlencoded(
                                   "barekey&i8=1&u8=1&bval=1&bval=false&trail",
                                   parent_ti_p, &j_obj));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
      C_CDD_FREE(j_obj);
      parent_fields[2].skip = 0;
      parent_fields[3].skip_deserializing = 0;

      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_form_urlencoded("i64=12x", parent_ti_p, &j_obj));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_reflect_from_form_urlencoded("num=1.5x", parent_ti_p, &j_obj));
      {
        char big_kv[450];
        memset(big_kv, 'k', 150);
        big_kv[150] = '=';
        memset(big_kv + 151, 'v', 280);
        big_kv[431] = '\0';
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_from_form_urlencoded(
                                     big_kv, parent_ti_p, &j_obj));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
        C_CDD_FREE(j_obj);
      }

      {
        const char *two_al[2] = {"lbl_alias", "lbl_alias2"};
        child_fields[2].aliases = two_al;
        child_fields[2].n_aliases = 2;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_apply_merge_patch(
                                     &p_def->inline_child, child_ti_p,
                                     "{\"lbl_alias\":\"hi\"}"));
        child_fields[2].aliases = child_aliases;
        child_fields[2].n_aliases = 1;
      }
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_from_cli(1, NULL, parent_ti_p, &j_obj));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_from_cli(0, NULL, parent_ti_p, &j_obj));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
      C_CDD_FREE(j_obj);
      {
        JSON_Value *jv_p = NULL;
        JSON_Object *jo_p = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string("{\"id\":77,\"ptr_child\":{\"id\":78}}",
                                        &jv_p));
        g_cdd_last_alloc_err = cdd_json_value_get_object(jv_p, &jo_p);
        parent_fields[12].flatten = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_from_json_object(jo_p, parent_ti_p, p_def));
        parent_fields[12].flatten = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_from_json_object(jo_p, parent_ti_p, p_def));
        g_cdd_last_alloc_err = cdd_json_value_free(jv_p);
      }
      {
        char big_cli[160];
        const char *cli_args[2];
        memset(big_cli, 'a', sizeof(big_cli) - 1);
        big_cli[0] = '-';
        big_cli[1] = '-';
        big_cli[140] = '=';
        big_cli[sizeof(big_cli) - 1] = '\0';
        cli_args[0] = NULL;
        cli_args[1] = big_cli;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_from_cli(2, cli_args, parent_ti_p, &j_obj));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
        C_CDD_FREE(j_obj);
        big_cli[140] = 'b';
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_from_cli(2, cli_args, parent_ti_p, &j_obj));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_cleanup(j_obj, parent_ti_p));
        C_CDD_FREE(j_obj);
      }

      /* JSON Patch edge cases */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, parent_ti_p, "bad"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, parent_ti_p, "{}"));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(p_def, parent_ti_p,
                                             "[{\"op\":\"add\"}]"));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_string(p_def, &parent_fields[10], NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"test\",\"path\":\"/str~0name~11\","
                    "\"value\":\"ok_s\"}]"));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"copy\",\"from\":\"/missing\","
                    "\"path\":\"/i16\"}]"));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_string(p_def, &parent_fields[10], "ok_s"));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_apply_json_patch(
                    p_def, parent_ti_p,
                    "[{\"op\":\"test\",\"path\":\"/str~0name~11\","
                    "\"value\":\"ok_s\"},{\"op\":\"copy\",\"from\":"
                    "\"/i64\",\"path\":\"/i16\"}]"));
    }

    /* Step-failure percolation sweeps across reflection modules */
    {
      int step;
      int vcnt;
      int eq_tmp = 0;
      unsigned int bw_tmp = 0U;
      FILE *fp_st = cdd_test_tmpfile_global();
      struct StructFields sf_st;
      struct FuncSignature fs_st;
      struct FuncParamReflection fp_param;
      char fn_st_name[16];
      ASSERT(fp_st != NULL);

      /* 1. Bitwidth expression parser + struct/func reflect emitters */
      for (step = 1; step <= 100; ++step) {
        g_cdd_step_fail = step;
        if (cdd_struct_eval_bitwidth_str(
                "((+1 + -2 + ~0 + 'a') * 2 / 1 % 7 << 1 >> 1) & 0xF ^ "
                "0b1 | 1",
                &bw_tmp) == CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;

      ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_st));
      ASSERT_EQ(CDD_C_SUCCESS,
                struct_fields_add(&sf_st, "bf1", "integer", NULL, NULL, "4"));
      ASSERT_EQ(CDD_C_SUCCESS, struct_field_add_alias(&sf_st.fields[0], "al1"));
      ASSERT_EQ(CDD_C_SUCCESS,
                struct_fields_add(&sf_st, "sub", "object",
                                  "#/components/schemas/AdvChild", "d", NULL));
      for (step = 1; step <= 40; ++step) {
        g_cdd_step_fail = step;
        if (write_struct_reflect_func(fp_st, "StepRefl", &sf_st, NULL) ==
            CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;
      g_cdd_last_alloc_err = struct_fields_free(&sf_st);

      memset(&fs_st, 0, sizeof(fs_st));
      memset(&fp_param, 0, sizeof(fp_param));
      CDD_STRCPY(fn_st_name, sizeof(fn_st_name), "step_fn");
      fs_st.name = fn_st_name;
      CDD_STRCPY(fs_st.return_type, sizeof(fs_st.return_type), "int");
      fs_st.doc = cdd_test_mut_str("doc");
      fs_st.route_method = cdd_test_mut_str("GET");
      fs_st.route_path = cdd_test_mut_str("/x");
      fs_st.summary = cdd_test_mut_str("sum");
      CDD_STRCPY(fp_param.name, sizeof(fp_param.name), "p1");
      CDD_STRCPY(fp_param.type, sizeof(fp_param.type), "int");
      fp_param.doc = cdd_test_mut_str("pdoc");
      fs_st.params = &fp_param;
      fs_st.n_params = 1;
      for (step = 1; step <= 25; ++step) {
        g_cdd_step_fail = step;
        if (write_func_reflect_func(fp_st, &fs_st, NULL) == CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;
      fclose(fp_st);

      /* 2. Scalar accessors, bitfield accessors, u64 > INT64_MAX */
      for (step = 1; step <= 10; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_get_int64(p_def, &parent_fields[0], &v_i64) ==
            CDD_C_SUCCESS)
          break;
      }
      {
        struct cdd_field_info bf_st;
        memset(&bf_st, 0, sizeof(bf_st));
        bf_st.name = "bf_st";
        bf_st.c_type = "unsigned int";
        bf_st.kind = CDD_FIELD_KIND_INTEGER;
        bf_st.bit_width = 32;
        bf_st.get_bitfield = test_bf_get;
        for (step = 1; step <= 10; ++step) {
          g_cdd_step_fail = step;
          if (cdd_reflect_get_int64(p_def, &bf_st, &v_i64) == CDD_C_SUCCESS)
            break;
        }
        g_cdd_step_fail = 0;
      }
      for (step = 1; step <= 10; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_set_int64(p_def, &parent_fields[0], 999) ==
            CDD_C_SUCCESS)
          break;
      }
      for (step = 1; step <= 10; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_get_uint64(p_def, &parent_fields[1], &v_u64) ==
            CDD_C_SUCCESS)
          break;
      }
      for (step = 1; step <= 10; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_set_uint64(p_def, &parent_fields[1],
                                   ((uint64_t)1U << 63) + 5U) == CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_uint64(p_def, &parent_fields[1], 10U));
      for (step = 1; step <= 10; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_get_double(p_def, &parent_fields[7], &v_dbl) ==
            CDD_C_SUCCESS)
          break;
      }
      for (step = 1; step <= 10; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_set_double(p_def, &parent_fields[7], 2.5) ==
            CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;

      /* Ensure ptr_child, val_obj_arr, and ptr_obj_arr are populated
       * and ref_name is "AdvChild" on p_def for deep visitor, cleanup,
       * array shrink, and validation step-failure sweeps */
      parent_fields[11].ref_name = "AdvChild";
      parent_fields[12].ref_name = "AdvChild";
      parent_fields[18].ref_name = "AdvChild";
      parent_fields[19].ref_name = "AdvChild";
      if (!p_def->ptr_child) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_default(
                                     child_ti_p, (void **)&p_def->ptr_child));
        p_def->ptr_child->id = 555;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 2));
      p_def->val_obj_arr[0].id = 311;
      p_def->val_obj_arr[1].id = 312;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[19], 2));
      if (!p_def->ptr_obj_arr[0]) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_default(child_ti_p,
                                             (void **)&p_def->ptr_obj_arr[0]));
        p_def->ptr_obj_arr[0]->id = 411;
      }
      if (!p_def->ptr_obj_arr[1]) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_struct_default(child_ti_p,
                                             (void **)&p_def->ptr_obj_arr[1]));
        p_def->ptr_obj_arr[1]->id = 412;
      }

      /* 3. Deep visitors */
      child_fields[0].kind = CDD_FIELD_KIND_OBJECT;
      child_fields[0].ref_name = "MissingNested";
      for (step = 1; step <= 250; ++step) {
        vcnt = 0;
        g_cdd_step_fail = step;
        g_cdd_last_alloc_err = cdd_reflect_visit_deep(
            p_def, parent_ti_p, test_reflect_visitor_cb, &vcnt);
        if (g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
      }
      for (step = 1; step <= 250; ++step) {
        vcnt = 0;
        g_cdd_step_fail = step;
        g_cdd_last_alloc_err = cdd_reflect_visit_deep_mut(
            p_def, parent_ti_p, test_reflect_mut_visitor_cb, &vcnt);
        if (g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
      }
      g_cdd_step_fail = 0;
      child_fields[0].kind = CDD_FIELD_KIND_INTEGER;
      child_fields[0].ref_name = NULL;

      /* 4. Lifecycle: default, deepcopy, eq, cleanup, array shrink */
      parent_fields[7].default_val = "1.5";
      parent_fields[8].default_val = "true";
      parent_fields[9].default_val = "ADV_V1";
      for (step = 1; step <= 60; ++step) {
        void *d_tmp = NULL;
        g_cdd_step_fail = step;
        if (cdd_reflect_struct_default(parent_ti_p, &d_tmp) == CDD_C_SUCCESS) {
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_reflect_struct_cleanup(d_tmp, parent_ti_p));
          C_CDD_FREE(d_tmp);
          break;
        }
      }
      g_cdd_step_fail = 0;
      parent_fields[7].default_val = NULL;
      parent_fields[8].default_val = NULL;
      parent_fields[9].default_val = NULL;

      {
        int sc_val = 42;
        C_CDD_FREE(p_def->opt_int);
        p_def->opt_int = &sc_val;
        for (step = 1; step <= 120; ++step) {
          void *c_tmp = NULL;
          g_cdd_step_fail = step;
          if (cdd_reflect_struct_deepcopy(p_def, &c_tmp, parent_ti_p) ==
              CDD_C_SUCCESS) {
            g_cdd_step_fail = 0;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_struct_cleanup(c_tmp, parent_ti_p));
            C_CDD_FREE(c_tmp);
            break;
          }
        }
        g_cdd_step_fail = 0;
        p_def->opt_int = NULL;
      }

      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_copy, parent_ti_p));
      C_CDD_FREE(p_copy);
      p_copy = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(
                                   p_def, (void **)&p_copy, parent_ti_p));
      for (step = 1; step <= 140; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_struct_eq(p_def, p_copy, parent_ti_p, &eq_tmp) ==
            CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;

      /* Cleanup + shrunk array elements + child object failure sweeps
       */
      child_fields[0].kind = CDD_FIELD_KIND_OBJECT;
      child_fields[0].ref_name = "MissingNested";
      for (step = 1; step <= 100; ++step) {
        struct AdvParent *p_cln = NULL;
        cdd_c_error_t rc_cln;
        child_fields[0].kind = CDD_FIELD_KIND_INTEGER;
        child_fields[0].ref_name = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(
                                     p_def, (void **)&p_cln, parent_ti_p));
        child_fields[0].kind = CDD_FIELD_KIND_OBJECT;
        child_fields[0].ref_name = "MissingNested";
        g_cdd_step_fail = step;
        rc_cln = cdd_reflect_struct_cleanup(p_cln, parent_ti_p);
        if (g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          C_CDD_FREE(p_cln);
          break;
        }
        g_cdd_step_fail = 0;
        if (rc_cln != CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_reflect_struct_cleanup(p_cln, parent_ti_p));
        }
        C_CDD_FREE(p_cln);
      }
      /* Also test val_obj_arr deepcopy failure when child_fields[0]
       * is an unregistered object ref */
      {
        void *c_bad = NULL;
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_reflect_struct_deepcopy(p_def, &c_bad, parent_ti_p));
      }

      /* Also test array shrink failure on val_obj_arr and ptr_obj_arr
       */
      for (step = 1; step <= 60; ++step) {
        struct AdvParent *p_sh = NULL;
        int done_sh = 0;
        child_fields[0].kind = CDD_FIELD_KIND_INTEGER;
        child_fields[0].ref_name = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(
                                     p_def, (void **)&p_sh, parent_ti_p));
        child_fields[0].kind = CDD_FIELD_KIND_OBJECT;
        child_fields[0].ref_name = "MissingNested";
        g_cdd_step_fail = step;
        g_cdd_last_alloc_err =
            cdd_reflect_array_resize(p_sh, &parent_fields[18], 1);
        if (g_cdd_step_fail > 0)
          done_sh = 1;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_sh, parent_ti_p));
        C_CDD_FREE(p_sh);
        if (done_sh)
          break;
      }
      for (step = 1; step <= 60; ++step) {
        struct AdvParent *p_sh = NULL;
        int done_sh = 0;
        child_fields[0].kind = CDD_FIELD_KIND_INTEGER;
        child_fields[0].ref_name = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_deepcopy(
                                     p_def, (void **)&p_sh, parent_ti_p));
        child_fields[0].kind = CDD_FIELD_KIND_OBJECT;
        child_fields[0].ref_name = "MissingNested";
        g_cdd_step_fail = step;
        g_cdd_last_alloc_err =
            cdd_reflect_array_resize(p_sh, &parent_fields[19], 1);
        if (g_cdd_step_fail > 0)
          done_sh = 1;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_sh, parent_ti_p));
        C_CDD_FREE(p_sh);
        if (done_sh)
          break;
      }

      /* Also test fixed_array_len cleanup failure */
      {
        struct FixedObjWrap {
          struct AdvChild items[1];
        } fw;
        struct cdd_field_info fw_f;
        struct cdd_type_info fw_ti;
        memset(&fw, 0, sizeof(fw));
        memset(&fw_f, 0, sizeof(fw_f));
        memset(&fw_ti, 0, sizeof(fw_ti));
        fw_f.name = "items";
        fw_f.kind = CDD_FIELD_KIND_ARRAY;
        fw_f.fixed_array_len = 1;
        fw_f.elem_kind = CDD_FIELD_KIND_OBJECT;
        fw_f.elem_size = sizeof(struct AdvChild);
        fw_f.ref_name = "AdvChild";
        fw_f.size = sizeof(fw.items);
        fw_ti.name = "FixedObjWrap";
        fw_ti.size = sizeof(fw);
        fw_ti.fields = &fw_f;
        fw_ti.n_fields = 1;
        for (step = 1; step <= 25; ++step) {
          g_cdd_step_fail = step;
          g_cdd_last_alloc_err = cdd_reflect_struct_cleanup(&fw, &fw_ti);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;
      }
      child_fields[0].kind = CDD_FIELD_KIND_INTEGER;
      child_fields[0].ref_name = NULL;

      /* 5. Regex & validation step-fail sweeps */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_string(p_def, &parent_fields[10], "ababcd"));
      parent_fields[10].pattern = "^(ab)+c*d$";
      for (step = 1; step <= 40; ++step) {
        g_cdd_step_fail = step;
        if (cdd_reflect_validate_field(p_def, &parent_fields[10]) ==
            CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_set_string(p_def, &parent_fields[10], "ok_s"));
      parent_fields[18].unique_items = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 2));
      p_def->val_obj_arr[1].id = 312;
      parent_fields[10].pattern = "^[a-z_0-9]+$";
      for (step = 1; step <= 400; ++step) {
        g_cdd_step_fail = step;
        g_cdd_last_alloc_err = cdd_reflect_validate(p_def, parent_ti_p);
        if (g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
      }
      g_cdd_step_fail = 0;
      parent_fields[18].unique_items = 0;
      parent_fields[10].pattern = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_reflect_array_resize(p_def, &parent_fields[18], 1));

      /* 6. JSON / Merge Patch / Schema / Form / CLI / RFC6902 OOM &
       * step-fail sweeps */
      {
        char *full_json = NULL;
        char *out_s = NULL;
        void *out_o = NULL;
        int jo;
        static const char *const jp_ops1 =
            "[{\"op\":\"replace\",\"path\":\"/i64\",\"value\":9},"
            "{\"op\":\"replace\",\"path\":\"/num\",\"value\":2.5},"
            "{\"op\":\"replace\",\"path\":\"/bval\",\"value\":true},"
            "{\"op\":\"replace\",\"path\":\"/str~0name~11\","
            "\"value\":\"abc\"},"
            "{\"op\":\"test\",\"path\":\"/i64\",\"value\":9},"
            "{\"op\":\"test\",\"path\":\"/str~0name~11\","
            "\"value\":\"abc\"}]";
        static const char *const jp_ops2 =
            "[{\"op\":\"copy\",\"from\":\"/i64\",\"path\":\"/i16\"},"
            "{\"op\":\"copy\",\"from\":\"/str~0name~11\","
            "\"path\":\"/inline_child/label\"},"
            "{\"op\":\"move\",\"from\":\"/inline_child/label\","
            "\"path\":\"/str~0name~11\"},"
            "{\"op\":\"move\",\"from\":\"/i16\",\"path\":\"/i64\"},"
            "{\"op\":\"remove\",\"path\":\"/inline_child/label\"}]";
        const char *cli_av[4];
        cli_av[0] = "--i64=12";
        cli_av[1] = "--str~name/1";
        cli_av[2] = "hello";
        cli_av[3] = "--bval";

        /* Ensure p_def has non-empty arrays, null & non-null elements,
         * and differs from p1_p on every field for merge_patch */
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_array_resize(p_def, &parent_fields[13], 1));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_array_resize(p_def, &parent_fields[14], 1));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_array_resize(p_def, &parent_fields[15], 1));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_array_resize(p_def, &parent_fields[16], 2));
        p_def->enum_arr[0] = 10;
        p_def->enum_arr[1] = 999;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_array_resize(p_def, &parent_fields[17], 2));
        C_CDD_FREE(p_def->str_arr[0]);
        g_cdd_last_alloc_err = c_cdd_strdup("s0", &p_def->str_arr[0]);
        C_CDD_FREE(p_def->str_arr[1]);
        p_def->str_arr[1] = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_array_resize(p_def, &parent_fields[19], 2));
        if (!p_def->ptr_obj_arr[0]) {
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_reflect_struct_default(
                        child_ti_p, (void **)&p_def->ptr_obj_arr[0]));
        }
        if (p_def->ptr_obj_arr[1]) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(
                                       p_def->ptr_obj_arr[1], child_ti_p));
          C_CDD_FREE(p_def->ptr_obj_arr[1]);
          p_def->ptr_obj_arr[1] = NULL;
        }
        if (!p_def->opt_int) {
          p_def->opt_int = (int *)C_CDD_CALLOC(1, sizeof(int));
          *p_def->opt_int = 7;
        }
        p_def->inline_child.id = 8888;
        p1_p->inline_child.id = 1111;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_reflect_to_json(p_def, parent_ti_p, &full_json));

        /* JSON allocator OOM across full parent_ti */
        ASSERT_EQ(JSONSuccess,
                  json_set_allocation_functions(reflect_json_oom_malloc, free));
        parent_fields[0].required = 1;
        for (jo = 0; jo <= 300; ++jo) {
          g_reflect_json_alloc_fail = jo;
          if (cdd_reflect_to_json(p_def, parent_ti_p, &out_s) == CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          g_reflect_json_alloc_fail = jo;
          if (cdd_reflect_merge_patch(p1_p, p_def, parent_ti_p, &out_s) ==
              CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          g_reflect_json_alloc_fail = jo;
          if (cdd_reflect_merge_patch(p_def, p1_p, parent_ti_p, &out_s) ==
              CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          g_reflect_json_alloc_fail = jo;
          if (cdd_reflect_to_json_schema(parent_ti_p, &out_s) == CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
        }
        parent_fields[0].required = 0;
        g_reflect_json_alloc_fail = -1;
        ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));

        /* Step-fail across to_json, from_json, merge_patch, schema */
        for (step = 1; step <= 600; ++step) {
          g_cdd_step_fail = step;
          if (cdd_reflect_to_json(p_def, parent_ti_p, &out_s) == CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        for (step = 1; step <= 600; ++step) {
          int rem = 0;
          g_cdd_step_fail = step;
          if (cdd_reflect_from_json(full_json, parent_ti_p, &out_o) ==
              CDD_C_SUCCESS) {
            rem = g_cdd_step_fail;
            g_cdd_step_fail = 0;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_struct_cleanup(out_o, parent_ti_p));
            C_CDD_FREE(out_o);
            if (rem > 0)
              break;
          } else if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        /* Also test numeric enum + de_wire_name + aliases + union in
         * from_json step-fail */
        parent_fields[0].de_wire_name = "de_i64";
        {
          const char *als[1] = {"al_i16"};
          parent_fields[1].aliases = als;
          parent_fields[1].n_aliases = 1;
          for (step = 1; step <= 160; ++step) {
            int rem = 0;
            g_cdd_step_fail = step;
            if (cdd_reflect_from_json("{\"de_i64\":1,\"al_i16\":2,\"eval\":20,"
                                      "\"enum_arr\":[20],\"ptr_child\":null}",
                                      parent_ti_p, &out_o) == CDD_C_SUCCESS) {
              rem = g_cdd_step_fail;
              g_cdd_step_fail = 0;
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_reflect_struct_cleanup(out_o, parent_ti_p));
              C_CDD_FREE(out_o);
              if (rem > 0)
                break;
            } else if (g_cdd_step_fail > 0) {
              g_cdd_step_fail = 0;
              break;
            }
          }
          g_cdd_step_fail = 0;
          parent_fields[0].de_wire_name = NULL;
          parent_fields[1].aliases = NULL;
          parent_fields[1].n_aliases = 0;
        }

        for (step = 1; step <= 40; ++step) {
          int rem = 0;
          g_cdd_step_fail = step;
          if (cdd_reflect_from_json("{\"str_branch\":\"u\"}", union_ti_p,
                                    &out_o) == CDD_C_SUCCESS) {
            rem = g_cdd_step_fail;
            g_cdd_step_fail = 0;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_struct_cleanup(out_o, union_ti_p));
            C_CDD_FREE(out_o);
            if (rem > 0)
              break;
          } else if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        for (step = 1; step <= 600; ++step) {
          g_cdd_step_fail = step;
          if (cdd_reflect_merge_patch(p1_p, p_def, parent_ti_p, &out_s) ==
              CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        for (step = 1; step <= 250; ++step) {
          if (!p_copy->ptr_obj_arr || p_copy->n_ptr_obj_arr < 1) {
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_array_resize(p_copy, &parent_fields[19], 1));
          }
          if (!p_copy->ptr_obj_arr[0]) {
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_struct_default(
                          child_ti_p, (void **)&p_copy->ptr_obj_arr[0]));
          }
          g_cdd_step_fail = step;
          g_cdd_last_alloc_err = cdd_reflect_apply_merge_patch(
              p_copy, parent_ti_p,
              "{\"i64\":5,\"inline_child\":{\"id\":2},"
              "\"ptr_child\":{\"id\":3},\"ptr_obj_arr\":[null]}");
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        parent_fields[0].required = 1;
        for (step = 1; step <= 250; ++step) {
          g_cdd_step_fail = step;
          if (cdd_reflect_to_json_schema(parent_ti_p, &out_s) == CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        parent_fields[0].required = 0;
        g_cdd_step_fail = 0;

        for (step = 1; step <= 200; ++step) {
          g_cdd_step_fail = step;
          if (cdd_reflect_to_form_urlencoded(p_def, parent_ti_p, &out_s) ==
              CDD_C_SUCCESS)
            C_CDD_FREE(out_s);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        for (step = 1; step <= 200; ++step) {
          int rem = 0;
          g_cdd_step_fail = step;
          if (cdd_reflect_from_form_urlencoded("i64=1&num=2.5&str~name/1=hi",
                                               parent_ti_p,
                                               &out_o) == CDD_C_SUCCESS) {
            rem = g_cdd_step_fail;
            g_cdd_step_fail = 0;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_struct_cleanup(out_o, parent_ti_p));
            C_CDD_FREE(out_o);
            if (rem > 0)
              break;
          } else if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        for (step = 1; step <= 200; ++step) {
          int rem = 0;
          g_cdd_step_fail = step;
          if (cdd_reflect_from_cli(4, cli_av, parent_ti_p, &out_o) ==
              CDD_C_SUCCESS) {
            rem = g_cdd_step_fail;
            g_cdd_step_fail = 0;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_reflect_struct_cleanup(out_o, parent_ti_p));
            C_CDD_FREE(out_o);
            if (rem > 0)
              break;
          } else if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        for (step = 1; step <= 300; ++step) {
          g_cdd_step_fail = step;
          g_cdd_last_alloc_err =
              cdd_reflect_apply_json_patch(p_copy, parent_ti_p, jp_ops1);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;
        for (step = 1; step <= 300; ++step) {
          g_cdd_last_alloc_err = cdd_reflect_set_string_by_path(
              p_copy, parent_ti_p, "/str~0name~11", "abc");
          g_cdd_step_fail = step;
          g_cdd_last_alloc_err =
              cdd_reflect_apply_json_patch(p_copy, parent_ti_p, jp_ops2);
          if (g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
        }
        g_cdd_step_fail = 0;

        C_CDD_FREE(full_json);
      }
    }
  }

  ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p1_p, parent_ti_p));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_def, parent_ti_p));
  C_CDD_FREE(p_def);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_struct_cleanup(p_copy, parent_ti_p));
  C_CDD_FREE(p_copy);
  g_reflect_edges_st.p_def = NULL;
  g_reflect_edges_st.p_copy = NULL;
  g_reflect_edges_st.inited = 0;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_clear_registry());
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_STRUCT_REFLECT_EDGES_P3_H */
