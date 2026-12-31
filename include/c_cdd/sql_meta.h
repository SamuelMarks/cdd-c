/**
 * @file sql_meta.h
 * @brief SQL table, column, index, and query reflection metadata descriptors,
 * `@cdd sql(...)` / `@cdd sql_query(...)` comment directive parsers/formatters,
 * and runtime SQL RTTI registry for C89.
 *
 * @author Samuel Marks
 */

#ifndef C_CDD_SQL_META_H
#define C_CDD_SQL_META_H

/* clang-format off */
#include <stddef.h>
#if defined(_MSC_VER) && _MSC_VER < 1600
#include "msvc/stdint.h"
#else
#include <stdint.h>
#endif
#include "c_cdd_export.h"
#include "cdd_c_error.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

struct StructFields;
struct StructField;
struct FuncSignature;
struct cdd_type_info;

/**
 * @brief SQL foreign-key referential cascade action rule.
 */
enum CddSqlCascadeRule {
  CDD_SQL_CASCADE_NONE = 0,     /**< Unspecified referential action */
  CDD_SQL_CASCADE_DELETE = 1,   /**< `CASCADE` referential action */
  CDD_SQL_CASCADE_SET_NULL = 2, /**< `SET NULL` referential action */
  CDD_SQL_CASCADE_RESTRICT = 3, /**< `RESTRICT` referential action */
  CDD_SQL_CASCADE_NO_ACTION = 4 /**< `NO ACTION` referential action */
};

/**
 * @brief SQL `SELECT` query row cardinality mode.
 */
enum CddSqlQueryCardinality {
  CDD_SQL_CARD_MANY = 0,     /**< Zero, one, or many rows (`:many`) */
  CDD_SQL_CARD_ONE = 1,      /**< Zero or one row (`:one`) */
  CDD_SQL_CARD_EXACT_ONE = 2 /**< Strictly one row (`:exact_one`) */
};

/**
 * @brief SQL `SELECT` query hydrated result shape.
 */
enum CddSqlResultKind {
  CDD_SQL_RESULT_STRUCT = 0, /**< Hydrates into a C struct or struct array */
  CDD_SQL_RESULT_SCALAR = 1 /**< Hydrates into a scalar value or scalar array */
};

/**
 * @brief Field-level SQL column reflection metadata parsed from
 * `\@cdd sql(...)`.
 */
struct cdd_sql_column_attr {
  int has_sql_attr;                 /**< Non-zero if `\@cdd sql` was parsed */
  char column_name[64];             /**< Explicit SQL column name override */
  char sql_type[64];                /**< Explicit SQL type (e.g. "VARCHAR") */
  int has_length;                   /**< Non-zero if length/precision was set */
  int length;                       /**< Column length or numeric precision */
  int has_scale;                    /**< Non-zero if numeric scale was set */
  int scale;                        /**< Numeric/decimal scale */
  int is_pk;                        /**< Non-zero if `PRIMARY KEY` */
  int is_auto_increment;            /**< Non-zero if `AUTOINCREMENT`/`SERIAL` */
  int has_nullability;              /**< Non-zero if nullability was explicit */
  int is_not_null;                  /**< Non-zero if `NOT NULL` */
  int is_unique;                    /**< Non-zero if `UNIQUE` */
  int is_for_bit_data;              /**< Non-zero if Db2 `FOR BIT DATA` */
  int is_secure;                    /**< Non-zero if zeroized on free */
  unsigned short ccsid;             /**< Db2 EBCDIC/ASCII CCSID, or 0 */
  int has_default;                  /**< Non-zero if `default = "..."` set */
  char default_expr[128];           /**< Raw SQL `DEFAULT` expression */
  char fk_table[64];                /**< Referenced FK table name */
  char fk_column[64];               /**< Referenced FK column name */
  enum CddSqlCascadeRule on_delete; /**< `ON DELETE` cascade rule */
  enum CddSqlCascadeRule on_update; /**< `ON UPDATE` cascade rule */
  char check_expr[128];             /**< Column `CHECK (...)` expression */
};

/**
 * @brief Table-level SQL index or unique constraint descriptor.
 */
struct cdd_sql_index_attr {
  char name[64];         /**< Index or constraint identifier */
  char columns_csv[128]; /**< Comma-separated SQL column list */
  int is_unique;         /**< Non-zero if `UNIQUE` index/constraint */
};

/**
 * @brief Container-level SQL table/view reflection metadata parsed from
 * `\@cdd sql(...)`.
 */
struct cdd_sql_table_attr {
  int has_sql_attr;                    /**< Non-zero if `\@cdd sql` parsed */
  char table_name[64];                 /**< Explicit SQL table/view name */
  char schema_name[64];                /**< Optional SQL schema qualifier */
  int is_view;                         /**< Non-zero if SQL `VIEW` */
  char view_sql[256];                  /**< Optional `AS SELECT ...` body */
  char composite_pk_csv[128];          /**< Composite `PRIMARY KEY` CSV */
  char fk_columns_csv[128];            /**< Table-level composite FK cols CSV */
  char fk_ref_table[64];               /**< Table-level composite FK table */
  char fk_ref_columns_csv[128];        /**< Table-level composite FK ref CSV */
  enum CddSqlCascadeRule fk_on_delete; /**< Table-level FK `ON DELETE` rule */
  enum CddSqlCascadeRule fk_on_update; /**< Table-level FK `ON UPDATE` rule */
  struct cdd_sql_index_attr *indexes;  /**< Dynamic array of indexes/uniques */
  size_t n_indexes;                    /**< Number of elements in `indexes` */
  char check_expr[128];                /**< Table-level `CHECK (...)` expr */
};

/**
 * @brief Function-level SQL query reflection metadata parsed from
 * `\@cdd sql_query(...)`.
 */
struct cdd_sql_query_attr {
  int has_query_attr;                      /**< Non-zero if `\@cdd sql_query` */
  char query_name[64];                     /**< Logical query function name */
  char *sql_text;                          /**< Heap-allocated SQL query text */
  enum CddSqlQueryCardinality cardinality; /**< `:one`, `:exact_one`, `:many` */
  enum CddSqlResultKind result_kind;       /**< Struct vs scalar result kind */
  char target_type[64]; /**< Target C struct or scalar type */
};

/**
 * @brief Converts a cascade rule string (`"CASCADE"`, `"SET NULL"`,
 * `"RESTRICT"`, `"NO ACTION"`, `"NONE"`) to `enum CddSqlCascadeRule`.
 *
 * @param[in] str Input cascade rule string.
 * @param[out] out_rule Output pointer receiving the parsed rule.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL or
 * unrecognized.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_cascade_from_str(const char *str, enum CddSqlCascadeRule *out_rule);

/**
 * @brief Converts an `enum CddSqlCascadeRule` to its canonical SQL keyword
 * string.
 *
 * @param[in] rule Cascade rule enum value.
 * @param[out] out_str Output pointer receiving the static SQL string.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT on NULL or
 * invalid enum value.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_cascade_to_str(enum CddSqlCascadeRule rule, const char **out_str);

/**
 * @brief Initializes a `cdd_sql_table_attr` structure to zero/default state.
 *
 * @param[out] attr Table attribute descriptor to initialize.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_table_attr_init(struct cdd_sql_table_attr *attr);

/**
 * @brief Releases heap-allocated members inside a `cdd_sql_table_attr`.
 *
 * @param[in,out] attr Table attribute descriptor to clean up (may be NULL).
 * @return CDD_C_SUCCESS on success.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_table_attr_free(struct cdd_sql_table_attr *attr);

/**
 * @brief Deep-copies `src` into `dst` (initializing `dst` and cloning any
 * index descriptors).
 *
 * @param[in] src Source table attribute descriptor.
 * @param[out] dst Destination table attribute descriptor.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on OOM, or
 * CDD_C_ERROR_INVALID_ARGUMENT on NULL arguments.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_sql_table_attr_deepcopy(
    const struct cdd_sql_table_attr *src, struct cdd_sql_table_attr *dst);

/**
 * @brief Appends an index or unique constraint descriptor to a
 * `cdd_sql_table_attr`.
 *
 * @param[in,out] attr Target table attribute descriptor.
 * @param[in] name Optional index identifier (may be NULL or empty).
 * @param[in] columns_csv Non-empty comma-separated column names.
 * @param[in] is_unique Non-zero if unique index/constraint.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on OOM, or
 * CDD_C_ERROR_INVALID_ARGUMENT on invalid arguments.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_table_attr_add_index(struct cdd_sql_table_attr *attr, const char *name,
                             const char *columns_csv, int is_unique);

/**
 * @brief Initializes a `cdd_sql_column_attr` structure to zero/default state.
 *
 * @param[out] attr Column attribute descriptor to initialize.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_column_attr_init(struct cdd_sql_column_attr *attr);

/**
 * @brief Deep-copies `src` into `dst` for a `cdd_sql_column_attr`.
 *
 * @param[in] src Source column attribute descriptor.
 * @param[out] dst Destination column attribute descriptor.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_sql_column_attr_deepcopy(
    const struct cdd_sql_column_attr *src, struct cdd_sql_column_attr *dst);

/**
 * @brief Initializes a `cdd_sql_query_attr` structure to zero/default state.
 *
 * @param[out] attr Query attribute descriptor to initialize.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_query_attr_init(struct cdd_sql_query_attr *attr);

/**
 * @brief Releases heap-allocated SQL text inside a `cdd_sql_query_attr`.
 *
 * @param[in,out] attr Query attribute descriptor to clean up (may be NULL).
 * @return CDD_C_SUCCESS on success.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_sql_query_attr_free(struct cdd_sql_query_attr *attr);

/**
 * @brief Deep-copies `src` into `dst` for a `cdd_sql_query_attr`.
 *
 * @param[in] src Source query attribute descriptor.
 * @param[out] dst Destination query attribute descriptor.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on OOM, or
 * CDD_C_ERROR_INVALID_ARGUMENT on NULL arguments.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_sql_query_attr_deepcopy(
    const struct cdd_sql_query_attr *src, struct cdd_sql_query_attr *dst);

/**
 * @brief Parses container-level `\@cdd sql(...)` or `[[cdd::sql(...)]]`
 * directives from `comment_text` into `sf->sql_attr`.
 *
 * @param[in] comment_text Raw C comment text (may be NULL or empty).
 * @param[in,out] sf Target `StructFields` container.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_PARSE on malformed directive,
 * CDD_C_ERROR_MEMORY on OOM, or CDD_C_ERROR_INVALID_ARGUMENT if `sf` is NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_serde_parse_sql_container_attr(
    const char *comment_text, struct StructFields *sf);

/**
 * @brief Parses field-level `\@cdd sql(...)` or `[[cdd::sql(...)]]` directives
 * from `comment_text` into `field->sql_attr`.
 *
 * @param[in] comment_text Raw C comment text (may be NULL or empty).
 * @param[in,out] field Target `StructField` descriptor.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_PARSE on malformed directive,
 * CDD_C_ERROR_MEMORY on OOM, or CDD_C_ERROR_INVALID_ARGUMENT if `field` is
 * NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_serde_parse_sql_field_attr(
    const char *comment_text, struct StructField *field);

/**
 * @brief Parses function-level `\@cdd sql_query(...)` or
 * `[[cdd::sql_query(...)]]` directives from `comment_text` into
 * `sig->sql_query`.
 *
 * @param[in] comment_text Raw C comment text (may be NULL or empty).
 * @param[in,out] sig Target `FuncSignature` descriptor.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_PARSE on malformed directive,
 * CDD_C_ERROR_MEMORY on OOM, or CDD_C_ERROR_INVALID_ARGUMENT if `sig` is NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_serde_parse_sql_func_attr(
    const char *comment_text, struct FuncSignature *sig);

/**
 * @brief Formats a `cdd_sql_table_attr` into an escaped C89 block comment
 * (`/\* \@cdd sql(...) *\/`).
 *
 * @param[in] attr Table SQL metadata to format.
 * @param[out] out_buf Destination character buffer.
 * @param[in] out_sz Capacity of `out_buf` in bytes.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if buffer
 * is NULL or too small.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_serde_format_sql_container_comment(
    const struct cdd_sql_table_attr *attr, char *out_buf, size_t out_sz);

/**
 * @brief Formats a `cdd_sql_column_attr` into an escaped C89 block comment
 * (`/\* \@cdd sql(...) *\/`).
 *
 * @param[in] attr Column SQL metadata to format.
 * @param[out] out_buf Destination character buffer.
 * @param[in] out_sz Capacity of `out_buf` in bytes.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if buffer
 * is NULL or too small.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_serde_format_sql_field_comment(
    const struct cdd_sql_column_attr *attr, char *out_buf, size_t out_sz);

/**
 * @brief Registers static or runtime SQL table & column reflection descriptors
 * associated with a `struct cdd_type_info` descriptor.
 *
 * @param[in] ti Reflected struct type descriptor (must have non-empty `name`).
 * @param[in] table_attr Optional table-level SQL metadata pointer.
 * @param[in] col_attrs Optional array of `n_cols` column SQL metadata entries.
 * @param[in] n_cols Number of entries in `col_attrs`.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on OOM, or
 * CDD_C_ERROR_INVALID_ARGUMENT on invalid `ti`.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_reflect_register_sql_meta(
    const struct cdd_type_info *ti, const struct cdd_sql_table_attr *table_attr,
    const struct cdd_sql_column_attr *col_attrs, size_t n_cols);

/**
 * @brief Looks up registered SQL table & column reflection descriptors for a
 * `struct cdd_type_info` (matching by pointer or `ti->name`).
 *
 * @param[in] ti Reflected struct type descriptor to query.
 * @param[out] out_table_attr Optional output receiving the table SQL metadata.
 * @param[out] out_col_attrs Optional output receiving the column SQL array.
 * @param[out] out_n_cols Optional output receiving the column SQL count.
 * @return CDD_C_SUCCESS if found, CDD_C_ERROR_NOT_FOUND if absent, or
 * CDD_C_ERROR_INVALID_ARGUMENT if `ti` is NULL.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_reflect_find_sql_meta(
    const struct cdd_type_info *ti,
    const struct cdd_sql_table_attr **out_table_attr,
    const struct cdd_sql_column_attr **out_col_attrs, size_t *out_n_cols);

/**
 * @brief Removes a single `struct cdd_type_info` entry from the runtime SQL
 * reflection metadata registry if present.
 *
 * @param[in] ti Reflected struct type descriptor pointer to unregister (safe if
 * NULL).
 * @return CDD_C_SUCCESS on success.
 */
extern C_CDD_EXPORT cdd_c_error_t
cdd_reflect_unregister_sql_meta(const struct cdd_type_info *ti);

/**
 * @brief Clears all entries from the runtime SQL reflection metadata registry.
 *
 * @return CDD_C_SUCCESS on success.
 */
extern C_CDD_EXPORT cdd_c_error_t cdd_reflect_clear_sql_meta(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* C_CDD_SQL_META_H */
