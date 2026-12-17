/**
 * @file test_codegen_cli_sync.h
 * @brief Exhaustive branch and reflected argv tests for Guided Structured CLI
 * Reflection.
 */

#ifndef TEST_CODEGEN_CLI_SYNC_H
#define TEST_CODEGEN_CLI_SYNC_H

/* clang-format off */
#include "emit/test_codegen_cli.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Exhaustively tests all remaining branches in `cli_struct.c`.
 *
 * @return Greatest test result.
 */
TEST test_cli_struct_exhaustive(void) {
  struct StructFields sf;
  struct StructFields csf;
  struct StructFields usf;
  struct StructFields v1sf;
  struct EnumMembers em;
  struct TypeDefList reg;
  struct CodegenCliConfig cfg;
  char buf[128];
  const char *best = NULL;
  FILE *fp = NULL;
  int k;

  /* 1. Resolve helpers edge cases */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "my_field", "string", NULL, NULL, NULL);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_long(&sf, NULL, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], NULL, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, 0));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(NULL, &sf.fields[0], buf, sizeof(buf)));
  sf.fields[0].cli_has_long = -1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, sizeof(buf)));
  ASSERT_STR_EQ("", buf);
  sf.fields[0].cli_has_long = 0;
  sf.fields[0].serde_skip = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, sizeof(buf)));
  sf.fields[0].serde_skip = 0;
  sf.fields[0].cli_positional = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, sizeof(buf)));
  sf.fields[0].cli_positional = 0;
  CDD_STRCPY(sf.fields[0].serde_rename, sizeof(sf.fields[0].serde_rename),
             "serde-ren");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, sizeof(buf)));
  ASSERT_STR_EQ("serde-ren", buf);
  /* Small buffer truncation in cli_copy_str */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, 4));
  ASSERT_STR_EQ("ser", buf);
  sf.fields[0].serde_rename[0] = '\0';
  sf.cli_rename_all = CDD_SERDE_CASE_SNAKECASE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, sizeof(buf)));
  ASSERT_STR_EQ("my_field", buf);
  sf.cli_rename_all = CDD_SERDE_CASE_NONE;
  sf.fields[0].serde_case = CDD_SERDE_CASE_UPPERCASE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_long(&sf, &sf.fields[0], buf, sizeof(buf)));
  ASSERT_STR_EQ("MY_FIELD", buf);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_env(&sf, NULL, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_env(&sf, &sf.fields[0], NULL, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_env(&sf, &sf.fields[0], buf, 0));
  CDD_STRCPY(sf.fields[0].cli_env, sizeof(sf.fields[0].cli_env), "true");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_env(NULL, &sf.fields[0], buf, sizeof(buf)));
  CDD_STRCPY(sf.fields[0].cli_env, sizeof(sf.fields[0].cli_env), "1");
  sf.cli_rename_all_env = CDD_SERDE_CASE_LOWERCASE;
  CDD_STRCPY(sf.cli_env_prefix, sizeof(sf.cli_env_prefix), "PRE_");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_env(&sf, &sf.fields[0], buf, sizeof(buf)));
  ASSERT_STR_EQ("PRE_my_field", buf);
  /* Buffer too small for prefix + base_env */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_field_env(&sf, &sf.fields[0], buf, 5));
  /* When base_env already starts with prefix */
  CDD_STRCPY(sf.fields[0].cli_env, sizeof(sf.fields[0].cli_env), "PRE_VAR");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_resolve_field_env(&sf, &sf.fields[0], buf, sizeof(buf)));
  ASSERT_STR_EQ("PRE_VAR", buf);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_value_name(NULL, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_value_name(&sf.fields[0], NULL, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_resolve_value_name(&sf.fields[0], buf, 0));
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  /* 2. Suggest closest edge cases (>64 char strings, <=3 char, >=10 char,
   * NULL/empty) */
  {
    const char *cands[7];
    cands[0] = NULL;
    cands[1] = "";
    cands[2] = "-v";
    cands[3] = "--very-long-flag-option";
    cands[4] =
        "--extremely-long-candidate-name-exceeding-sixty-four-characters-"
        "0123456789";
    cands[5] = "--outp";
    cands[6] = "--outpxx";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_suggest_closest("", cands, 7, &best));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_suggest_closest("-x", cands, 0, &best));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cli_suggest_closest("--output", cands, 7, &best));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cli_suggest_closest(
                  "--extremely-long-query-name-exceeding-sixty-four-characters-"
                  "0123456789",
                  cands, 7, &best));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cli_suggest_closest(
                  "--extremely-long-query-name-exceeding-sixty-four-characters-"
                  "0123456789=value",
                  cands, 7, &best));
  }

  /* 3. Response file edge cases (not found, backslash escapes, >16 args, OOM,
   * NULL arg) */
  {
    int out_argc = 0;
    char **out_argv = NULL;
    char *in_argv[5];

    g_cdd_last_alloc_err = cdd_cli_free_argv(0, NULL);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_cli_expand_response_files(-1, in_argv, &out_argc, &out_argv));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_cli_expand_response_files(1, NULL, &out_argc, &out_argv));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_cli_expand_response_files(0, NULL, NULL, &out_argv));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_cli_expand_response_files(0, NULL, &out_argc, NULL));

    in_argv[0] = cdd_test_mut_str("prog");
    in_argv[1] = NULL;
    in_argv[2] = cdd_test_mut_str("@");
    in_argv[3] = cdd_test_mut_str("@nonexistent_rsp_file.rsp");
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_cli_expand_response_files(4, in_argv, &out_argc, &out_argv));

    fp = fopen("test_many.rsp", "wb");
    ASSERT(fp != NULL);
    fputs("\"esc\\\"q\" unq\\ sp a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12 a13 "
          "a14 a15 a16 a17 a18 @nested.rsp\n# comment at eof",
          fp);
    fclose(fp);
    fp = fopen("nested.rsp", "wb");
    ASSERT(fp != NULL);
    fputs("n1 n2", fp);
    fclose(fp);
    in_argv[3] = cdd_test_mut_str("@test_many.rsp");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cli_expand_response_files(4, in_argv, &out_argc, &out_argv));
    g_cdd_last_alloc_err = cdd_cli_free_argv(out_argc, out_argv);

#ifdef CDD_BUILD_TESTS
    for (k = 1; k <= 6; ++k) {
      g_cdd_alloc_fail = k;
      if (cdd_cli_expand_response_files(4, in_argv, &out_argc, &out_argv) ==
          CDD_C_SUCCESS) {
        g_cdd_last_alloc_err = cdd_cli_free_argv(out_argc, out_argv);
      }
      g_cdd_alloc_fail = 0;
      g_cdd_strdup_fail = k;
      if (cdd_cli_expand_response_files(4, in_argv, &out_argc, &out_argv) ==
          CDD_C_SUCCESS) {
        g_cdd_last_alloc_err = cdd_cli_free_argv(out_argc, out_argv);
      }
      g_cdd_strdup_fail = 0;
      g_cdd_cst_realloc_fail = k;
      if (cdd_cli_expand_response_files(4, in_argv, &out_argc, &out_argv) ==
          CDD_C_SUCCESS) {
        g_cdd_last_alloc_err = cdd_cli_free_argv(out_argc, out_argv);
      }
      g_cdd_cst_realloc_fail = 0;
    }
#endif
    remove("nested.rsp");
    remove("test_many.rsp");
  }

  /* 4. Rich StructFields + TypeDefList registry covering all codegen branches
   */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err = struct_fields_init(&csf);
  g_cdd_last_alloc_err = struct_fields_init(&usf);
  g_cdd_last_alloc_err = struct_fields_init(&v1sf);
  g_cdd_last_alloc_err = enum_members_init(&em);
  memset(&reg, 0, sizeof(reg));
  memset(&cfg, 0, sizeof(cfg));

  /* Populate EnumMembers */
  g_cdd_last_alloc_err = enum_members_add(&em, "UNKNOWN");
  g_cdd_last_alloc_err = enum_members_add(&em, "FAST");
  g_cdd_last_alloc_err = enum_members_add(&em, "SLOW");
  g_cdd_last_alloc_err = enum_members_add(&em, "SKIP_ME");
  g_cdd_last_alloc_err = enum_members_add(&em, "HIDE_ME");
  em.serde_skip[3] = 1;
  g_cdd_last_alloc_err = enum_member_set_cli_meta(&em, 4, NULL, 1);
  em.cli_rename_all = CDD_SERDE_CASE_LOWERCASE;
  em.serde_names[2] = strdup("slow_custom");

  /* Populate flattened child struct `ChildCfg` */
  g_cdd_last_alloc_err =
      struct_fields_add(&csf, "c_skip", "string", NULL, NULL, NULL);
  csf.fields[0].serde_skip = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&csf, "c_hid", "string", NULL, NULL, NULL);
  csf.fields[1].cli_hidden = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&csf, "c_pos", "string", NULL, NULL, NULL);
  csf.fields[2].cli_positional = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&csf, "c_short", "string", NULL, NULL, NULL);
  csf.fields[3].cli_short = 's';
  csf.fields[3].cli_has_long = -1;
  CDD_STRCPY(csf.fields[3].cli_help, sizeof(csf.fields[3].cli_help),
             "Child short help");
  g_cdd_last_alloc_err =
      struct_fields_add(&csf, "c_opt", "string", NULL, NULL, "Child opt");
  CDD_STRCPY(csf.fields[4].cli_long, sizeof(csf.fields[4].cli_long),
             "very-long-child-option-name-for-width");

  /* Populate subcommand variant struct `RunCmd` */
  CDD_STRCPY(v1sf.cli_about, sizeof(v1sf.cli_about), "Run command about");

  /* Populate subcommand union `SubCmd` */
  g_cdd_last_alloc_err = struct_fields_add(&usf, "run_cmd", "object",
                                           "#/definitions/RunCmd", NULL, NULL);
  g_cdd_last_alloc_err = struct_field_add_alias(&usf.fields[0], "r");
  g_cdd_last_alloc_err =
      struct_fields_add(&usf, "build_cmd", "object", "#/definitions/BuildCmd",
                        NULL, "Build help");
  CDD_STRCPY(usf.fields[1].serde_rename, sizeof(usf.fields[1].serde_rename),
             "build-it");
  CDD_STRCPY(usf.fields[1].cli_help, sizeof(usf.fields[1].cli_help),
             "Explicit build help");
  g_cdd_last_alloc_err = struct_fields_add(&usf, "skip_cmd", "object",
                                           "#/definitions/SkipCmd", NULL, NULL);
  usf.fields[2].serde_skip = 1;
  g_cdd_last_alloc_err = struct_fields_add(&usf, "hid_cmd", "object",
                                           "#/definitions/HidCmd", NULL, NULL);
  usf.fields[3].cli_hidden = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&usf, "empty_about_cmd", "object",
                        "#/definitions/EmptyAboutCmd", NULL, NULL);
  g_cdd_last_alloc_err = struct_fields_add(
      &usf, "unreg_cmd", "object", "#/definitions/UnregCmd", NULL, NULL);
  g_cdd_last_alloc_err = struct_fields_add(
      &usf, "cli_skip_cmd", "object", "#/definitions/CliSkipCmd", NULL, NULL);
  usf.fields[usf.size - 1].cli_skip = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&usf, "cli_skip_from_cmd", "object",
                        "#/definitions/CliSkipFromCmd", NULL, NULL);
  usf.fields[usf.size - 1].cli_skip_from_cli = 1;

  /* Build TypeDefList registry */
  {
    struct StructFields empty_sf;
    g_cdd_last_alloc_err = struct_fields_init(&empty_sf);
    reg.capacity = 5;
    reg.size = 5;
    reg.items =
        (struct TypeDefinition *)calloc(5, sizeof(struct TypeDefinition));
    reg.items[0].kind = KIND_ENUM;
    reg.items[0].name = strdup("ModeEnum");
    reg.items[0].details.enum_members = &em;
    reg.items[1].kind = KIND_STRUCT;
    reg.items[1].name = strdup("ChildCfg");
    reg.items[1].details.struct_fields = &csf;
    reg.items[2].kind = KIND_STRUCT;
    reg.items[2].name = strdup("SubCmd");
    reg.items[2].details.struct_fields = &usf;
    reg.items[3].kind = KIND_STRUCT;
    reg.items[3].name = strdup("RunCmd");
    reg.items[3].details.struct_fields = &v1sf;
    reg.items[4].kind = KIND_STRUCT;
    reg.items[4].name = strdup("EmptyAboutCmd");
    reg.items[4].details.struct_fields = &empty_sf;

    cfg.type_registry = &reg;
    cfg.guard_macro = "RICH_CLI_GUARD";

    /* Configure main `sf` */
    sf.is_cli_command = 1;
    CDD_STRCPY(sf.cli_bin_name, sizeof(sf.cli_bin_name), "rich-bin");
    CDD_STRCPY(sf.cli_version, sizeof(sf.cli_version), "2.0.0");
    CDD_STRCPY(sf.cli_author, sizeof(sf.cli_author), "Auth");
    CDD_STRCPY(sf.cli_about, sizeof(sf.cli_about), "About");
    sf.cli_long_about = strdup("Long about");
    sf.cli_before_help = strdup("Before help");
    sf.cli_after_help = strdup("After help");
    sf.cli_subcommand_required = 1;
    sf.cli_arg_required_else_help = 1;
    sf.cli_allow_windows_slash_flags = 1;
    sf.cli_case_insensitive_flags = 1;

    /* 0: skipped field & hidden field */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f_skip", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].serde_skip = 1;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f_hid", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_hidden = 1;

    /* 1: flattened object field */
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "flat_child", "object", "#/definitions/ChildCfg", NULL, NULL);
    sf.fields[sf.size - 1].serde_flatten = 1;
    /* 1b: flattened unresolvable struct */
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "flat_missing", "object", "#/definitions/MissingCfg", NULL, NULL);
    sf.fields[sf.size - 1].serde_flatten = 1;

    /* 2: subcommand field */
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "subcmd", "object", "#/definitions/SubCmd", NULL, NULL);
    sf.fields[sf.size - 1].cli_subcommand = 1;

    /* 3: short-only option with SET_FALSE action, custom heading,
     * require_equals + default_missing_val */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "no_cache", "boolean", NULL, "1", "No cache");
    sf.fields[sf.size - 1].cli_short = 'C';
    sf.fields[sf.size - 1].cli_has_long = -1;
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_SET_FALSE;
    sf.fields[sf.size - 1].cli_hide_default_value = 1;
    CDD_STRCPY(sf.fields[sf.size - 1].cli_env,
               sizeof(sf.fields[sf.size - 1].cli_env), "NC_ENV");
    sf.fields[sf.size - 1].cli_hide_env = 1;
    CDD_STRCPY(sf.fields[sf.size - 1].cli_help_heading,
               sizeof(sf.fields[sf.size - 1].cli_help_heading), "Caching");

    /* 3b: long-named option with SET_FALSE action and aliases, plus short +
     * long negatable */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "no_verify", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_SET_FALSE;
    g_cdd_last_alloc_err =
        struct_field_add_alias(&sf.fields[sf.size - 1], "nv1");
    g_cdd_last_alloc_err =
        struct_field_add_alias(&sf.fields[sf.size - 1], "nv2");

    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "both_neg", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_short = 'b';
    sf.fields[sf.size - 1].cli_negatable = 1;

    /* 3c: option with neither long nor short, required (lname[0] == '\0') */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "no_flag", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_has_long = -1;
    sf.fields[sf.size - 1].cli_short = '\0';
    sf.fields[sf.size - 1].required = 1;

    /* 4: duplicate custom heading + enum type + required + required_unless +
     * exclusive + conflicts + requires + required_if_eq + group */
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "mode", "enum", "#/definitions/ModeEnum", NULL, "Mode desc");
    CDD_STRCPY(sf.fields[sf.size - 1].cli_env,
               sizeof(sf.fields[sf.size - 1].cli_env), "MODE_ENV");
    sf.fields[sf.size - 1].cli_short = 'm';
    CDD_STRCPY(sf.fields[sf.size - 1].cli_help_heading,
               sizeof(sf.fields[sf.size - 1].cli_help_heading), "Caching");
    sf.fields[sf.size - 1].required = 1;
    sf.fields[sf.size - 1].cli_require_equals = 1;
    CDD_STRCPY(sf.fields[sf.size - 1].cli_default_missing_val,
               sizeof(sf.fields[sf.size - 1].cli_default_missing_val), "fast");
    sf.fields[sf.size - 1].cli_exclusive = 1;
    g_cdd_last_alloc_err = struct_field_add_cli_required_unless(
        &sf.fields[sf.size - 1], "no_cache");
    g_cdd_last_alloc_err =
        struct_field_add_cli_conflict(&sf.fields[sf.size - 1], "no_cache");
    g_cdd_last_alloc_err = struct_field_add_cli_requires(
        &sf.fields[sf.size - 1], "str_req_target");
    CDD_STRCPY(sf.fields[sf.size - 1].cli_required_if_field,
               sizeof(sf.fields[sf.size - 1].cli_required_if_field),
               "str_req_target");
    CDD_STRCPY(sf.fields[sf.size - 1].cli_required_if_val,
               sizeof(sf.fields[sf.size - 1].cli_required_if_val), "special");
    CDD_STRCPY(sf.fields[sf.size - 1].cli_group,
               sizeof(sf.fields[sf.size - 1].cli_group), "grp1");

    /* 4b: required_if_eq referencing non-existent field, and required with
     * serde_has_default, and required with default_val */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "req_with_def", "string", NULL, "dv", NULL);
    sf.fields[sf.size - 1].required = 1;
    CDD_STRCPY(sf.fields[sf.size - 1].cli_required_if_field,
               sizeof(sf.fields[sf.size - 1].cli_required_if_field),
               "nonexistent_field");
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "req_with_hasdef", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].required = 1;
    sf.fields[sf.size - 1].serde_has_default = 1;

    /* 5: string field with min_len/max_len, require_equals without
     * default_missing_val, group "grp1" */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "str_req_target", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_require_equals = 1;
    sf.fields[sf.size - 1].has_min_len = 1;
    sf.fields[sf.size - 1].min_len = 2;
    sf.fields[sf.size - 1].has_max_len = 1;
    sf.fields[sf.size - 1].max_len = 10;
    CDD_STRCPY(sf.fields[sf.size - 1].cli_group,
               sizeof(sf.fields[sf.size - 1].cli_group), "grp1");

    /* 6: number field with default_missing_val (no require_equals), min/max
     * (exclusive), short_aliases only */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "rate", "number", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_short_aliases[0] = 'r';
    sf.fields[sf.size - 1].cli_short_aliases[1] = '\0';
    CDD_STRCPY(sf.fields[sf.size - 1].cli_default_missing_val,
               sizeof(sf.fields[sf.size - 1].cli_default_missing_val), "1.5");
    sf.fields[sf.size - 1].cli_allow_hyphen_values = 1;
    sf.fields[sf.size - 1].has_min = 1;
    sf.fields[sf.size - 1].exclusive_min = 1;
    sf.fields[sf.size - 1].min_val = 0.0;
    sf.fields[sf.size - 1].has_max = 1;
    sf.fields[sf.size - 1].exclusive_max = 1;
    sf.fields[sf.size - 1].max_val = 100.0;

    /* 7: integer field with inclusive min/max and custom value_parser */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "custom_int", "integer", NULL, NULL, NULL);
    CDD_STRCPY(sf.fields[sf.size - 1].cli_value_parser,
               sizeof(sf.fields[sf.size - 1].cli_value_parser), "parse_my_int");
    sf.fields[sf.size - 1].has_min = 1;
    sf.fields[sf.size - 1].min_val = 1.0;
    sf.fields[sf.size - 1].has_max = 1;
    sf.fields[sf.size - 1].max_val = 10.0;

    /* 8: boolean non-positional with explicit action SET */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "explicit_bool", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_SET;

    /* 9: action HELP, action VERSION, and action COUNT with short flag */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "custom_help", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_HELP;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "custom_ver", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_VERSION;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "verb_cnt", "integer", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_COUNT;
    sf.fields[sf.size - 1].cli_short = 'v';

    /* 10: arrays of string, integer, boolean, number, and enum, with delimiter
     * and min_items/max_items */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "arr_str", "array", "string", NULL, NULL);
    sf.fields[sf.size - 1].cli_value_delimiter = ',';
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "arr_int", "array", "integer", NULL, NULL);
    sf.fields[sf.size - 1].has_min_items = 1;
    sf.fields[sf.size - 1].min_items = 1;
    sf.fields[sf.size - 1].has_max_items = 1;
    sf.fields[sf.size - 1].max_items = 5;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "arr_bool", "array", "boolean", NULL, NULL);
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "arr_num", "array", "number", NULL, NULL);
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "arr_enum", "array", "#/definitions/ModeEnum", NULL, NULL);
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "arr_unres_enum", "array",
                          "#/definitions/MissingEnum", NULL, NULL);

    /* 11: positional boolean, positional integer, positional array, positional
     * trailing_var_arg, positional last */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "pos_bool", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].cli_index = 0;
    CDD_STRCPY(sf.fields[sf.size - 1].cli_help,
               sizeof(sf.fields[sf.size - 1].cli_help), "Pos bool help");
    g_cdd_last_alloc_err =
        struct_field_add_alias(&sf.fields[sf.size - 1], "pb_al");
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "pos_int", "integer", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].cli_index = -1;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "pos_arr", "array", "string", NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].cli_index = -1;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "pos_trail", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].cli_trailing_var_arg = 1;
    sf.fields[sf.size - 1].cli_index = -1;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "pos_last", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].cli_last = 1;
    sf.fields[sf.size - 1].cli_index = -1;

    /* 11b: bitfield custom parser, bitfield int, bitfield bool, bitfield enum,
     * fixed string option & positional, fixed arrays of string, int, bool,
     * number, other, and positional fixed array */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "bf_cust", "integer", NULL, NULL, NULL);
    CDD_STRCPY(sf.fields[sf.size - 1].cli_value_parser,
               sizeof(sf.fields[sf.size - 1].cli_value_parser), "parse_my_int");
    CDD_STRCPY(sf.fields[sf.size - 1].bit_width,
               sizeof(sf.fields[sf.size - 1].bit_width), "4");
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "bf_int", "integer", NULL, NULL, NULL);
    CDD_STRCPY(sf.fields[sf.size - 1].bit_width,
               sizeof(sf.fields[sf.size - 1].bit_width), "4");
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "bf_bool", "boolean", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_action = CDD_CLI_ACTION_SET;
    CDD_STRCPY(sf.fields[sf.size - 1].bit_width,
               sizeof(sf.fields[sf.size - 1].bit_width), "1");
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "bf_enum", "enum", "#/definitions/ModeEnum", NULL, NULL);
    CDD_STRCPY(sf.fields[sf.size - 1].bit_width,
               sizeof(sf.fields[sf.size - 1].bit_width), "3");
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_str_opt", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].fixed_array_len = 16;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_arr_str", "array", "string", NULL, NULL);
    sf.fields[sf.size - 1].fixed_array_len = 2;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_arr_int", "array", "integer", NULL, NULL);
    sf.fields[sf.size - 1].fixed_array_len = 2;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_arr_bool", "array", "boolean", NULL, NULL);
    sf.fields[sf.size - 1].fixed_array_len = 2;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_arr_num", "array", "number", NULL, NULL);
    sf.fields[sf.size - 1].fixed_array_len = 2;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_arr_other", "array", "object", NULL, NULL);
    sf.fields[sf.size - 1].fixed_array_len = 2;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_str_pos", "string", NULL, NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].fixed_array_len = 16;
    sf.fields[sf.size - 1].cli_index = -1;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "fix_arr_pos", "array", "string", NULL, NULL);
    sf.fields[sf.size - 1].cli_positional = 1;
    sf.fields[sf.size - 1].fixed_array_len = 2;
    sf.fields[sf.size - 1].cli_index = -1;

    /* Exhaustive I/O failure sweep across all CLI emitter functions */
    fp = tmpfile();
    ASSERT(fp != NULL);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_cli_declarations_h(fp, NULL, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_print_version_func(fp, NULL, &sf, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_print_version_func(fp, "S", NULL, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_print_help_func(fp, NULL, &sf, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_print_help_func(fp, "S", NULL, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_print_completions_func(fp, NULL, &sf, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_print_completions_func(fp, "S", NULL, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_cli_parse_into_func(fp, NULL, &sf, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_cli_parse_into_func(fp, "S", NULL, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_cli_func(fp, NULL, &sf, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_cli_func(fp, "S", NULL, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_cli_argv_func(fp, NULL, &sf, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_cli_argv_func(fp, "S", NULL, &cfg));

    for (k = 0; k < 1200; ++k) {
      cdd_c_error_t rc_io;
      g_fail_io_after = k;
      g_io_calls = 0;
      rc_io = write_struct_cli_all_funcs(fp, "RichCli", &sf, &cfg);
      g_fail_io_after = -1;
      if (rc_io == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc_io);
    }
    for (k = 1; k <= 1200; ++k) {
      cdd_c_error_t rc_st;
      g_cdd_step_fail = k;
      rc_st = write_struct_print_help_func(fp, "RichCli", &sf, &cfg);
      g_cdd_step_fail = 0;
      if (rc_st == CDD_C_SUCCESS)
        break;
    }
    for (k = 1; k <= 1200; ++k) {
      cdd_c_error_t rc_st;
      g_cdd_step_fail = k;
      rc_st = write_struct_print_completions_func(fp, "RichCli", &sf, &cfg);
      g_cdd_step_fail = 0;
      if (rc_st == CDD_C_SUCCESS)
        break;
    }
    for (k = 1; k <= 1200; ++k) {
      cdd_c_error_t rc_st;
      g_cdd_step_fail = k;
      rc_st = write_struct_cli_parse_into_func(fp, "RichCli", &sf, &cfg);
      g_cdd_step_fail = 0;
      if (rc_st == CDD_C_SUCCESS)
        break;
    }
    {
      enum CddSerdeCaseRule saved_rule = em.cli_rename_all;
      em.cli_rename_all = CDD_SERDE_CASE_NONE;
      for (k = 1; k <= 1200; ++k) {
        cdd_c_error_t rc_st;
        g_cdd_step_fail = k;
        rc_st = write_struct_print_help_func(fp, "RichCli", &sf, &cfg);
        g_cdd_step_fail = 0;
        if (rc_st == CDD_C_SUCCESS)
          break;
      }
      em.cli_rename_all = saved_rule;
    }
    /* Step-fail sweeps for cli_name fallback, kebabcase fallback,
     * usage_override, empty completions, and subcommand serde_rename */
    {
      char saved_bin[64];
      CDD_STRCPY(saved_bin, sizeof(saved_bin), sf.cli_bin_name);
      sf.cli_bin_name[0] = '\0';
      CDD_STRCPY(sf.cli_name, sizeof(sf.cli_name), "rich-cli");
      for (k = 1; k <= 10; ++k) {
        g_cdd_step_fail = k;
        if (write_struct_print_help_func(fp, "RichCli", &sf, &cfg) ==
            CDD_C_SUCCESS)
          break;
      }
      for (k = 1; k <= 10; ++k) {
        g_cdd_step_fail = k;
        if (write_struct_print_completions_func(fp, "RichCli", &sf, &cfg) ==
            CDD_C_SUCCESS)
          break;
      }
      sf.cli_name[0] = '\0';
      for (k = 1; k <= 10; ++k) {
        g_cdd_step_fail = k;
        if (write_struct_print_help_func(fp, "RichCli", &sf, &cfg) ==
            CDD_C_SUCCESS)
          break;
      }
      for (k = 1; k <= 10; ++k) {
        g_cdd_step_fail = k;
        if (write_struct_print_completions_func(fp, "RichCli", &sf, &cfg) ==
            CDD_C_SUCCESS)
          break;
      }
      CDD_STRCPY(sf.cli_usage_override, sizeof(sf.cli_usage_override),
                 "rich-bin [CUSTOM]");
      for (k = 1; k <= 400; ++k) {
        g_cdd_step_fail = k;
        if (write_struct_print_help_func(fp, "RichCli", &sf, &cfg) ==
            CDD_C_SUCCESS)
          break;
      }
      g_cdd_step_fail = 0;
      sf.cli_usage_override[0] = '\0';
      CDD_STRCPY(sf.cli_bin_name, sizeof(sf.cli_bin_name), saved_bin);
    }
    for (k = 0; k < 15; ++k) {
      cdd_c_error_t rc_io;
      g_fail_io_after = k;
      g_io_calls = 0;
      rc_io = write_struct_cli_declarations_h(fp, "RichCli", &cfg);
      g_fail_io_after = -1;
      if (rc_io == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc_io);
    }
    /* Test empty cli_version and non-empty cli_name in
     * write_struct_print_version_func IO failure */
    sf.cli_version[0] = '\0';
    CDD_STRCPY(sf.cli_name, sizeof(sf.cli_name), "rich-cli");
    for (k = 0; k < 15; ++k) {
      cdd_c_error_t rc_io;
      g_fail_io_after = k;
      g_io_calls = 0;
      rc_io = write_struct_print_version_func(fp, "RichCliNoVer", &sf, &cfg);
      g_fail_io_after = -1;
      if (rc_io == CDD_C_SUCCESS)
        break;
    }

    /* Test config == NULL and config with guard_macro == NULL / type_registry
     * == NULL */
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_cli_declarations_h(fp, "RichCliNullCfg", NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_cli_all_funcs(fp, "RichCliNullCfg", &sf, NULL));
    cfg.guard_macro = NULL;
    cfg.type_registry = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_cli_declarations_h(fp, "RichCliCfgNoGuard", &cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_cli_all_funcs(fp, "RichCliCfgNoGuard", &sf, &cfg));
    cfg.guard_macro = "RICH_CLI_GUARD";
    cfg.type_registry = &reg;

    /* Test optional subcommand (!sf.cli_subcommand_required) with usage line */
    sf.cli_subcommand_required = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_print_help_func(fp, "RichCliOptSub", &sf, &cfg));

    /* Test subcommand not found in registry (subcmd is at index 4) */
    CDD_STRCPY(sf.fields[4].ref, sizeof(sf.fields[4].ref),
               "#/definitions/MissingUnion");
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_print_help_func(fp, "RichCliMissSub", &sf, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                 fp, "RichCliMissSub", &sf, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_to_cli_argv_func(fp, "RichCliMissSub", &sf, &cfg));
    CDD_STRCPY(sf.fields[4].ref, sizeof(sf.fields[4].ref),
               "#/definitions/SubCmd");
    usf.fields[0].cli_skip_to_cli = 1;
    ASSERT_EQ(CDD_C_SUCCESS, write_struct_to_cli_argv_func(
                                 fp, "RichCliSkipVarToCli", &sf, &cfg));
    usf.fields[0].cli_skip_to_cli = 0;
    {
      char saved_ren0 = usf.fields[0].serde_rename[0];
      usf.fields[0].serde_rename[0] = '\0';
      for (k = 1; k <= 300; ++k) {
        g_cdd_step_fail = k;
        g_cdd_last_alloc_err =
            write_struct_to_cli_argv_func(fp, "RichCliStepToCli", &sf, &cfg);
        if (g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
        g_cdd_step_fail = 0;
      }
      usf.fields[0].serde_rename[0] = saved_ren0;
    }

    /* Test enum with cli_rename_all == NONE and NULL
     * serde_skip/cli_hidden/serde_names */
    em.cli_rename_all = CDD_SERDE_CASE_NONE;
    {
      int *saved_skip = em.serde_skip;
      int *saved_hid = em.cli_hidden;
      char **saved_names = em.serde_names;
      em.serde_skip = NULL;
      em.cli_hidden = NULL;
      em.serde_names = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, write_struct_print_help_func(
                                   fp, "RichCliEnumNulls", &sf, &cfg));
      em.serde_skip = saved_skip;
      em.cli_hidden = saved_hid;
      em.serde_names = saved_names;
      em.cli_rename_all = CDD_SERDE_CASE_LOWERCASE;
      em.serde_names = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, write_struct_print_help_func(
                                   fp, "RichCliEnumNullNames", &sf, &cfg));
      em.serde_names = saved_names;
    }

    /* Also test usage_override and disabled help/version flags */
    CDD_STRCPY(sf.cli_usage_override, sizeof(sf.cli_usage_override),
               "rich-bin [CUSTOM]");
    sf.cli_disable_help_flag = 1;
    sf.cli_disable_version_flag = 1;
    sf.cli_disable_help_subcommand = 1;
    for (k = 0; k < 50; ++k) {
      cdd_c_error_t rc_io;
      g_fail_io_after = k;
      g_io_calls = 0;
      rc_io = write_struct_print_help_func(fp, "RichCli2", &sf, &cfg);
      g_fail_io_after = -1;
      if (rc_io == CDD_C_SUCCESS)
        break;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_print_help_func(fp, "RichCli2", &sf, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_print_completions_func(fp, "RichCli2", &sf, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_cli_parse_into_func(fp, "RichCli2", &sf, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_from_cli_func(fp, "RichCli2", &sf, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_to_cli_argv_func(fp, "RichCli2", &sf, &cfg));

    /* Test empty struct with completions (wpos == 0 when adding --help and
     * --version) */
    {
      struct StructFields sf_empty;
      g_cdd_last_alloc_err = struct_fields_init(&sf_empty);
      ASSERT_EQ(CDD_C_SUCCESS, write_struct_print_completions_func(
                                   fp, "EmptyCli", &sf_empty, NULL));
      sf_empty.cli_disable_help_flag = 1;
      ASSERT_EQ(CDD_C_SUCCESS, write_struct_print_completions_func(
                                   fp, "EmptyCli2", &sf_empty, NULL));
      g_cdd_last_alloc_err = struct_fields_add(&sf_empty, "plain_enum", "enum",
                                               "#/definitions/E", NULL, NULL);
      for (k = 0; k < 40; ++k) {
        cdd_c_error_t rc_io;
        g_fail_io_after = k;
        g_io_calls = 0;
        rc_io = write_struct_cli_parse_into_func(fp, "PlainEnumCli", &sf_empty,
                                                 NULL);
        g_fail_io_after = -1;
        if (rc_io == CDD_C_SUCCESS)
          break;
      }
      g_cdd_last_alloc_err = struct_fields_free(&sf_empty);
    }

    free(reg.items[4].name);
    g_cdd_last_alloc_err = struct_fields_free(&empty_sf);
  }

#ifdef CDD_BUILD_TESTS
  /* Test get_type_from_ref failure in cli_emit_field_value_assign and
   * write_struct_to_cli_argv_func */
  {
    extern C_CDD_EXPORT int g_cdd_fail_str_after_last;
    struct StructFields sf_enum_fail;
    g_cdd_last_alloc_err = struct_fields_init(&sf_enum_fail);
    g_cdd_last_alloc_err = struct_fields_add(&sf_enum_fail, "e", "enum",
                                             "#/definitions/E", NULL, NULL);
    CDD_STRCPY(sf_enum_fail.fields[0].cli_env,
               sizeof(sf_enum_fail.fields[0].cli_env), "E_ENV");
    sf_enum_fail.cli_allow_windows_slash_flags = 1;
    sf_enum_fail.fields[0].cli_short = 'e';
    g_cdd_fail_str_after_last = 1;
    ASSERT_NEQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                  fp, "EFail", &sf_enum_fail, NULL));
    g_cdd_fail_str_after_last = 2;
    ASSERT_NEQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                  fp, "EFail", &sf_enum_fail, NULL));
    g_cdd_fail_str_after_last = 3;
    ASSERT_NEQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                  fp, "EFail", &sf_enum_fail, NULL));
    g_cdd_fail_str_after_last = 4;
    ASSERT_NEQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                  fp, "EFail", &sf_enum_fail, NULL));
    g_cdd_fail_str_after_last = 1;
    ASSERT_NEQ(CDD_C_SUCCESS,
               write_struct_to_cli_argv_func(fp, "EFail", &sf_enum_fail, NULL));
    CDD_STRCPY(sf_enum_fail.fields[0].bit_width,
               sizeof(sf_enum_fail.fields[0].bit_width), "2");
    g_cdd_fail_str_after_last = 1;
    ASSERT_NEQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                  fp, "EFail", &sf_enum_fail, NULL));
    sf_enum_fail.fields[0].bit_width[0] = '\0';
    sf_enum_fail.fields[0].cli_positional = 1;
    g_cdd_fail_str_after_last = 2;
    ASSERT_NEQ(CDD_C_SUCCESS, write_struct_cli_parse_into_func(
                                  fp, "EFail", &sf_enum_fail, NULL));
    sf_enum_fail.fields[0].cli_positional = 0;
    sf_enum_fail.fields[0].serde_flatten = 1;
    g_cdd_fail_str_after_last = 1;
    ASSERT_NEQ(CDD_C_SUCCESS,
               write_struct_to_cli_argv_func(fp, "EFail", &sf_enum_fail, NULL));
    g_cdd_fail_str_after_last = 0;
    g_cdd_last_alloc_err = struct_fields_free(&sf_enum_fail);
  }
#endif

  fclose(fp);
  free(reg.items[0].name);
  free(reg.items[1].name);
  free(reg.items[2].name);
  free(reg.items[3].name);
  free(reg.items);
  g_cdd_last_alloc_err = enum_members_free(&em);
  g_cdd_last_alloc_err = struct_fields_free(&v1sf);
  g_cdd_last_alloc_err = struct_fields_free(&usf);
  g_cdd_last_alloc_err = struct_fields_free(&csf);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  PASS();
}

/**
 * @brief Tests directional scope directives (`@to_json`, `@from_json`,
 * `@to_cli`, `@from_cli`, `[[cdd::...]]`) and directional CLI skips.
 *
 * @return Greatest test result.
 */
TEST test_directional_scope_directives_and_cli_skip(void) {
  struct StructFields sf;
  struct StructField f;
  FILE *fp = NULL;
  JSON_Value *root_val = NULL;
  JSON_Object *schemas_obj = NULL;
  JSON_Object *schema_obj = NULL;
  struct StructFields sf_roundtrip;

  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/* @to_json(rename_all = \"camelCase\") "
                "@from_json(rename_all = \"snake_case\") @to_cli(kebab-case) "
                "@from_cli(rename_all = \"kebab-case\") */",
                &sf));
  ASSERT_EQ(CDD_SERDE_CASE_CAMELCASE, sf.serde_rename_all_ser);
  ASSERT_EQ(CDD_SERDE_CASE_SNAKECASE, sf.serde_rename_all_de);
  ASSERT_EQ(CDD_SERDE_CASE_KEBABCASE, sf.cli_rename_all);
  ASSERT_EQ(1, sf.is_cli_command);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/* @to_json(PascalCase) @from_json(snake_case) */", &sf));

  memset(&f, 0, sizeof(f));
  CDD_STRCPY(f.name, sizeof(f.name), "user_token");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* @cdd to_json(rename = \"outToken\", with = \"ser_tok\", "
                "skip_if = \"null\") from_json(rename = \"inToken\", "
                "with = \"de_tok\") to_cli(rename = \"token-flag\", "
                "case = \"kebab-case\") from_cli(with = \"parse_tok\", "
                "SCREAMING_SNAKE_CASE) */",
                &f));
  ASSERT_STR_EQ("outToken", f.serde_rename_ser);
  ASSERT_STR_EQ("inToken", f.serde_rename_de);
  ASSERT_STR_EQ("ser_tok", f.serde_serialize_with);
  ASSERT_STR_EQ("de_tok", f.serde_deserialize_with);
  ASSERT_STR_EQ("parse_tok", f.cli_value_parser);
  ASSERT_EQ(CDD_SERDE_SKIP_IF_NULL, f.serde_skip_if_kind);
  ASSERT_EQ(1, f.cli_has_long);

  /* Test C23 and scoped skip directives */
  memset(&f, 0, sizeof(f));
  CDD_STRCPY(f.name, sizeof(f.name), "sec_field");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* [[cdd::to_json(skip)]] [[cdd::from_json(skip = false)]] "
                "[[cdd::to_cli(skip)]] [[cdd::from_cli(skip = true)]] "
                "[[cli::short = 's']] [[cdd::rename = \"sec\\\"x\"]] */",
                &f));
  ASSERT_EQ(1, f.serde_skip_serializing);
  ASSERT_EQ(0, f.serde_skip_deserializing);
  ASSERT_EQ(1, f.cli_skip_to_cli);
  ASSERT_EQ(1, f.cli_skip_from_cli);
  ASSERT_EQ('s', f.cli_short);
  ASSERT_STR_EQ("sec\"x", f.serde_rename);

  memset(&f, 0, sizeof(f));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* #[to_json(skip = true)] #[from_json(skip)] "
                "#[to_cli(skip = true)] #[from_cli(skip = false)] "
                "@from_cli(skip) @cli(skip = true) @cdd(skip = true) "
                "@cli(skip) */",
                &f));
  ASSERT_EQ(1, f.serde_skip_serializing);
  ASSERT_EQ(1, f.serde_skip_deserializing);
  ASSERT_EQ(1, f.cli_skip);
  ASSERT_EQ(1, f.cli_skip_to_cli);
  ASSERT_EQ(1, f.cli_skip_from_cli);

  memset(&f, 0, sizeof(f));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment(
                               "/* @cdd cli_skip = true, skip_to_cli = false, "
                               "skip_from_cli = true */",
                               &f));
  ASSERT_EQ(1, f.cli_skip);
  ASSERT_EQ(0, f.cli_skip_to_cli);
  ASSERT_EQ(1, f.cli_skip_from_cli);

  memset(&f, 0, sizeof(f));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* @cdd cli_skip, skip_to_cli, skip_from_cli */", &f));
  ASSERT_EQ(1, f.cli_skip);
  ASSERT_EQ(1, f.cli_skip_to_cli);
  ASSERT_EQ(1, f.cli_skip_from_cli);

  /* Test codegen, schema writer, and schema mapper roundtrip with cli_skip */
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "f_both", "string", NULL, NULL, NULL));
  sf.fields[0].cli_skip = 1;
  sf.fields[0].cli_skip_to_cli = 1;
  sf.fields[0].cli_skip_from_cli = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "f_to_only", "integer", NULL, NULL, NULL));
  sf.fields[1].cli_skip_from_cli = 1;
  sf.fields[1].cli_short = 't';
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "f_from_only", "integer", NULL, NULL, NULL));
  sf.fields[2].cli_skip_to_cli = 1;
  sf.fields[2].cli_short = 'r';
  sf.fields[2].cli_positional = 1;

  sf.cli_allow_windows_slash_flags = 1;
  fp = tmpfile();
  ASSERT(fp != NULL);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_declaration_h(fp, "ScopedCli", &sf, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_cli_all_funcs(fp, "ScopedCli", &sf, NULL));
  fclose(fp);
  sf.cli_allow_windows_slash_flags = 0;

  {
    JSON_Value *_cdd_jv_1 = NULL;
    g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
    root_val = _cdd_jv_1;
  }
  schemas_obj = json_value_get_object(root_val);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_to_json_schema(schemas_obj, "ScopedCli", &sf));
  {
    JSON_Object *_cdd_jo_1 = NULL;
    g_cdd_last_alloc_err =
        cdd_json_object_get_object(schemas_obj, "ScopedCli", &_cdd_jo_1);
    schema_obj = _cdd_jo_1;
  }
  ASSERT(schema_obj != NULL);

  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_roundtrip));
  ASSERT_EQ(CDD_C_SUCCESS, json_object_to_struct_fields(
                               schema_obj, &sf_roundtrip, schemas_obj));
  ASSERT_EQ(3u, sf_roundtrip.size);
  ASSERT_EQ(1, sf_roundtrip.fields[0].cli_skip);
  ASSERT_EQ(1, sf_roundtrip.fields[1].cli_skip_from_cli);
  ASSERT_EQ(0, sf_roundtrip.fields[1].cli_skip_to_cli);
  ASSERT_EQ(1, sf_roundtrip.fields[2].cli_skip_to_cli);
  ASSERT_EQ(0, sf_roundtrip.fields[2].cli_skip_from_cli);

  g_cdd_last_alloc_err = struct_fields_free(&sf_roundtrip);
  g_cdd_last_alloc_err = json_value_free(root_val);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  PASS();
}

/**
 * @brief Tests `cdd_cli_parse_reflected_argv` across all branches.
 *
 * @return Greatest test result.
 */
TEST test_cli_parse_reflected_argv(void) {
  struct TestRefCli {
    const char *input;
    int port;
    size_t max_req;
    int flag;
  } cfg;
  struct cdd_field_info fields[4];
  struct cdd_type_info ti;
  int is_help = 0;
  int first_unk = -1;
  char *argv_test[12];

  memset(fields, 0, sizeof(fields));
  fields[0].name = "input";
  fields[0].wire_name = "input";
  fields[0].kind = CDD_FIELD_KIND_STRING;
  fields[0].offset = offsetof(struct TestRefCli, input);
  fields[0].size = sizeof(const char *);
  fields[0].de_wire_name = "i";

  fields[1].name = "port";
  fields[1].wire_name = "port";
  fields[1].kind = CDD_FIELD_KIND_INTEGER;
  fields[1].offset = offsetof(struct TestRefCli, port);
  fields[1].size = sizeof(int);
  fields[1].de_wire_name = "p";

  fields[2].name = "max_req";
  fields[2].wire_name = "max-req";
  fields[2].kind = CDD_FIELD_KIND_INTEGER;
  fields[2].offset = offsetof(struct TestRefCli, max_req);
  fields[2].size = sizeof(size_t);

  fields[3].name = "flag";
  fields[3].wire_name = "flag";
  fields[3].kind = CDD_FIELD_KIND_BOOLEAN;
  fields[3].offset = offsetof(struct TestRefCli, flag);
  fields[3].size = sizeof(int);

  memset(&ti, 0, sizeof(ti));
  ti.name = "TestRefCli";
  ti.size = sizeof(struct TestRefCli);
  ti.fields = fields;
  ti.n_fields = 4;

  /* Invalid arguments */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_reflected_argv(1, NULL, 0, &ti, &cfg, &is_help,
                                         &first_unk));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_reflected_argv(0, NULL, -1, &ti, &cfg, NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_reflected_argv(0, NULL, 0, NULL, &cfg, NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_reflected_argv(0, NULL, 0, &ti, NULL, NULL, NULL));

  /* Valid flags with =, space-separated, boolean false, unknown, positional,
   * NULL arg */
  memset(&cfg, 0, sizeof(cfg));
  argv_test[0] = NULL;
  argv_test[1] = cdd_test_mut_str("--input=spec.json");
  argv_test[2] = cdd_test_mut_str("-p");
  argv_test[3] = cdd_test_mut_str("9090");
  argv_test[4] = cdd_test_mut_str("--max-req=42");
  argv_test[5] = cdd_test_mut_str("--flag");
  argv_test[6] = cdd_test_mut_str("positional_arg");
  argv_test[7] = cdd_test_mut_str("--unknown-flag");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_parse_reflected_argv(8, argv_test, 0, &ti, &cfg, &is_help,
                                         &first_unk));
  ASSERT_EQ(0, is_help);
  ASSERT_EQ(6, first_unk);
  ASSERT_STR_EQ("spec.json", cfg.input);
  ASSERT_EQ(9090, cfg.port);
  ASSERT_EQ(42u, cfg.max_req);
  ASSERT_EQ(1, cfg.flag);

  /* Boolean =false and =0, long key >= 64 chars, unknown flag first */
  memset(&cfg, 0, sizeof(cfg));
  cfg.flag = 1;
  argv_test[0] = cdd_test_mut_str("--flag=false");
  argv_test[1] = cdd_test_mut_str(
      "--aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=1");
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_reflected_argv(
                               2, argv_test, 0, &ti, &cfg, NULL, &first_unk));
  ASSERT_EQ(0, cfg.flag);
  ASSERT_EQ(1, first_unk);

  cfg.flag = 1;
  argv_test[0] = cdd_test_mut_str("--flag=0");
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_reflected_argv(1, argv_test, 0, &ti,
                                                        &cfg, NULL, NULL));
  ASSERT_EQ(0, cfg.flag);

  cfg.flag = 0;
  argv_test[0] = cdd_test_mut_str("--flag=true");
  argv_test[1] = cdd_test_mut_str("pos1");
  argv_test[2] = cdd_test_mut_str("pos2");
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_reflected_argv(3, argv_test, 0, &ti,
                                                        &cfg, NULL, NULL));
  ASSERT_EQ(1, cfg.flag);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_reflected_argv(
                               3, argv_test, 0, &ti, &cfg, NULL, &first_unk));
  ASSERT_EQ(1, first_unk);

  /* Help flag */
  argv_test[0] = cdd_test_mut_str("--help");
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_reflected_argv(1, argv_test, 0, &ti,
                                                        &cfg, &is_help, NULL));
  ASSERT_EQ(1, is_help);

  argv_test[0] = cdd_test_mut_str("-h");
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_reflected_argv(1, argv_test, 0, &ti,
                                                        &cfg, NULL, NULL));

  /* Missing value for string and integer flags */
  argv_test[0] = cdd_test_mut_str("-i");
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_cli_parse_reflected_argv(1, argv_test, 0, &ti, &cfg, NULL, NULL));

  argv_test[0] = cdd_test_mut_str("-p");
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_cli_parse_reflected_argv(1, argv_test, 0, &ti, &cfg, NULL, NULL));

  PASS();
}

/**
 * @brief Suite for Guided Structured CLI Reflection code generation.
 */
SUITE(codegen_cli_suite) {
  RUN_TEST(test_cli_action_and_hint_parsers);
  RUN_TEST(test_cli_comment_directive_parsing);
  RUN_TEST(test_cli_levenshtein_suggestions);
  RUN_TEST(test_cli_response_file_expansion);
  RUN_TEST(test_cli_codegen_and_schema_roundtrip);
  RUN_TEST(test_cli_sync_code_regeneration);
  RUN_TEST(test_cli_io_and_invalid_arg_branches);
  RUN_TEST(test_cli_struct_exhaustive);
  RUN_TEST(test_directional_scope_directives_and_cli_skip);
  RUN_TEST(test_cli_parse_reflected_argv);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_CLI_SYNC_H */
