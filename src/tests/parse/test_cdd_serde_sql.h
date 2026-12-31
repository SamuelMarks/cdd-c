/**
 * @file test_cdd_serde_sql.h
 * @brief Comprehensive unit and OOM tests for SQL reflection metadata,
 * `@cdd sql(...)` / `@cdd sql_query(...)` directive parsing and formatting,
 * header struct/prototype inspection, reflection emission, and SQL RTTI
 * registry.
 *
 * @author Samuel Marks
 */

#ifndef TEST_CDD_SERDE_SQL_H
#define TEST_CDD_SERDE_SQL_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include <greatest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_cdd/memory.h"
#include "c_cdd/reflect.h"
#include "c_cdd/sql_meta.h"
#include "cdd_test_helpers/cdd_helpers.h"
#include "classes/emit/struct.h"
#include "classes/parse/cdd_serde.h"
#include "classes/parse/inspector.h"
#include "functions/parse/fs.h"
/* clang-format on */

/**
 * @brief Tests `cdd_sql_cascade_from_str` and `cdd_sql_cascade_to_str`.
 * @return Greatest test result.
 */
TEST test_sql_cascade_conversions(void) {
  enum CddSqlCascadeRule rule;
  const char *str_out;

  rule = CDD_SQL_CASCADE_NONE;
  str_out = NULL;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_cascade_from_str(NULL, &rule));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_cascade_from_str("CASCADE", NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_cascade_from_str("BOGUS", &rule));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("cascade", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_DELETE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("SET NULL", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_SET_NULL, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("set_null", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_SET_NULL, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("RESTRICT", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_RESTRICT, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("NO ACTION", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_NO_ACTION, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("no_action", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_NO_ACTION, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("NONE", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_NONE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_cascade_from_str("", &rule));
  ASSERT_EQ(CDD_SQL_CASCADE_NONE, rule);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_cascade_to_str(CDD_SQL_CASCADE_DELETE, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_cascade_to_str((enum CddSqlCascadeRule)99, &str_out));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_cascade_to_str(CDD_SQL_CASCADE_NONE, &str_out));
  ASSERT_STR_EQ("NONE", str_out);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_cascade_to_str(CDD_SQL_CASCADE_DELETE, &str_out));
  ASSERT_STR_EQ("CASCADE", str_out);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_cascade_to_str(CDD_SQL_CASCADE_SET_NULL, &str_out));
  ASSERT_STR_EQ("SET NULL", str_out);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_cascade_to_str(CDD_SQL_CASCADE_RESTRICT, &str_out));
  ASSERT_STR_EQ("RESTRICT", str_out);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_cascade_to_str(CDD_SQL_CASCADE_NO_ACTION, &str_out));
  ASSERT_STR_EQ("NO ACTION", str_out);

  PASS();
}

/**
 * @brief Tests lifecycle and OOM branches of SQL attribute structs.
 * @return Greatest test result.
 */
TEST test_sql_attr_lifecycle_and_oom(void) {
  struct cdd_sql_table_attr ta;
  struct cdd_sql_table_attr tb;
  struct cdd_sql_column_attr ca;
  struct cdd_sql_column_attr cb;
  struct cdd_sql_query_attr qa;
  struct cdd_sql_query_attr qb;
  cdd_c_error_t rc;

  memset(&ta, 0, sizeof(ta));
  memset(&tb, 0, sizeof(tb));
  memset(&ca, 0, sizeof(ca));
  memset(&cb, 0, sizeof(cb));
  memset(&qa, 0, sizeof(qa));
  memset(&qb, 0, sizeof(qb));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_sql_table_attr_init(NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_free(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_table_attr_deepcopy(NULL, &tb));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_table_attr_deepcopy(&ta, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_table_attr_add_index(NULL, "i", "c", 0));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_sql_column_attr_init(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_column_attr_deepcopy(NULL, &cb));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_column_attr_deepcopy(&ca, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_sql_query_attr_init(NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_free(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_query_attr_deepcopy(NULL, &qb));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_query_attr_deepcopy(&qa, NULL));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_init(&ta));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_table_attr_add_index(&ta, "idx", NULL, 0));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_sql_table_attr_add_index(&ta, "idx", "", 0));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_table_attr_add_index(&ta, "idx_email", "email", 1));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_table_attr_add_index(&ta, NULL, "created_at", 0));
  ASSERT_EQ(2U, ta.n_indexes);

  g_cdd_alloc_fail = 1;
  rc = cdd_sql_table_attr_add_index(&ta, "idx_oom", "id", 0);
  g_cdd_alloc_fail = 0;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);

  g_cdd_alloc_fail = 1;
  rc = cdd_sql_table_attr_deepcopy(&ta, &tb);
  g_cdd_alloc_fail = 0;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_deepcopy(&ta, &tb));
  ASSERT_EQ(2U, tb.n_indexes);
  ASSERT_STR_EQ("idx_email", tb.indexes[0].name);
  ASSERT_STR_EQ("email", tb.indexes[0].columns_csv);
  ASSERT_EQ(1, tb.indexes[0].is_unique);
  ASSERT_STR_EQ("", tb.indexes[1].name);
  ASSERT_STR_EQ("created_at", tb.indexes[1].columns_csv);
  ASSERT_EQ(0, tb.indexes[1].is_unique);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_free(&ta));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_free(&tb));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_column_attr_init(&ca));
  ca.is_pk = 1;
  ca.length = 64;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_column_attr_deepcopy(&ca, &cb));
  ASSERT_EQ(1, cb.is_pk);
  ASSERT_EQ(64, cb.length);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_init(&qa));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_deepcopy(&qa, &qb));
  ASSERT(qb.sql_text == NULL);
  qa.sql_text = C_CDD_STRDUP("SELECT 1");
  ASSERT(qa.sql_text != NULL);

  g_cdd_alloc_fail = 1;
  rc = cdd_sql_query_attr_deepcopy(&qa, &qb);
  g_cdd_alloc_fail = 0;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_deepcopy(&qa, &qb));
  ASSERT_STR_EQ("SELECT 1", qb.sql_text);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_free(&qa));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_free(&qb));

  PASS();
}

/**
 * @brief Tests container and field `@cdd sql(...)` parsing, roundtrip
 * formatting, and malformed syntax error branches.
 * @return Greatest test result.
 */
TEST test_sql_container_and_field_parse_and_format(void) {
  struct StructFields sf;
  struct StructFields sf_rt;
  struct StructField fld;
  struct StructField fld_rt;
  char cmt_buf[1024];
  char tiny_buf[20];
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_sql_container_attr("/* @cdd sql(view) */", NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_sql_field_attr("/* @cdd sql(pk) */", NULL));

  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_container_attr(NULL, &sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_container_attr("", &sf));
  ASSERT(sf.sql_attr == NULL);

  rc = cdd_serde_parse_container_comment(
      "/* @cdd rename_all = \"snake_case\" */\n"
      "/* @cdd sql(table = \"app_users\", schema = \"core\", "
      "pk = \"org_id,user_id\", "
      "fk = \"org_id,dept_id->depts(org_id,id)\", on_delete = \"CASCADE\", "
      "on_update = \"RESTRICT\", "
      "index = \"idx_usr_email(email)\", index = \"created_at\", "
      "unique = \"uq_usr_handle(handle)\", check = \"age >= 0\") */",
      &sf);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0, sf.is_cli_command);
  ASSERT(sf.sql_attr != NULL);
  ASSERT_EQ(1, sf.sql_attr->has_sql_attr);
  ASSERT_STR_EQ("app_users", sf.sql_attr->table_name);
  ASSERT_STR_EQ("core", sf.sql_attr->schema_name);
  ASSERT_STR_EQ("org_id,user_id", sf.sql_attr->composite_pk_csv);
  ASSERT_STR_EQ("org_id,dept_id", sf.sql_attr->fk_columns_csv);
  ASSERT_STR_EQ("depts", sf.sql_attr->fk_ref_table);
  ASSERT_STR_EQ("org_id,id", sf.sql_attr->fk_ref_columns_csv);
  ASSERT_EQ(CDD_SQL_CASCADE_DELETE, sf.sql_attr->fk_on_delete);
  ASSERT_EQ(CDD_SQL_CASCADE_RESTRICT, sf.sql_attr->fk_on_update);
  ASSERT_EQ(3U, sf.sql_attr->n_indexes);
  ASSERT_STR_EQ("idx_usr_email", sf.sql_attr->indexes[0].name);
  ASSERT_STR_EQ("email", sf.sql_attr->indexes[0].columns_csv);
  ASSERT_EQ(0, sf.sql_attr->indexes[0].is_unique);
  ASSERT_STR_EQ("", sf.sql_attr->indexes[1].name);
  ASSERT_STR_EQ("created_at", sf.sql_attr->indexes[1].columns_csv);
  ASSERT_STR_EQ("uq_usr_handle", sf.sql_attr->indexes[2].name);
  ASSERT_EQ(1, sf.sql_attr->indexes[2].is_unique);
  ASSERT_STR_EQ("age >= 0", sf.sql_attr->check_expr);

  /* Format container comment & roundtrip parse */
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_serde_format_sql_container_comment(NULL, cmt_buf, sizeof(cmt_buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_container_comment(sf.sql_attr, NULL, 100));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_container_comment(sf.sql_attr, tiny_buf, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_container_comment(sf.sql_attr, tiny_buf,
                                                   sizeof(tiny_buf)));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_container_comment(
                               sf.sql_attr, cmt_buf, sizeof(cmt_buf)));
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_rt));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_container_attr(cmt_buf, &sf_rt));
  ASSERT(sf_rt.sql_attr != NULL);
  ASSERT_STR_EQ("app_users", sf_rt.sql_attr->table_name);
  ASSERT_STR_EQ("core", sf_rt.sql_attr->schema_name);
  ASSERT_STR_EQ("org_id,user_id", sf_rt.sql_attr->composite_pk_csv);
  ASSERT_STR_EQ("depts", sf_rt.sql_attr->fk_ref_table);
  ASSERT_EQ(3U, sf_rt.sql_attr->n_indexes);
  ASSERT_STR_EQ("age >= 0", sf_rt.sql_attr->check_expr);
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf_rt));

  /* Also test C23 attribute syntax [[cdd::sql(...)]] + view + view_sql */
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_rt));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_container_attr(
                               "/* [[cdd::sql(name = \"v_active\", view, "
                               "view_sql = \"SELECT id FROM app_users\")]] */",
                               &sf_rt));
  ASSERT_EQ(1, sf_rt.sql_attr->is_view);
  ASSERT_STR_EQ("v_active", sf_rt.sql_attr->table_name);
  ASSERT_STR_EQ("SELECT id FROM app_users", sf_rt.sql_attr->view_sql);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_container_comment(
                               sf_rt.sql_attr, cmt_buf, sizeof(cmt_buf)));
  ASSERT(strstr(cmt_buf, "view_sql = \"SELECT id FROM app_users\"") != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf_rt));

  /* Malformed container SQL comments */
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(table = \"x\" */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_container_attr("/* @cdd sql = 1 */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(bogus = 1) */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(bogus_flag) */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(index = \"idx()\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(fk = \"bad_fk\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_container_attr(
                "/* @cdd sql(on_delete = \"NOPE\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_container_attr(
                "/* @cdd sql(on_update = \"NOPE\") */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf));

  /* Field SQL parsing & formatting */
  memset(&fld, 0, sizeof(fld));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_field_attr(NULL, &fld));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_field_attr("", &fld));
  rc = cdd_serde_parse_field_comment(
      "/* @cdd sql(column = \"amount\", type = \"DECIMAL\", precision = 18, "
      "scale = 4, primary_key, auto_increment, not_null, unique, "
      "default = \"0.0000\", fk = \"ledgers(id)\", on_delete = \"SET NULL\", "
      "on_update = \"NO ACTION\", check = \"amount >= 0\", ccsid = 37, "
      "for_bit_data, secure) */",
      &fld);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(fld.sql_attr != NULL);
  ASSERT_STR_EQ("amount", fld.sql_attr->column_name);
  ASSERT_STR_EQ("DECIMAL", fld.sql_attr->sql_type);
  ASSERT_EQ(1, fld.sql_attr->has_length);
  ASSERT_EQ(18, fld.sql_attr->length);
  ASSERT_EQ(1, fld.sql_attr->has_scale);
  ASSERT_EQ(4, fld.sql_attr->scale);
  ASSERT_EQ(1, fld.sql_attr->is_pk);
  ASSERT_EQ(1, fld.sql_attr->is_auto_increment);
  ASSERT_EQ(1, fld.sql_attr->has_nullability);
  ASSERT_EQ(1, fld.sql_attr->is_not_null);
  ASSERT_EQ(1, fld.sql_attr->is_unique);
  ASSERT_EQ(1, fld.sql_attr->has_default);
  ASSERT_STR_EQ("0.0000", fld.sql_attr->default_expr);
  ASSERT_STR_EQ("ledgers", fld.sql_attr->fk_table);
  ASSERT_STR_EQ("id", fld.sql_attr->fk_column);
  ASSERT_EQ(CDD_SQL_CASCADE_SET_NULL, fld.sql_attr->on_delete);
  ASSERT_EQ(CDD_SQL_CASCADE_NO_ACTION, fld.sql_attr->on_update);
  ASSERT_STR_EQ("amount >= 0", fld.sql_attr->check_expr);
  ASSERT_EQ(37U, (unsigned int)fld.sql_attr->ccsid);
  ASSERT_EQ(1, fld.sql_attr->is_for_bit_data);
  ASSERT_EQ(1, fld.sql_attr->is_secure);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_field_comment(NULL, cmt_buf, sizeof(cmt_buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_field_comment(fld.sql_attr, tiny_buf,
                                               sizeof(tiny_buf)));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_field_comment(
                               fld.sql_attr, cmt_buf, sizeof(cmt_buf)));
  memset(&fld_rt, 0, sizeof(fld_rt));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_field_attr(cmt_buf, &fld_rt));
  ASSERT(fld_rt.sql_attr != NULL);
  ASSERT_STR_EQ("amount", fld_rt.sql_attr->column_name);
  ASSERT_EQ(18, fld_rt.sql_attr->length);
  ASSERT_EQ(4, fld_rt.sql_attr->scale);
  ASSERT_EQ(37U, (unsigned int)fld_rt.sql_attr->ccsid);
  ASSERT_STR_EQ("ledgers", fld_rt.sql_attr->fk_table);
  ASSERT_STR_EQ("id", fld_rt.sql_attr->fk_column);
  ASSERT_EQ(CDD_C_SUCCESS, struct_field_contents_free(&fld_rt));

  /* Key=bool & dot/table-only FK forms & malformed field errors */
  memset(&fld_rt, 0, sizeof(fld_rt));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_sql_field_attr(
                "/* #[cdd::sql(name = \" parent_id \", length = 16, "
                "pk = false, identity = true, nullable = true, "
                "unique = false, for_bit_data = false, secure = false, "
                "fk = \"orgs.id\")] */",
                &fld_rt));
  ASSERT_EQ(0, fld_rt.sql_attr->is_pk);
  ASSERT_EQ(1, fld_rt.sql_attr->is_auto_increment);
  ASSERT_EQ(1, fld_rt.sql_attr->has_nullability);
  ASSERT_EQ(0, fld_rt.sql_attr->is_not_null);
  ASSERT_STR_EQ("orgs", fld_rt.sql_attr->fk_table);
  ASSERT_STR_EQ("id", fld_rt.sql_attr->fk_column);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_field_attr(
                               "/* @sql(nullable, fk = \"orgs\") */", &fld_rt));
  ASSERT_STR_EQ("orgs", fld_rt.sql_attr->fk_table);
  ASSERT_STR_EQ("", fld_rt.sql_attr->fk_column);

  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(length = abc) */", &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(length = -5) */", &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(scale = -1) */", &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(ccsid = 99999) */", &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(fk = \".bad\") */", &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_field_attr("/* @cdd sql(on_delete = \"X\") */",
                                           &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_field_attr("/* @cdd sql(on_update = \"X\") */",
                                           &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(unknown_k = 1) */", &fld_rt));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(unknown_flag) */", &fld_rt));

  ASSERT_EQ(CDD_C_SUCCESS, struct_field_contents_free(&fld));
  ASSERT_EQ(CDD_C_SUCCESS, struct_field_contents_free(&fld_rt));
  PASS();
}

/**
 * @brief Tests `@cdd sql_query(...)`, `c_inspector_scan_file_types`,
 * `c_inspector_extract_prototypes`, `write_struct_reflect_func`, and runtime
 * SQL RTTI registry + OOM sweeps.
 * @return Greatest test result.
 */
TEST test_sql_query_inspector_reflect_and_registry(void) {
  const char *hdr_path = cdd_test_mut_str("test_orm_sql_models.h");
  static const char *const k_hdr_chunks[] = {
      "/**\n * @brief Ledger accounts table.\n"
      " * @cdd sql(table = \"accounts\", schema = \"fin\", pk = \"id\", "
      "index = \"idx_acc_code(code)\")\n */\n"
      "struct Account {\n"
      "  /**\n   * @brief Account ID.\n"
      "   * @cdd sql(column = \"id\", type = \"BIGINT\", primary_key, "
      "auto_increment, not_null)\n   */\n  int64_t id;\n",
      "  /* @cdd sql(column = \"age\", type = \"INTEGER\", nullable) */\n"
      "  int32_t *age;\n"
      "  /* @cdd sql(column = \"code\", type = \"CHAR\", length = 16, "
      "not_null, ccsid = 37) */\n  char code[16];\n"
      "  /* @cdd sql(column = \"hash\", type = \"BINARY\", length = 32, "
      "for_bit_data, secure) */\n  uint8_t hash[32];\n",
      "  /* @cdd sql(column = \"balance\", type = \"DECIMAL\", "
      "precision = 18, scale = 2, not_null) */\n  c_orm_decimal_t balance;\n"
      "  /* @cdd sql(column = \"opt_bal\", type = \"DECIMAL\", nullable) */\n"
      "  c_orm_decimal_t *opt_bal;\n"
      "  /* @cdd sql(column = \"payload\", type = \"BLOB\", nullable) */\n"
      "  c_orm_blob_t payload;\n",
      "  /* @cdd sql(column = \"label\", type = \"VARCHAR\", length = 64) */\n"
      "  char *label;\n};\n\ntypedef struct Account Account_t;\n\n"
      "/* @cdd sql_query(name = \"GetAccountById\", "
      "sql = \"SELECT id, code FROM accounts WHERE id = ?\", exact_one, "
      "struct = \"Account\") */\n"
      "int GetAccountById(void *db, int64_t id, struct Account *out_row);\n\n",
      "/* @cdd sql_query(name = \"CountAccounts\", "
      "sql = \"SELECT COUNT(*) FROM accounts\", one, scalar = \"int64_t\") */\n"
      "int CountAccounts(void *db, int64_t *out_count);\n\n"
      "/* @cdd sql_query(name = \"ListCodes\", "
      "sql = \"SELECT \\\"code\\\" FROM accounts\\nORDER BY id\", "
      "cardinality = \"many\", scalar) */\nint ListCodes(void);\n"};
  char hdr_content[2048];
  size_t ci;
  struct TypeDefList types;
  struct FuncSigList protos;
  struct FuncSignature bad_sig;
  FILE *tmp_fp;
  long emit_sz;
  char *emit_buf;
  int oom_i;
  cdd_c_error_t rc;

  {
    size_t hpos = 0;
    for (ci = 0; ci < sizeof(k_hdr_chunks) / sizeof(k_hdr_chunks[0]); ++ci) {
      size_t clen = strlen(k_hdr_chunks[ci]);
      memcpy(hdr_content + hpos, k_hdr_chunks[ci], clen);
      hpos += clen;
    }
    hdr_content[hpos] = '\0';
  }

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file(hdr_path, hdr_content));
  ASSERT_EQ(CDD_C_SUCCESS, type_def_list_init(&types));
  ASSERT_EQ(CDD_C_SUCCESS, c_inspector_scan_file_types(hdr_path, &types));
  ASSERT_EQ(1U, types.size);
  ASSERT_STR_EQ("Account", types.items[0].name);
  {
    const struct StructFields *sf = types.items[0].details.struct_fields;
    ASSERT(sf != NULL);
    ASSERT(sf->sql_attr != NULL);
    ASSERT_STR_EQ("accounts", sf->sql_attr->table_name);
    ASSERT_STR_EQ("fin", sf->sql_attr->schema_name);
    ASSERT_EQ(1U, sf->sql_attr->n_indexes);
    ASSERT_EQ(8U, sf->size);

    ASSERT_STR_EQ("id", sf->fields[0].name);
    ASSERT(sf->fields[0].sql_attr != NULL);
    ASSERT_EQ(1, sf->fields[0].sql_attr->is_pk);
    ASSERT_EQ(1, sf->fields[0].sql_attr->is_auto_increment);
    ASSERT_EQ(0, sf->fields[0].is_nullable_ptr);

    ASSERT_STR_EQ("age", sf->fields[1].name);
    ASSERT_EQ(1, sf->fields[1].is_nullable_ptr);
    ASSERT(sf->fields[1].sql_attr != NULL);
    ASSERT_EQ(0, sf->fields[1].sql_attr->is_not_null);

    ASSERT_STR_EQ("code", sf->fields[2].name);
    ASSERT_EQ(16U, sf->fields[2].fixed_array_len);
    ASSERT_EQ(37U, (unsigned int)sf->fields[2].sql_attr->ccsid);

    ASSERT_STR_EQ("hash", sf->fields[3].name);
    ASSERT_EQ(32U, sf->fields[3].fixed_array_len);
    ASSERT_EQ(1, sf->fields[3].sql_attr->is_for_bit_data);
    ASSERT_EQ(1, sf->fields[3].sql_attr->is_secure);

    ASSERT_STR_EQ("balance", sf->fields[4].name);
    ASSERT_STR_EQ("c_orm_decimal_t", sf->fields[4].c_type);
    ASSERT_EQ(0, sf->fields[4].is_nullable_ptr);

    ASSERT_STR_EQ("opt_bal", sf->fields[5].name);
    ASSERT_EQ(1, sf->fields[5].is_nullable_ptr);

    ASSERT_STR_EQ("payload", sf->fields[6].name);
    ASSERT_STR_EQ("c_orm_blob_t", sf->fields[6].c_type);

    ASSERT_STR_EQ("label", sf->fields[7].name);
    ASSERT_EQ(0, sf->fields[7].is_nullable_ptr);

    /* Emit reflection code with SQL descriptors */
    tmp_fp = cdd_test_tmpfile_global();
    ASSERT(tmp_fp != NULL);
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_reflect_func(tmp_fp, "Account", sf, NULL));
    ASSERT_EQ(0, fseek(tmp_fp, 0, SEEK_END));
    emit_sz = ftell(tmp_fp);
    ASSERT(emit_sz > 0);
    ASSERT_EQ(0, fseek(tmp_fp, 0, SEEK_SET));
    emit_buf = (char *)C_CDD_CALLOC((size_t)emit_sz + 1U, 1U);
    ASSERT(emit_buf != NULL);
    ASSERT(fread(emit_buf, 1U, (size_t)emit_sz, tmp_fp) == (size_t)emit_sz);
    fclose(tmp_fp);
    ASSERT(strstr(emit_buf, "Account_sql_indexes") != NULL);
    ASSERT(strstr(emit_buf, "Account_sql_table") != NULL);
    ASSERT(strstr(emit_buf, "Account_sql_cols") != NULL);
    ASSERT(strstr(emit_buf, "cdd_reflect_register_sql_meta") != NULL);
    C_CDD_FREE(emit_buf);
  }

  /* Prototype + @cdd sql_query extraction */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            c_inspector_extract_prototypes(NULL, &protos));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            c_inspector_extract_prototypes("int f(void);", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&protos));
  ASSERT_EQ(CDD_C_SUCCESS,
            c_inspector_extract_prototypes(hdr_content, &protos));
  ASSERT_EQ(3U, protos.size);

  ASSERT_STR_EQ("GetAccountById", protos.items[0].name);
  ASSERT_EQ(3U, protos.items[0].n_params);
  ASSERT(protos.items[0].sql_query != NULL);
  ASSERT_STR_EQ("GetAccountById", protos.items[0].sql_query->query_name);
  ASSERT_STR_EQ("SELECT id, code FROM accounts WHERE id = ?",
                protos.items[0].sql_query->sql_text);
  ASSERT_EQ(CDD_SQL_CARD_EXACT_ONE, protos.items[0].sql_query->cardinality);
  ASSERT_EQ(CDD_SQL_RESULT_STRUCT, protos.items[0].sql_query->result_kind);
  ASSERT_STR_EQ("Account", protos.items[0].sql_query->target_type);

  ASSERT_STR_EQ("CountAccounts", protos.items[1].name);
  ASSERT(protos.items[1].sql_query != NULL);
  ASSERT_EQ(CDD_SQL_CARD_ONE, protos.items[1].sql_query->cardinality);
  ASSERT_EQ(CDD_SQL_RESULT_SCALAR, protos.items[1].sql_query->result_kind);
  ASSERT_STR_EQ("int64_t", protos.items[1].sql_query->target_type);

  ASSERT_STR_EQ("ListCodes", protos.items[2].name);
  ASSERT_EQ(0U, protos.items[2].n_params);
  ASSERT(protos.items[2].sql_query != NULL);
  ASSERT_EQ(CDD_SQL_CARD_MANY, protos.items[2].sql_query->cardinality);
  ASSERT_EQ(CDD_SQL_RESULT_SCALAR, protos.items[2].sql_query->result_kind);
  ASSERT(strstr(protos.items[2].sql_query->sql_text, "\"code\"") != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&protos));

  /* Malformed sql_query error checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_sql_func_attr("/* @cdd sql_query(one) */", NULL));
  memset(&bad_sig, 0, sizeof(bad_sig));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_func_attr(NULL, &bad_sig));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_func_attr(
                "/* @cdd sql_query(sql = \"unclosed) */", &bad_sig));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_func_attr(
                "/* @cdd sql_query(cardinality = \"bad\") */", &bad_sig));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_func_attr("/* @cdd sql_query(unknown = 1) */",
                                          &bad_sig));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_func_attr("/* @cdd sql_query(unknown_flag) */",
                                          &bad_sig));
  if (bad_sig.sql_query) {
    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_free(bad_sig.sql_query));
    C_CDD_FREE(bad_sig.sql_query);
  }

  /* OOM sweeps on scan_file_types & extract_prototypes */
  for (oom_i = 1; oom_i <= 24; ++oom_i) {
    struct TypeDefList oom_t;
    ASSERT_EQ(CDD_C_SUCCESS, type_def_list_init(&oom_t));
    g_cdd_alloc_fail = oom_i;
    rc = c_inspector_scan_file_types(hdr_path, &oom_t);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    ASSERT_EQ(CDD_C_SUCCESS, type_def_list_free(&oom_t));
  }
  for (oom_i = 1; oom_i <= 24; ++oom_i) {
    struct FuncSigList oom_p;
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&oom_p));
    g_cdd_alloc_fail = oom_i;
    rc = c_inspector_extract_prototypes(hdr_content, &oom_p);
    g_cdd_alloc_fail = 0;
    if (rc != CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&oom_p));
  }

  /* Runtime SQL RTTI Registry tests + growth > 8 + OOM */
  {
    struct cdd_type_info dummy_types[10];
    char names[10][16];
    struct cdd_sql_table_attr reg_ta;
    struct cdd_sql_column_attr reg_ca;
    const struct cdd_sql_table_attr *found_ta;
    const struct cdd_sql_column_attr *found_ca;
    size_t found_n;
    size_t k;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_clear_sql_meta());
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_register_sql_meta(NULL, NULL, NULL, 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_find_sql_meta(NULL, &found_ta, &found_ca, &found_n));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_init(&reg_ta));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_column_attr_init(&reg_ca));
    reg_ta.has_sql_attr = 1;
    reg_ca.is_pk = 1;

    memset(dummy_types, 0, sizeof(dummy_types));
    for (k = 0; k < 10U; ++k) {
      CDD_SNPRINTF(names[k], sizeof(names[k]), "SqlType%lu", (unsigned long)k);
      dummy_types[k].name = names[k];
    }

    g_cdd_alloc_fail = 1;
    rc = cdd_reflect_register_sql_meta(&dummy_types[0], &reg_ta, &reg_ca, 1U);
    g_cdd_alloc_fail = 0;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);

    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_reflect_find_sql_meta(&dummy_types[0], &found_ta, &found_ca,
                                        &found_n));

    for (k = 0; k < 10U; ++k) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_register_sql_meta(
                                   &dummy_types[k], &reg_ta, &reg_ca, 1U));
    }
    /* Duplicate update */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_register_sql_meta(
                                 &dummy_types[0], &reg_ta, &reg_ca, 1U));

    found_ta = NULL;
    found_ca = NULL;
    found_n = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_find_sql_meta(&dummy_types[9], &found_ta, &found_ca,
                                        &found_n));
    ASSERT(found_ta == &reg_ta);
    ASSERT(found_ca == &reg_ca);
    ASSERT_EQ(1U, found_n);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_unregister_sql_meta(NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_unregister_sql_meta(&dummy_types[5]));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_reflect_find_sql_meta(&dummy_types[5], &found_ta, &found_ca,
                                        &found_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_clear_sql_meta());
  }

  ASSERT_EQ(CDD_C_SUCCESS, type_def_list_free(&types));
  remove(hdr_path);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Exhaustive edge, step-fail, buffer-truncation, and inspector branch
 * coverage for SQL reflection metadata and inspector helpers.
 * @return Greatest test result.
 */
TEST test_sql_full_branch_and_step_fail_coverage(void) {
  const char *edge_path = cdd_test_mut_str("test_orm_sql_edges.h");
  struct StructFields sf;
  struct StructField fld;
  struct FuncSignature sig;
  struct FuncSigList sigs;
  struct TypeDefList types;
  struct cdd_sql_table_attr ta;
  struct cdd_sql_table_attr tb;
  struct cdd_sql_column_attr ca;
  char rname[64];
  char rfrom[64];
  char rto[64];
  int rskip;
  int rother;
  enum CddSerdeCaseRule rcase;
  char out_buf[512];
  size_t sz;
  int step;
  cdd_c_error_t rc;

  /* 1. Enum variant comment with sql(pk) -> serde_tmp_field_free(sql_attr) */
  rskip = 0;
  rother = 0;
  rcase = CDD_SERDE_CASE_NONE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_enum_variant_comment_ex(
                "/* @cdd rename = \"v\" @cdd sql(pk) */", rname, sizeof(rname),
                &rskip, &rcase, rfrom, sizeof(rfrom), rto, sizeof(rto), &rother,
                NULL, 0));

  /* 2. Container & field outer @cdd(...) skipping sql(...) and sql_query(...)
   *    with quotes, escapes, nested parens, bare sql, and unclosed sql( */
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
  rc = cdd_serde_parse_container_comment(
      "/* @cdd(sql(table = \"a\\\"b\", check = (\"x > 0\"), "
      "schema = 's\\'1'), sql_query(name = 'q\\'1'), "
      "rename_all = \"camelCase\") */",
      &sf);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_serde_parse_container_comment(
      "/* @cdd(sql, rename_all = \"camelCase\") */", &sf);
  ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
  rc = cdd_serde_parse_container_comment("/* @cdd(sql) */", &sf);
  ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
  rc = cdd_serde_parse_container_comment("/* @cdd(sql(unclosed */", &sf);
  ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf));

  memset(&fld, 0, sizeof(fld));
  rc = cdd_serde_parse_field_comment(
      "/* @cdd(sql(column = \"c\\\"1\", check = (\"y > 0\"), "
      "type = 't\\'1'), sql_query(name = 'q\\'2'), "
      "rename = \"col1\") */",
      &fld);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc =
      cdd_serde_parse_field_comment("/* @cdd(sql, rename = \"col1\") */", &fld);
  ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
  rc = cdd_serde_parse_field_comment("/* @cdd(sql) */", &fld);
  ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
  rc = cdd_serde_parse_field_comment("/* @cdd(sql(unclosed */", &fld);
  ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
  ASSERT_EQ(CDD_C_SUCCESS, struct_field_contents_free(&fld));

  /* 3. cdd_serde_sql.c lexical, integer, index, FK, directive, and heap_value
   *    edge cases */
  memset(&fld, 0, sizeof(fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(length = \"\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(length = \"+\") */", &fld));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_sql_field_attr(
                "/* @sql(length = \"+12\", not_null = true, pk = true, "
                "unique = true, for_bit_data = true, secure = true, "
                "references = \"very_long_table_name_1234567890_1234567890_"
                "1234567890_1234567890_extra.id\") */",
                &fld));
  ASSERT_EQ(12, fld.sql_attr->length);
  fld.default_val[0] = 'x';
  fld.default_val[1] = '\0';
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_sql_field_attr(
                "/* #[  cdd::sql(default = \"1\", autoincrement, )] */", &fld));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_sql_field_attr(
                "/* @cdd\tsql(column: \"c1\", primary_key = true, "
                "auto_increment = true, autoincrement = false, "
                "identity = true, identity) */",
                &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(scale = \"abc\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(scale = \"-1\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(ccsid = \"abc\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(ccsid = \"-1\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(ccsid = \"70000\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_field_attr("/* @cdd sql(fk = \"\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_field_attr(
                                   "/* @cdd sql(fk = \"tbl.\") */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_field_attr("/* @cdd sql(= 1) */", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_field_attr("@cdd sql(check = \"a\\", &fld));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_field_attr("/* @cdd sql(check = \"a\") */"
                                           "/* @cdd sql(unclosed */",
                                           &fld));
  ASSERT_EQ(CDD_C_SUCCESS, struct_field_contents_free(&fld));

  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
  rc = cdd_serde_parse_sql_container_attr(
      "/* @cdd(sql(view = true, primary_key = \"id\", check = (\"1 > 0\"), "
      "foreign_key = \"long_fk_1234567890_1234567890_1234567890_"
      "1234567890_1234567890_1234567890_1234567890_1234567890_"
      "1234567890_1234567890_1234567890_1234567890_extra  ->  b\", )) */",
      &sf);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_serde_parse_sql_container_attr(
      "/* @cdd sql(index = \"   (a)\", "
      "index = \"very_long_index_name_1234567890_1234567890_"
      "1234567890_1234567890_extra  (very_long_col_list_"
      "1234567890_1234567890_1234567890_1234567890_1234567890_"
      "1234567890_1234567890_1234567890_1234567890_1234567890_"
      "1234567890_1234567890_extra)\") */",
      &sf);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(index = \"ix(a\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(index = \"\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(fk = \"->b\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(fk = \"   ->b\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_container_attr(
                                   "/* @cdd sql(fk = \"a->\") */", &sf));
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_container_attr("/* @cdd sql(= 1) */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_sql_container_attr(
                "/* @cdd sql(table: \"t_colon\", check = (\"a\")) */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_container_attr(
                               "/* @cdd_other @sql_other @sql2 */", &sf));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_serde_parse_sql_container_attr(
          "/* #[other] [[cdd::other]] #[sql2] [[cdd::sql_other]] */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf));

  /* 4. cdd_serde_parse_sql_func_attr: bare sql, escapes \n \r \t \\, overwrite
   *    sql_text, target=, cardinality="one"/"exact_one", many flag, errors */
  memset(&sig, 0, sizeof(sig));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_sql_func_attr("", &sig));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_sql_func_attr(
                "/* @cdd sql_query(name: \"q_colon\", sql =   ) */\n"
                "/* @cdd sql_query(sql = SELECT*1,one) */\n"
                "/* @cdd sql_query(sql = SELECT_1 , target = \"Acc\", "
                "cardinality = \"one\", ) */\n"
                "/* @cdd sql_query(sql = 'SELECT\\r\\t\\n\\\\1', "
                "cardinality = \"exact_one\", many) */",
                &sig));
  ASSERT(sig.sql_query != NULL);
  ASSERT_EQ(CDD_SQL_CARD_MANY, sig.sql_query->cardinality);
  ASSERT_EQ(CDD_C_ERROR_PARSE,
            cdd_serde_parse_sql_func_attr("/* @cdd sql_query(= 1) */", &sig));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_serde_parse_sql_func_attr(
                                   "/* @cdd sql_query(sql = \"a\\) */", &sig));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_free(sig.sql_query));
  C_CDD_FREE(sig.sql_query);
  memset(&sig, 0, sizeof(sig));

  /* 5. Exhaustive buffer-boundary sweeps on format_sql_container_comment and
   *    format_sql_field_comment (including quote/backslash/newline escapes and
   *    bad cascade enum values) */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_init(&ta));
  ta.has_sql_attr = 1;
  CDD_SNPRINTF(ta.table_name, sizeof(ta.table_name), "t\"1\\n\nx");
  CDD_SNPRINTF(ta.schema_name, sizeof(ta.schema_name), "sc");
  ta.is_view = 1;
  CDD_SNPRINTF(ta.view_sql, sizeof(ta.view_sql), "SELECT 1");
  CDD_SNPRINTF(ta.composite_pk_csv, sizeof(ta.composite_pk_csv), "id");
  CDD_SNPRINTF(ta.fk_columns_csv, sizeof(ta.fk_columns_csv), "org_id");
  CDD_SNPRINTF(ta.fk_ref_table, sizeof(ta.fk_ref_table), "orgs");
  ta.fk_on_delete = CDD_SQL_CASCADE_DELETE;
  ta.fk_on_update = CDD_SQL_CASCADE_RESTRICT;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_sql_table_attr_add_index(&ta, "ix1", "org_id", 0));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_add_index(&ta, "", "id", 1));
  CDD_SNPRINTF(ta.check_expr, sizeof(ta.check_expr), "id > 0");
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_container_comment(&ta, out_buf, 0U));
  for (sz = 1U; sz <= 340U; ++sz) {
    rc = cdd_serde_format_sql_container_comment(&ta, out_buf, sz);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_INVALID_ARGUMENT);
  }
  CDD_SNPRINTF(ta.fk_ref_columns_csv, sizeof(ta.fk_ref_columns_csv), "id");
  for (sz = 16U; sz <= 350U; ++sz) {
    rc = cdd_serde_format_sql_container_comment(&ta, out_buf, sz);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_INVALID_ARGUMENT);
  }
  ta.fk_on_delete = (enum CddSqlCascadeRule)99;
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_serde_format_sql_container_comment(&ta, out_buf, sizeof(out_buf)));
  ta.fk_on_delete = CDD_SQL_CASCADE_DELETE;
  ta.fk_on_update = (enum CddSqlCascadeRule)99;
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_serde_format_sql_container_comment(&ta, out_buf, sizeof(out_buf)));
  ta.fk_on_update = CDD_SQL_CASCADE_NONE;

  /* Empty / partial container & field comment formatting branches */
  {
    struct cdd_sql_table_attr t_empty;
    struct cdd_sql_table_attr t_copy;
    struct cdd_sql_column_attr c_empty;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_init(&t_empty));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_deepcopy(&t_empty, &t_copy));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_container_comment(
                                 &t_empty, out_buf, sizeof(out_buf)));
    t_empty.is_view = 1;
    CDD_SNPRINTF(t_empty.fk_columns_csv, sizeof(t_empty.fk_columns_csv), "a");
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_container_comment(
                                 &t_empty, out_buf, sizeof(out_buf)));
    CDD_SNPRINTF(t_empty.fk_ref_table, sizeof(t_empty.fk_ref_table), "b");
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_container_comment(
                                 &t_empty, out_buf, sizeof(out_buf)));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_column_attr_init(&c_empty));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_field_comment(
                                 &c_empty, out_buf, sizeof(out_buf)));
    CDD_SNPRINTF(c_empty.fk_table, sizeof(c_empty.fk_table), "orgs");
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_format_sql_field_comment(
                                 &c_empty, out_buf, sizeof(out_buf)));
  }

  /* Deepcopy when n_indexes > 0 && indexes == NULL */
  tb = ta;
  tb.indexes = NULL;
  tb.n_indexes = 2U;
  {
    struct cdd_sql_table_attr tc;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_deepcopy(&tb, &tc));
    ASSERT_EQ(0U, tc.n_indexes);
  }

  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_column_attr_init(&ca));
  ca.has_sql_attr = 1;
  CDD_SNPRINTF(ca.column_name, sizeof(ca.column_name), "c\"1\\x\ny");
  CDD_SNPRINTF(ca.sql_type, sizeof(ca.sql_type), "VARCHAR");
  ca.has_length = 1;
  ca.length = 32;
  ca.has_scale = 1;
  ca.scale = 2;
  ca.is_pk = 1;
  ca.is_auto_increment = 1;
  ca.has_nullability = 1;
  ca.is_not_null = 0;
  ca.is_unique = 1;
  ca.has_default = 1;
  CDD_SNPRINTF(ca.default_expr, sizeof(ca.default_expr), "'a'");
  CDD_SNPRINTF(ca.fk_table, sizeof(ca.fk_table), "orgs");
  ca.on_delete = CDD_SQL_CASCADE_SET_NULL;
  ca.on_update = CDD_SQL_CASCADE_NO_ACTION;
  CDD_SNPRINTF(ca.check_expr, sizeof(ca.check_expr), "c > 0");
  ca.ccsid = 37;
  ca.is_for_bit_data = 1;
  ca.is_secure = 1;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_field_comment(&ca, NULL, 100));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_field_comment(&ca, out_buf, 0U));
  for (sz = 1U; sz <= 360U; ++sz) {
    rc = cdd_serde_format_sql_field_comment(&ca, out_buf, sz);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_INVALID_ARGUMENT);
  }
  ca.has_scale = 0;
  CDD_SNPRINTF(ca.fk_column, sizeof(ca.fk_column), "id");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_format_sql_field_comment(&ca, out_buf, sizeof(out_buf)));
  ca.on_delete = (enum CddSqlCascadeRule)99;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_field_comment(&ca, out_buf, sizeof(out_buf)));
  ca.on_delete = CDD_SQL_CASCADE_NONE;
  ca.on_update = (enum CddSqlCascadeRule)99;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_format_sql_field_comment(&ca, out_buf, sizeof(out_buf)));
  ca.on_update = CDD_SQL_CASCADE_NONE;

  /* 6. g_cdd_step_fail sweeps on cdd_serde_sql & write_struct_reflect_func */
  for (step = 1; step <= 60; ++step) {
    enum CddSqlCascadeRule r_tmp;
    struct StructFields sf_s;
    struct StructField fl_s;
    struct FuncSignature sg_s;

    g_cdd_step_fail = step;
    rc = cdd_sql_cascade_from_str("NONE", &r_tmp);
    g_cdd_step_fail = 0;
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_UNKNOWN);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_s));
    g_cdd_step_fail = step;
    rc = cdd_serde_parse_sql_container_attr(
        "/* @cdd sql(index = \"ix(a)\", fk = \"a->b.c\", table = \"t\", "
        "schema = \"s\", view = true, pk = \"id\", check = \"1\") */",
        &sf_s);
    g_cdd_step_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf_s));

    memset(&fl_s, 0, sizeof(fl_s));
    g_cdd_step_fail = step;
    rc = cdd_serde_parse_sql_field_attr(
        "/* @cdd sql(fk = \"b.c\", column = \"c\", type = \"INT\", pk = true, "
        "not_null = true, nullable = false, unique = true, "
        "for_bit_data = false, secure = true, default = \"0\", check = \"1\") "
        "*/",
        &fl_s);
    g_cdd_step_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, struct_field_contents_free(&fl_s));

    memset(&sg_s, 0, sizeof(sg_s));
    g_cdd_step_fail = step;
    rc = cdd_serde_parse_sql_func_attr(
        "/* @cdd sql_query(name = \"q\", sql = \"SELECT 1\", "
        "struct = \"T\", scalar = \"int\", cardinality = \"one\") */",
        &sg_s);
    g_cdd_step_fail = 0;
    if (sg_s.sql_query) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_query_attr_free(sg_s.sql_query));
      C_CDD_FREE(sg_s.sql_query);
    }
  }

  /* write_struct_reflect_func: field-only sql_attr (no container sql_attr),
   * 2 indexes, plus g_cdd_step_fail and g_fail_io_after sweeps */
  {
    struct StructFields sf_emit;
    FILE *fp;
    int io_step;

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_emit));
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf_emit, "plain_f", "integer",
                                               NULL, NULL, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf_emit, "sql_f", "integer",
                                               NULL, NULL, NULL));
    sf_emit.fields[0].sql_attr = (struct cdd_sql_column_attr *)C_CDD_CALLOC(
        1, sizeof(struct cdd_sql_column_attr));
    ASSERT(sf_emit.fields[0].sql_attr != NULL);
    sf_emit.fields[0].sql_attr->has_sql_attr = 0;
    sf_emit.fields[1].sql_attr = (struct cdd_sql_column_attr *)C_CDD_CALLOC(
        1, sizeof(struct cdd_sql_column_attr));
    ASSERT(sf_emit.fields[1].sql_attr != NULL);
    sf_emit.fields[1].sql_attr->has_sql_attr = 1;
    fp = cdd_test_tmpfile_global();
    ASSERT(fp != NULL);
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_reflect_func(fp, "FieldOnlySql", &sf_emit, NULL));
    fclose(fp);
    C_CDD_FREE(sf_emit.fields[0].sql_attr);
    sf_emit.fields[0].sql_attr = NULL;

    sf_emit.sql_attr = (struct cdd_sql_table_attr *)C_CDD_CALLOC(
        1, sizeof(struct cdd_sql_table_attr));
    ASSERT(sf_emit.sql_attr != NULL);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_sql_table_attr_deepcopy(&ta, sf_emit.sql_attr));

    for (step = 1; step <= 45; ++step) {
      fp = cdd_test_tmpfile_global();
      ASSERT(fp != NULL);
      g_cdd_step_fail = step;
      rc = write_struct_reflect_func(fp, "FullSqlEmit", &sf_emit, NULL);
      g_cdd_step_fail = 0;
      fclose(fp);
      ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_UNKNOWN);
    }
    for (io_step = 1; io_step <= 60; ++io_step) {
      extern C_CDD_EXPORT int g_schema_codegen_force_fail;
      fp = cdd_test_tmpfile_global();
      ASSERT(fp != NULL);
      g_schema_codegen_force_fail = io_step;
      rc = write_struct_reflect_func(fp, "FullSqlEmit", &sf_emit, NULL);
      g_schema_codegen_force_fail = 0;
      fclose(fp);
      ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_IO);
    }
    /* Also ta->n_indexes > 0 && ta->indexes == NULL branch */
    C_CDD_FREE(sf_emit.sql_attr->indexes);
    sf_emit.sql_attr->indexes = NULL;
    sf_emit.sql_attr->n_indexes = 1U;
    fp = cdd_test_tmpfile_global();
    ASSERT(fp != NULL);
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_reflect_func(fp, "NullIdxSql", &sf_emit, NULL));
    fclose(fp);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_free(&sf_emit));
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_sql_table_attr_free(&ta));

  /* 7. Runtime SQL registry edge cases */
  {
    struct cdd_type_info t_a;
    struct cdd_type_info t_a_dup;
    struct cdd_type_info t_b;
    struct cdd_type_info t_unnamed;
    memset(&t_a, 0, sizeof(t_a));
    memset(&t_a_dup, 0, sizeof(t_a_dup));
    memset(&t_b, 0, sizeof(t_b));
    memset(&t_unnamed, 0, sizeof(t_unnamed));
    t_a.name = "RegEdgeA";
    t_a_dup.name = "RegEdgeA";
    t_b.name = "RegEdgeB";
    t_unnamed.name = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_clear_sql_meta());
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_register_sql_meta(&t_unnamed, NULL, NULL, 0));
    t_unnamed.name = NULL;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_register_sql_meta(&t_unnamed, NULL, NULL, 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_reflect_find_sql_meta(&t_unnamed, NULL, NULL, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_register_sql_meta(&t_a, NULL, NULL, 0));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_reflect_register_sql_meta(&t_a_dup, NULL, NULL, 0));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_find_sql_meta(&t_a, NULL, NULL, NULL));
    /* Unregister missing & tail element */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_unregister_sql_meta(&t_b));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_unregister_sql_meta(&t_a_dup));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_clear_sql_meta());
    /* Second clear when already empty */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_reflect_clear_sql_meta());
  }

  /* 8. Inspector branches: malformed `*x;` field in code2schema_parser,
   *    multi-line comment closing on `}` line in scan_file_types,
   *    c_inspector_extract_signatures with valid/invalid @cdd sql_query,
   *    and c_inspector_extract_prototypes preprocessor continuations, extern,
   *    struct/union/enum declarations, function pointers, >8 params, bodies,
   *    OOM & step-fail */
  {
    static const char *const k_edge_chunks[] = {
        "#endif \\\n  1\n"
        "#endif \\\r\n  2\n"
        "#endif  \n"
        "#define MULTI_LINE_MACRO \\\n"
        "  123\n"
        "#pragma once\n"
        "extern int g_ext_val;\n"
        "extern \"C\" int single_extern_c_fn(int a);\n"
        "extern \"C\" {\n"
        "struct ForwardOnly;\n"
        "union UEdge { int u1; };\n"
        "enum EEdge { E_ONE = 1 };\n"
        "struct MalformedStruct {\n"
        "  *nameless_ptr;\n"
        "  int ok_field;\n"
        "  /* multi-line block comment\n"
        "     ending on closing brace line */ };\n",
        "struct ForwardOnly *ret_struct_fn(int (*cb)(int x, int y), ...);\n"
        "/* @cdd sql_query(name = \"ManyParamsQ\", sql = \"SELECT 1\", one) "
        "*/\n"
        "int many_params_fn(int p1, int p2, int p3, int p4, int p5, int p6, "
        "int p7, int p8, int p9);\n"
        "int inline_body_fn(int z) { if (z > 0) { return z; } return 0; }\n"
        "}\n"
        "int trailing_eof_proto(int x)\n"
        "#endif"};
    char k_edge_hdr[1024];
    size_t epos = 0;
    size_t eci;
    static const char k_bad_proto[] =
        "/* @cdd sql_query(sql = \"SELECT 1\", bad_flag) */\n"
        "int bad_proto_fn(int a);\n";
    static const char k_def_src[] =
        "/* @cdd sql_query(name = \"DefQ\", sql = \"SELECT 1\", one) */\n"
        "int defined_sql_fn(int a, int b) { return a + b; }\n";
    static const char k_bad_def_src[] =
        "/* @cdd sql_query(sql = \"SELECT 1\", bad_flag) */\n"
        "int bad_defined_sql_fn(int a) { return a; }\n";
    static const char k_nine_protos[] =
        "int f1(int a); int f2(int a); int f3(int a); int f4(int a);\n"
        "int f5(int a); int f6(int a); int f7(int a); int f8(int a);\n"
        "int f9(int a);\n";

    for (eci = 0; eci < sizeof(k_edge_chunks) / sizeof(k_edge_chunks[0]);
         ++eci) {
      size_t clen = strlen(k_edge_chunks[eci]);
      memcpy(k_edge_hdr + epos, k_edge_chunks[eci], clen);
      epos += clen;
    }
    k_edge_hdr[epos] = '\0';

    ASSERT_EQ(CDD_C_SUCCESS, write_to_file(edge_path, k_edge_hdr));
    ASSERT_EQ(CDD_C_SUCCESS, type_def_list_init(&types));
    ASSERT_EQ(CDD_C_SUCCESS, c_inspector_scan_file_types(edge_path, &types));
    ASSERT_EQ(CDD_C_SUCCESS, type_def_list_free(&types));
    remove(edge_path);

    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
    ASSERT_EQ(CDD_C_SUCCESS, c_inspector_extract_prototypes(k_edge_hdr, &sigs));
    ASSERT(sigs.size >= 4U);
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
    ASSERT_EQ(CDD_C_SUCCESS,
              c_inspector_extract_prototypes(k_nine_protos, &sigs));
    ASSERT_EQ(9U, sigs.size);
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              c_inspector_extract_prototypes(k_bad_proto, &sigs));
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

    for (step = 1; step <= 85; ++step) {
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
      g_cdd_alloc_fail = step;
      rc = c_inspector_extract_prototypes(k_edge_hdr, &sigs);
      g_cdd_alloc_fail = 0;
      ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
      g_cdd_step_fail = step;
      rc = c_inspector_extract_prototypes(k_edge_hdr, &sigs);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));
    }

    /* c_inspector_extract_signatures on .c definitions with @cdd sql_query */
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
    ASSERT_EQ(CDD_C_SUCCESS, c_inspector_extract_signatures(k_def_src, &sigs));
    ASSERT_EQ(1U, sigs.size);
    ASSERT(sigs.items[0].sql_query != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

    for (step = 1; step <= 20; ++step) {
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
      g_cdd_alloc_fail = step;
      rc = c_inspector_extract_signatures(k_def_src, &sigs);
      g_cdd_alloc_fail = 0;
      ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));
    }

    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              c_inspector_extract_signatures(k_bad_def_src, &sigs));
    ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

    /* Unclosed sql_query directive on .c definition (fails before sql_query
     * allocation) */
    {
      static const char k_unclosed_def_src[] =
          "/* @cdd sql_query(unclosed */\n"
          "int unclosed_sql_def(int a) { return a; }\n";
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
      ASSERT_EQ(CDD_C_ERROR_PARSE,
                c_inspector_extract_signatures(k_unclosed_def_src, &sigs));
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));
    }

    /* >2048-byte multi-line comment inside ST_STRUCT + EOF/token-shape edges in
     * c_inspector_extract_prototypes */
    {
      char big_struct_hdr[2400];
      size_t bp = 0;
      size_t bi;
      static const char *const k_proto_micro_edges[] = {
          "#pragma once",
          "extern",
          "extern\"C\"",
          "extern\"C\"int f_nospace(int a);",
          "extern x;",
          "struct",
          "struct{int a;};",
          "struct SUnclosed{",
          "typedef }; int * (int a);",
          ";; ) ; (int a); int f_unclosed(;",
          "int f_two_groups(int a)(int b);",
          "* /*cmt*/ (int a);",
          "/* c1 *//* c2 */ int f_two_cmts(int a);",
          "int f_unclosed_body(int a) {",
          "int trailing_var_eof"};

      memcpy(big_struct_hdr, "struct BigCommentS {\n/*\n", 24U);
      bp = 24U;
      for (bi = 0; bi < 42U; ++bi) {
        memset(big_struct_hdr + bp, 'a', 52U);
        bp += 52U;
        big_struct_hdr[bp++] = '\n';
      }
      memcpy(big_struct_hdr + bp, "*/\nint x;\n};\n", 14U);
      ASSERT_EQ(CDD_C_SUCCESS, write_to_file(edge_path, big_struct_hdr));
      ASSERT_EQ(CDD_C_SUCCESS, type_def_list_init(&types));
      ASSERT_EQ(CDD_C_SUCCESS, c_inspector_scan_file_types(edge_path, &types));
      ASSERT_EQ(CDD_C_SUCCESS, type_def_list_free(&types));
      remove(edge_path);

      for (bi = 0;
           bi < sizeof(k_proto_micro_edges) / sizeof(k_proto_micro_edges[0]);
           ++bi) {
        ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
        rc = c_inspector_extract_prototypes(k_proto_micro_edges[bi], &sigs);
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_PARSE);
        ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));
      }
    }

    for (step = 1; step <= 260; ++step) {
      static const char k_short_proto[] = "#endif\n"
                                          "/* @sql_query(one) */\n"
                                          "int sp_fn(int a);\n";
      static const char k_short_def[] = "/* @sql_query(one) */\n"
                                        "int sd_fn(int a){}\n";
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
      g_cdd_step_fail = step;
      rc = c_inspector_extract_signatures(k_short_def, &sigs);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));

      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_init(&sigs));
      g_cdd_step_fail = step;
      rc = c_inspector_extract_prototypes(k_short_proto, &sigs);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, func_sig_list_free(&sigs));
    }
  }

  PASS();
}

/**
 * @brief Test suite for `@cdd sql(...)` and SQL reflection metadata.
 */
SUITE(cdd_serde_sql_suite) {
  RUN_TEST(test_sql_cascade_conversions);
  RUN_TEST(test_sql_attr_lifecycle_and_oom);
  RUN_TEST(test_sql_container_and_field_parse_and_format);
  RUN_TEST(test_sql_query_inspector_reflect_and_registry);
  RUN_TEST(test_sql_full_branch_and_step_fail_coverage);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_SERDE_SQL_H */
