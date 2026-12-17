/**
 * @file test_codegen_json_serde.h
 * @brief Exhaustive serde directive, string escaping, int128, and JSONObject
 * codegen tests.
 */

#ifndef TEST_CODEGEN_JSON_SERDE_H
#define TEST_CODEGEN_JSON_SERDE_H

/* clang-format off */
#include "emit/test_codegen_json.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Exhaustive tests for all functions and branches in cdd_serde.c.
 * @return greatest_test_res
 */
TEST test_cdd_serde_exhaustive(void) {
  enum CddSerdeCaseRule rule;
  enum CddCliAction act;
  enum CddCliValueHint hint;
  const char *s = NULL;
  char buf[128];
  struct StructFields sf;
  struct EnumMembers em;

  /* 1. cdd_serde_parse_case_rule & cdd_serde_case_rule_to_str */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_case_rule(NULL, &rule));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_case_rule("none", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_case_rule("none", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_NONE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_case_rule("", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_NONE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_case_rule("snakecase", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_SNAKECASE, rule);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_case_rule("screaming_snakecase", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_SCREAMING_SNAKECASE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_case_rule("kebab_case", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_KEBABCASE, rule);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_case_rule("screaming_kebabcase", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_SCREAMING_KEBABCASE, rule);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_case_rule("screaming_kebab_case", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_SCREAMING_KEBABCASE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_case_rule("traincase", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_TRAINCASE, rule);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_case_rule("train_case", &rule));
  ASSERT_EQ(CDD_SERDE_CASE_TRAINCASE, rule);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_case_rule("unknown_rule", &rule));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_case_rule_to_str(CDD_SERDE_CASE_NONE, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_case_rule_to_str(CDD_SERDE_CASE_NONE, &s));
  ASSERT_STR_EQ("none", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_case_rule_to_str((enum CddSerdeCaseRule)999, &s));
  ASSERT_STR_EQ("none", s);

  /* 2. cdd_cli_parse_action & cdd_cli_action_to_str */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_cli_parse_action(NULL, &act));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_cli_parse_action("auto", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("auto", &act));
  ASSERT_EQ(CDD_CLI_ACTION_AUTO, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("", &act));
  ASSERT_EQ(CDD_CLI_ACTION_AUTO, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("set", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("set_true", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET_TRUE, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("settrue", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET_TRUE, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("true", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET_TRUE, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("set_false", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET_FALSE, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("setfalse", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET_FALSE, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("false", &act));
  ASSERT_EQ(CDD_CLI_ACTION_SET_FALSE, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("count", &act));
  ASSERT_EQ(CDD_CLI_ACTION_COUNT, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("append", &act));
  ASSERT_EQ(CDD_CLI_ACTION_APPEND, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("help", &act));
  ASSERT_EQ(CDD_CLI_ACTION_HELP, act);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_action("version", &act));
  ASSERT_EQ(CDD_CLI_ACTION_VERSION, act);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_action("invalid_act", &act));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_action_to_str(CDD_CLI_ACTION_AUTO, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_SET, &s));
  ASSERT_STR_EQ("set", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_SET_TRUE, &s));
  ASSERT_STR_EQ("set_true", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_SET_FALSE, &s));
  ASSERT_STR_EQ("set_false", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_COUNT, &s));
  ASSERT_STR_EQ("count", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_APPEND, &s));
  ASSERT_STR_EQ("append", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_HELP, &s));
  ASSERT_STR_EQ("help", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_VERSION, &s));
  ASSERT_STR_EQ("version", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str(CDD_CLI_ACTION_AUTO, &s));
  ASSERT_STR_EQ("auto", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_action_to_str((enum CddCliAction)999, &s));
  ASSERT_STR_EQ("auto", s);

  /* 3. cdd_cli_parse_value_hint & cdd_cli_value_hint_to_str */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_value_hint(NULL, &hint));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_value_hint("none", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("none", &hint));
  ASSERT_EQ(CDD_CLI_HINT_NONE, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("", &hint));
  ASSERT_EQ(CDD_CLI_HINT_NONE, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("file", &hint));
  ASSERT_EQ(CDD_CLI_HINT_FILE_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("file_path", &hint));
  ASSERT_EQ(CDD_CLI_HINT_FILE_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("filepath", &hint));
  ASSERT_EQ(CDD_CLI_HINT_FILE_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("dir", &hint));
  ASSERT_EQ(CDD_CLI_HINT_DIR_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("dir_path", &hint));
  ASSERT_EQ(CDD_CLI_HINT_DIR_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("dirpath", &hint));
  ASSERT_EQ(CDD_CLI_HINT_DIR_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("path", &hint));
  ASSERT_EQ(CDD_CLI_HINT_ANY_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("any_path", &hint));
  ASSERT_EQ(CDD_CLI_HINT_ANY_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("anypath", &hint));
  ASSERT_EQ(CDD_CLI_HINT_ANY_PATH, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("cmd", &hint));
  ASSERT_EQ(CDD_CLI_HINT_EXECUTABLE, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("executable", &hint));
  ASSERT_EQ(CDD_CLI_HINT_EXECUTABLE, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("command", &hint));
  ASSERT_EQ(CDD_CLI_HINT_EXECUTABLE, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("url", &hint));
  ASSERT_EQ(CDD_CLI_HINT_URL, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("hostname", &hint));
  ASSERT_EQ(CDD_CLI_HINT_HOSTNAME, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("host", &hint));
  ASSERT_EQ(CDD_CLI_HINT_HOSTNAME, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("username", &hint));
  ASSERT_EQ(CDD_CLI_HINT_USERNAME, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("user", &hint));
  ASSERT_EQ(CDD_CLI_HINT_USERNAME, hint);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_parse_value_hint("email", &hint));
  ASSERT_EQ(CDD_CLI_HINT_EMAIL, hint);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_parse_value_hint("invalid_hint", &hint));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_NONE, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_FILE_PATH, &s));
  ASSERT_STR_EQ("file", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_DIR_PATH, &s));
  ASSERT_STR_EQ("dir", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_ANY_PATH, &s));
  ASSERT_STR_EQ("path", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_EXECUTABLE, &s));
  ASSERT_STR_EQ("executable", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_value_hint_to_str(CDD_CLI_HINT_URL, &s));
  ASSERT_STR_EQ("url", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_HOSTNAME, &s));
  ASSERT_STR_EQ("hostname", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str(CDD_CLI_HINT_USERNAME, &s));
  ASSERT_STR_EQ("username", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_value_hint_to_str(CDD_CLI_HINT_EMAIL, &s));
  ASSERT_STR_EQ("email", s);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cli_value_hint_to_str(CDD_CLI_HINT_NONE, &s));
  ASSERT_STR_EQ("none", s);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cli_value_hint_to_str((enum CddCliValueHint)999, &s));
  ASSERT_STR_EQ("none", s);

  /* 4. cdd_serde_transform_case & cdd_serde_replace_str bounds */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_transform_case(NULL, CDD_SERDE_CASE_NONE, buf, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_transform_case("a", CDD_SERDE_CASE_NONE, NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_transform_case("a", CDD_SERDE_CASE_NONE, buf, 0));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_transform_case("abc", CDD_SERDE_CASE_NONE,
                                                    buf, sizeof(buf)));
  ASSERT_STR_EQ("abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_transform_case("___", CDD_SERDE_CASE_SNAKECASE, buf,
                                     sizeof(buf)));
  ASSERT_STR_EQ("___", buf);
  /* Small buffer truncation in transform_case */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_transform_case(
                               "a_b_c", CDD_SERDE_CASE_SNAKECASE, buf, 3));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_transform_case(
                               "a_b_c", CDD_SERDE_CASE_KEBABCASE, buf, 3));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_transform_case("abc", CDD_SERDE_CASE_LOWERCASE, buf, 2));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_transform_case("abc", CDD_SERDE_CASE_UPPERCASE, buf, 2));
  /* >32 words and >64 char word in serde_split_words */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_transform_case(
                "w1_w2_w3_w4_w5_w6_w7_w8_w9_w10_w11_w12_w13_w14_w15_w16_w17_"
                "w18_w19_w20_w21_w22_w23_w24_w25_w26_w27_w28_w29_w30_w31_w32_"
                "w33_w34_abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"
                "abcdefghijklmnopqrstuvwxyz",
                CDD_SERDE_CASE_SNAKECASE, buf, sizeof(buf)));
  /* digit-to-upper boundary in serde_split_words */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_transform_case("v1Beta2", CDD_SERDE_CASE_SNAKECASE, buf,
                                     sizeof(buf)));
  ASSERT_STR_EQ("v1_beta2", buf);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_replace_str(NULL, "a", "b", buf, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_replace_str("x", "a", "b", NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_replace_str("x", "a", "b", buf, 0));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_replace_str("abc", NULL, "b", buf, sizeof(buf)));
  ASSERT_STR_EQ("abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_replace_str("abc", "", "b", buf, sizeof(buf)));
  ASSERT_STR_EQ("abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_replace_str("abc", "a", NULL, buf, sizeof(buf)));
  ASSERT_STR_EQ("abc", buf);
  /* Small buffer truncation in replace_str */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_replace_str("prefix_match_suffix", "match",
                                                 "longrep", buf, 10));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_replace_str("prefix_match_suffix", "match", "x", buf, 5));

  /* 5. cdd_serde_resolve_field_names & cdd_serde_resolve_enum_member_name */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_field_names(NULL, 0, buf, sizeof(buf), NULL, 0));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_field_names(&sf, 0, buf, sizeof(buf), NULL, 0));
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "my_field", "string", NULL, NULL, NULL);
  CDD_STRCPY(sf.serde_prefix, sizeof(sf.serde_prefix), "pre_");
  CDD_STRCPY(sf.serde_suffix, sizeof(sf.serde_suffix), "_suf");
  sf.serde_rename_all_ser = CDD_SERDE_CASE_UPPERCASE;
  sf.serde_rename_all_de = CDD_SERDE_CASE_LOWERCASE;
  CDD_STRCPY(sf.serde_replace_from, sizeof(sf.serde_replace_from), "_");
  CDD_STRCPY(sf.serde_replace_to, sizeof(sf.serde_replace_to), "-");
  {
    char s_buf[128], d_buf[128];
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_serde_resolve_field_names(&sf, 0, s_buf, sizeof(s_buf), d_buf,
                                            sizeof(d_buf)));
    ASSERT_STR_EQ("PRE-MY-FIELD-SUF", s_buf);
    ASSERT_STR_EQ("pre-my-field-suf", d_buf);
    /* serde_copy_str failure when ser_sz == 0 or de_sz == 0 */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_resolve_field_names(&sf, 0, s_buf, 0, NULL, 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_resolve_field_names(&sf, 0, NULL, 0, d_buf, 0));

    CDD_STRCPY(sf.fields[0].serde_rename_ser,
               sizeof(sf.fields[0].serde_rename_ser), "explicit_ser");
    CDD_STRCPY(sf.fields[0].serde_rename_de,
               sizeof(sf.fields[0].serde_rename_de), "explicit_de");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_serde_resolve_field_names(&sf, 0, s_buf, sizeof(s_buf), d_buf,
                                            sizeof(d_buf)));
    ASSERT_STR_EQ("explicit_ser", s_buf);
    ASSERT_STR_EQ("explicit_de", d_buf);
  }
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  g_cdd_last_alloc_err = enum_members_init(&em);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_enum_member_name(NULL, 0, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_enum_member_name(&em, 0, buf, sizeof(buf)));
  g_cdd_last_alloc_err = enum_members_add(&em, "MY_VAR");
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_enum_member_name(&em, 0, NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_enum_member_name(&em, 0, buf, 0));
  CDD_STRCPY(em.serde_replace_from, sizeof(em.serde_replace_from), "_");
  CDD_STRCPY(em.serde_replace_to, sizeof(em.serde_replace_to), "-");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_resolve_enum_member_name(&em, 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("MY-VAR", buf);
  em.members[0][0] = '\0';
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_resolve_enum_member_name(&em, 0, buf, sizeof(buf)));
  g_cdd_last_alloc_err = enum_members_free(&em);

  /* 6. Container, enum, field, and variant comment parsers */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_container_comment("/* @cdd default */", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_container_comment(NULL, &sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_container_comment("", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/*!< @brief \v\n"
                " * @version "
                "12345678901234567890123456789012345678901234567890123456789012"
                "34567890\n */",
                &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/*!< @summary Sum text \t \n"
                " * @description Desc text \n"
                " * @version 1.2.3 \n"
                " * @infoVersion 2.0.0 \n"
                " * @author Jane \n"
                " * @contact jane@example.com \n"
                " * #[serde(rename = (\"R\\n\\r\\t\\\\x\"), replace_all = "
                "(\"_\" -> \"-\"), rename_all_serialize = \"camelCase\", "
                "rename_all_deserialize = \"snake_case\", prefix = \"p_\", "
                "suffix = \"_s\", tag = \"t\", content = \"c\", default, "
                "untagged)] */",
                &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/* #[command(name = 'app\\'s', bin_name = \"bin\", version = "
                "\"0.2\", author = \"A\", about = \"Ab\", long_about = \"L1\", "
                "long_about = \"L2\", before_help = \"B1\", before_help = "
                "\"B2\", after_help = \"A1\", after_help = \"A2\", "
                "override_usage = \"U\", cli_rename_all = \"kebab-case\", "
                "rename_all = \"snake_case\", rename_all_env = \"UPPERCASE\", "
                "env_prefix = \"EP_\", alias = \"al1\", visible_alias = "
                "\"al2\")] */",
                &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/* #[command(arg_required_else_help = false, "
                "subcommand_required = no, allow_external_subcommands = off, "
                "disable_help_flag = 0, disable_version_flag = true, "
                "disable_help_subcommand = 1, propagate_version = true, "
                "allow_windows_slash_flags = true, allow_response_files = "
                "true, case_insensitive = true)] */",
                &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/* #[clap(version, author, about, long_about, "
                "arg_required_else_help, subcommand_required, "
                "allow_external_subcommands, disable_help_flag, "
                "disable_version_flag, disable_help_subcommand, "
                "propagate_version, allow_windows_slash_flags, "
                "allow_response_files, ignore_case, kebab-case, +)]\n"
                " * #[structopt(cli(name = \"so\"))]\n */",
                &sf));
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  /* Plain docstring fallback, long_about when NULL, and ':' delimiter in
   * container comment */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/*!<\n * @cli(version, long_about: \"LA_init\", "
                "rename(val))\n * Plain brief line\r\n */",
                &sf));
  ASSERT_STR_EQ("Plain brief line", sf.cli_about);
  ASSERT_STR_EQ("0.1.0", sf.cli_version);
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  /* Enum comment parser */
  g_cdd_last_alloc_err = enum_members_init(&em);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_enum_comment("/* @cdd untagged */", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_enum_comment(NULL, &em));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_enum_comment("", &em));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_enum_comment(
                "/* @cdd cli(rename_all = \"kebab-case\", case_insensitive), "
                "replace_all = (\"A\" -> \"B\"), tag = \"t\", content = \"c\", "
                "untagged */",
                &em));
  ASSERT_EQ(CDD_SERDE_CASE_KEBABCASE, em.cli_rename_all);
  ASSERT_EQ(1, em.cli_case_insensitive);
  ASSERT_STR_EQ("A", em.serde_replace_from);
  ASSERT_STR_EQ("B", em.serde_replace_to);
  ASSERT_STR_EQ("t", em.serde_tag);
  ASSERT_STR_EQ("c", em.serde_content);
  ASSERT_EQ(1, em.serde_untagged);
  g_cdd_last_alloc_err = enum_members_free(&em);

  /* Field comment parser */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "__my_opt", "string", NULL, NULL, "existing_desc");
  g_cdd_last_alloc_err = struct_fields_add(&sf, "", "string", NULL, NULL, NULL);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_serde_parse_field_comment("/* @cdd skip */", NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment(NULL, &sf.fields[0]));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment("", &sf.fields[0]));
  /* First call without @brief or docstring so field->description[0] != '\0' &&
   * field->cli_help[0] == '\0' is hit */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* @details Field detail\n"
                " * #[arg(required_if_eq = (\"other\" -> \"val\"), "
                "rename_serialize = \"rs\", rename_deserialize = \"rd\", "
                "case = \"snake_case\", short = false, short = true, short = "
                "'x', short_alias = 'y', visible_short_alias = 'y', "
                "long = false, long = true, long = \"custom-long\")] */",
                &sf.fields[0]));
  /* Also test when field->description[0] != '\0' and field->cli_help[0] != '\0'
   * without dox_brief */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment(
                               "/* @details Second detail */", &sf.fields[0]));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* #[arg(negatable = true, positional = false, index = 0, "
                "last = true, trailing_var_arg = true, value_name = \"VN\", "
                "help = \"H\", long_help = \"LH1\", long_help = \"LH2\", "
                "help_heading = \"HH\", env = true, env = false, env = "
                "\"MY_ENV\", hide_env = true, hide_env_values = true, "
                "default_missing_value = \"dmv\", hide_default_value = "
                "true)] */",
                &sf.fields[0]));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* #[arg(action = \"count\", value_hint = \"file\", "
                "value_delimiter = ';', num_args = \"2\", num_args = \"..=3\", "
                "num_args = \"1..4\", num_args = \"1..\", num_args = \"..=\", "
                "require_equals = true, allow_hyphen_values = true, "
                "global = true, hide = true, exclusive = true, subcommand = "
                "true, flatten = true, required = true)] */",
                &sf.fields[0]));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* #[arg(value_parser = \"vp\", group = \"grp\", "
                "conflicts_with = \"c1\", requires = \"r1\", "
                "required_unless = \"ru1\", skip_serializing_if = \"empty\", "
                "skip_serializing_if = \"is_zero\", skip_serializing_if = "
                "\"fn_sk\", default_fn = \"dfn\", serialize_with = \"sw\", "
                "deserialize_with = \"dw\", +)] */",
                &sf.fields[0]));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* @cdd default, short, long, negatable, positional, last, "
                "trailing_var_arg, env, hide_env, hide_env_values, "
                "hide_default_value, value_delimiter, require_equals, "
                "allow_hyphen_values, global, hidden, exclusive, subcommand, "
                "required, count */",
                &sf.fields[0]));
  /* Test synonym keys, whitespace around paren-wrapped values, and invalid
   * action/hint/case_rule */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* @serde( rename = ( \"val\" ) , replace_all = ( \"a\" : "
                "\"b\" ) ,\n * required_if = ( \"f\" , \"v\" ) , serialize = "
                "\"s\" , deserialize = \"d\" , rename_all = \"bad\" , "
                "short = 0 , short = \"\" , short_alias = \"\" , long = 0 , "
                "long = \"\" , negate_with_no = 1 , env = \"\" , env = 0 ) */",
                &sf.fields[0]));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_field_comment(
                "/* @serde( action = \"bad\" , value_hint = \"bad\" , "
                "delimiter = \"\" , allow_negative_numbers = 1 , hidden = 1 , "
                "required_unless_present = \"u2\" , "
                "skip_serializing_if = \"nullptr\" , "
                "skip_serializing_if = \"is_empty\" , "
                "skip_serializing_if = \"zero\" , "
                "skip_serializing_if = \"\" , default_value = \"dv\" , "
                "default_value_t = \"dvt\" , unknown_key = \"uk\" ) */",
                &sf.fields[0]));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_serde_parse_field_comment(
          "/* @cdd cli(default_value, default_value_t, negate_with_no, "
          "delimiter, allow_negative_numbers, hide, none, unknown_bare), "
          "clap(short_alias = 'a'), structopt(short_alias = 'b'), "
          "command(short_alias = 'c'), arg(short_alias = 'd'), "
          "rewrite = (\"x\" -> \"y\"), visible_alias: \"va\", "
          "cli, short\n * @cdd (\"\n * @cdd rename = (\n * @cdd rename = \n"
          " * @cdd replace = \n */",
          &sf.fields[0]));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_serde_parse_field_comment(
          "/* @cdd to_cli(short_alias = 'a'), from_cli(short_alias = 'a'), "
          "to_json(rename = \"tj\"), from_json(rename = \"fj\") */",
          &sf.fields[0]));
  /* Test long = true when cli_long is already populated */
  CDD_STRCPY(sf.fields[0].cli_long, sizeof(sf.fields[0].cli_long), "already");
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment(
                               "/* @cdd long = true */", &sf.fields[0]));
  /* Fill short_aliases buffer to test capacity check */
  {
    const char *als =
        "/* @cdd short_alias='d', short_alias='e', short_alias='f', "
        "short_alias='g', short_alias='h', short_alias='i', short_alias='j', "
        "short_alias='k', short_alias='l', short_alias='m', short_alias='n', "
        "short_alias='o', short_alias='p', short_alias='q' */";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment(als, &sf.fields[0]));
  }
  /* Test empty field name with env = true, env bare, long = true, short = true
   */
  sf.fields[1].description[0] = '\0';
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_serde_parse_field_comment(
          "/* @brief Brief text\n"
          " * @cdd cli(short = true, long = true, env = true, help = \"H2\", "
          "last = false, trailing_var_arg = false, num_args = \"0..0\")\n"
          " * @cdd env, short, long\n"
          " */",
          &sf.fields[1]));
  /* Test @brief when description and cli_help are already populated */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_field_comment(
                               "/* @brief Ignored brief */", &sf.fields[1]));
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  /* Additional container comment branches (synonyms, invalid rules, unclosed
   * quotes/directives, plain docstrings) */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/** @briefFirstNoSpace\n"
                " * #[unknown_attr(foo)]\n"
                " * #[serde(rewrite_all = (\"a\" -> \"b\"), rewrite = (\"c\" "
                "-> \"d\"), replace = (\"e\" -> \"f\"), usage = \"u\", "
                "case = \"bad\", cli_rename_all = \"bad\", "
                "rename_all_env = \"bad\", ignore_case = 1, "
                "serialize = \"bad\", deserialize = \"bad\", "
                "unknown_kv = \"v\")]\n"
                " * @cli(none, unknown_bare)\n"
                " * @cdd(rename = \"unclosed\n"
                " */",
                &sf));
  /* Container comment when cli_about, cli_version, cli_author, cli_long_about
   * are already set */
  CDD_STRCPY(sf.cli_about, sizeof(sf.cli_about), "PreAbout");
  CDD_STRCPY(sf.cli_version, sizeof(sf.cli_version), "PreVer");
  CDD_STRCPY(sf.cli_author, sizeof(sf.cli_author), "PreAuth");
  sf.cli_long_about = strdup("PreLongAbout");
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment(
                "/** @brief B\n * @details D\n * @version V\n * @author A\n"
                " * @cdd version */",
                &sf));
  /* Unclosed block comment and #[serde( at EOF */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_container_comment(
                               "/** #[serde(rename = \"a\\\")]", &sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_container_comment("/**   */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment("/** @cdd rename = \"a\\", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment("/** @cdd ) */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_container_comment(
                               "/** @cdd a = 1 @cdd b = 2 */", &sf));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_serde_parse_container_comment(
          "/** @brief\n * #[serde(replace = (\"a\" -> \"b\")\n"
          " * @cdd cli, to_cli(name = \"tc\"), from_cli(version = \"1\"), "
          "to_json(camelCase), from_json(snake_case), command, clap, "
          "structopt, rename = \n"
          " * @cdd replace = \"a\" -> \"b\" */",
          &sf));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_container_comment("/**   ", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment("/** @cdd x = 1", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment("/** @cdd x = 1 */", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment("/** @brief:Brief", &sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_parse_container_comment("/** @brief\tBrief", &sf));
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  /* Suffix-only and long prefix/suffix truncation in serde_resolve_single_name
   */
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err = struct_fields_add(
      &sf, "very_long_field_name_012345678901234567890123456789012345",
      "string", NULL, NULL, NULL);
  CDD_STRCPY(sf.serde_suffix, sizeof(sf.serde_suffix),
             "_very_long_suffix_01234567890123456789012345678901234567890123");
  {
    char s_buf[128];
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_resolve_field_names(
                                 &sf, 0, s_buf, sizeof(s_buf), NULL, 0));
    CDD_STRCPY(
        sf.serde_prefix, sizeof(sf.serde_prefix),
        "very_long_prefix_01234567890123456789012345678901234567890123_");
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_resolve_field_names(
                                 &sf, 0, s_buf, sizeof(s_buf), NULL, 0));
  }
  g_cdd_last_alloc_err = struct_fields_free(&sf);

  /* serde_split_words with '-', '.', '\t', and UPPER->UPPER non-boundary */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_serde_transform_case("a-b.c\td_ABC", CDD_SERDE_CASE_SNAKECASE,
                                     buf, sizeof(buf)));

  /* Enum variant comment parser */
  g_cdd_last_alloc_err = enum_members_init(&em);
  g_cdd_last_alloc_err = enum_members_add(&em, "V1");
  {
    char ren[64], rf[64], rt[64];
    int sk = 0, oth = 0;
    enum CddSerdeCaseRule vcase = CDD_SERDE_CASE_NONE;

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(
                  NULL, NULL, 0, &sk, &vcase, rf, sizeof(rf), rt, sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(
                  NULL, ren, 0, &sk, &vcase, rf, sizeof(rf), rt, sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(NULL, ren, sizeof(ren), NULL,
                                                   &vcase, rf, sizeof(rf), rt,
                                                   sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(NULL, ren, sizeof(ren), &sk,
                                                   NULL, rf, sizeof(rf), rt,
                                                   sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(NULL, ren, sizeof(ren), &sk,
                                                   &vcase, NULL, sizeof(rf), rt,
                                                   sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(
                  NULL, ren, sizeof(ren), &sk, &vcase, rf, 0, rt, sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(NULL, ren, sizeof(ren), &sk,
                                                   &vcase, rf, sizeof(rf), NULL,
                                                   sizeof(rt)));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_serde_parse_enum_variant_comment(
                  NULL, ren, sizeof(ren), &sk, &vcase, rf, sizeof(rf), rt, 0));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_enum_variant_comment(
                                 NULL, ren, sizeof(ren), &sk, &vcase, rf,
                                 sizeof(rf), rt, sizeof(rt)));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_serde_parse_enum_variant_comment(
                                 "", ren, sizeof(ren), &sk, &vcase, rf,
                                 sizeof(rf), rt, sizeof(rt)));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_serde_parse_enum_variant_comment_ex(
                  "/* #[serde(other)] @cdd + other, rename = \"v_one\", skip, "
                  "replace = (\"a\" -> \"b\"), alias = \"v1_al\", help = "
                  "\"V help\", hidden, conflicts_with = \"c\", requires = "
                  "\"r\", required_unless = \"u\", long_help = \"lh\" */",
                  ren, sizeof(ren), &sk, &vcase, rf, sizeof(rf), rt, sizeof(rt),
                  &oth, &em, 0));
    ASSERT_STR_EQ("v_one", ren);
    ASSERT_EQ(1, sk);
    ASSERT_EQ(1, oth);
    ASSERT_STR_EQ("a", rf);
    ASSERT_STR_EQ("b", rt);

    /* Variant with hidden only (cli_help empty), skip_serializing only,
     * skip_deserializing only */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_serde_parse_enum_variant_comment_ex(
                  "/* @cdd hidden, skip_serializing */", ren, sizeof(ren), &sk,
                  &vcase, rf, sizeof(rf), rt, sizeof(rt), NULL, &em, 0));
    ASSERT_EQ(1, sk);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_serde_parse_enum_variant_comment_ex(
                  "/* @cdd skip_deserializing */", ren, sizeof(ren), &sk,
                  &vcase, rf, sizeof(rf), rt, sizeof(rt), NULL, NULL, 0));
    ASSERT_EQ(1, sk);
    {
      struct StructField empty_f;
      const char *long_doc =
          "/* @cddx @cdd_not_a_tag @from_form(rename = \"ff\") @to_form(rename "
          "= \"tf\") [[serde::rename = \"sr\"]] #[serde(rename = a[0], "
          "to_form(rename = \"tf2\"), from_form(rename = \"ff2\"), "
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          " = 1, replace = "
          "(\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
          "bbb\" -> "
          "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
          "))] @cli(case = snake_case, kebab-case) */";
      memset(&empty_f, 0, sizeof(empty_f));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_serde_parse_field_comment(long_doc, &empty_f));
    }
  }
  g_cdd_last_alloc_err = enum_members_free(&em);

  /* Escape helpers edge cases */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_escape_json_c_str("a", NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_escape_json_c_str("a", buf, 0));
  /* Control char when pos + 6 >= out_sz, and normal truncation */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_escape_json_c_str("\x01", buf, 6));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_escape_json_c_str("abcdef", buf, 3));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_escape_comment_str("a", NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_escape_comment_str("a", buf, 0));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_escape_comment_str("a\\b*c\nd\re\t", buf, sizeof(buf)));
  ASSERT_STR_EQ("a\\\\b*c\\nd\\re\\t", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_escape_comment_str("abcdef", buf, 3));

#ifdef CDD_BUILD_TESTS
  /* OOM tests for container, enum, field, and variant comment parsers */
  {
    int k;
    for (k = 1; k <= 12; ++k) {
      struct StructFields sf_oom;
      struct EnumMembers em_oom;
      char ren[64], rf[64], rt[64];
      int sk = 0, oth = 0;
      enum CddSerdeCaseRule vcase = CDD_SERDE_CASE_NONE;

      g_cdd_last_alloc_err = struct_fields_init(&sf_oom);
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_oom, "f", "string", NULL, NULL, NULL);
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err = cdd_serde_parse_container_comment(
          "/* @details D\n * @cdd long_about = \"L\", before_help = \"B\", "
          "after_help = \"A\", alias = \"al\" */",
          &sf_oom);
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err = cdd_serde_parse_field_comment(
          "/* @cdd long_help = \"LH\", alias = \"a\", conflicts_with = \"c\", "
          "requires = \"r\", required_unless = \"u\" */",
          &sf_oom.fields[0]);
      g_cdd_strdup_fail = 0;
      g_cdd_last_alloc_err = struct_fields_free(&sf_oom);

      g_cdd_last_alloc_err = enum_members_init(&em_oom);
      g_cdd_last_alloc_err = enum_members_add(&em_oom, "V1");
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err =
          cdd_serde_parse_enum_comment("/* @details D */", &em_oom);
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err = cdd_serde_parse_enum_variant_comment_ex(
          "/* @details D\n * @cdd alias = \"a\", conflicts_with = \"c\", "
          "requires = \"r\", required_unless = \"u\", help = \"h\" */",
          ren, sizeof(ren), &sk, &vcase, rf, sizeof(rf), rt, sizeof(rt), &oth,
          &em_oom, 0);
      g_cdd_strdup_fail = 0;
      g_cdd_last_alloc_err = enum_members_free(&em_oom);
    }
    /* Test enum_member_set_cli_meta failure when member_idx is out of bounds */
    {
      struct EnumMembers em_oob;
      char ren[64], rf[64], rt[64];
      int sk = 0;
      enum CddSerdeCaseRule vcase = CDD_SERDE_CASE_NONE;
      g_cdd_last_alloc_err = enum_members_init(&em_oob);
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_serde_parse_enum_variant_comment_ex(
                    "/* @cdd help = \"h\" */", ren, sizeof(ren), &sk, &vcase,
                    rf, sizeof(rf), rt, sizeof(rt), NULL, &em_oob, 99));
      g_cdd_last_alloc_err = enum_members_free(&em_oob);
    }

    /* Step-fail sweeps across all serde lexer, case, container & field paths */
    {
      const char *cont_parts[3] = {
          "/** @brief B\n * @details D\n * @version 1.0\n * @author Auth\n"
          " * @cdd +(cli(rename_all = \"camelCase\")) + "
          "replace_all = (\"_\" -> \"-\"), rename = \"R\", name = \"N\", "
          "bin_name = \"BN\", version = \"2.0\", author = \"A2\", "
          "about = \"Ab\", long_about = \"LA\", before_help = \"BH\", "
          "after_help = \"AH\", usage = \"U\" */",
          "/* @cdd cli_rename_all = \"kebab-case\", "
          "rename_all = \"snake_case\", rename_all_env = \"UPPERCASE\", "
          "env_prefix = \"EP_\", alias = \"al\", "
          "arg_required_else_help = true, subcommand_required = true, "
          "allow_external_subcommands = true, disable_help_flag = true, "
          "disable_version_flag = true */",
          "/* @cdd disable_help_subcommand = true, propagate_version = true, "
          "allow_windows_slash_flags = true, allow_response_files = true, "
          "case_insensitive = true, rename_all_serialize = \"camelCase\", "
          "rename_all_deserialize = \"snake_case\", prefix = \"p_\", "
          "suffix = \"_s\", tag = \"t\", content = \"c\", "
          "snake_case, unknown_flag */"};
      const char *fld_parts[4] = {
          "/** @brief FB\n * @details FD\n"
          " * @cdd +(to_json(rename = \"rj\", with = \"wj\"), "
          "from_json(rename = \"rfj\", with = \"wfj\"), "
          "cli(rename = \"rc\", case = \"kebab-case\", with = \"wc\", "
          "kebab-case)) + replace = (\"_\" -> \"-\"), "
          "required_if = (\"f\" -> \"v\"), rename = \"r\", "
          "rename_serialize = \"rs\", rename_deserialize = \"rd\" */",
          "/* @cdd case = \"camelCase\", alias = \"a\", short = true, "
          "short_alias = \"x\", long = \"lng\", negatable = true, "
          "positional = true, last = true, trailing_var_arg = true, "
          "value_name = \"VN\", help = \"H\", long_help = \"LH\", "
          "help_heading = \"HH\", env = true, env = \"EV\", "
          "hide_env = true, hide_env_values = true */",
          "/* @cdd default_missing_value = \"dm\", hide_default_value = true, "
          "action = \"count\", value_hint = \"file\", num_args = \"1..=3\", "
          "require_equals = true, allow_hyphen_values = true, "
          "global = true, hidden = true, exclusive = true, subcommand = true, "
          "flatten = true, required = true, value_parser = \"vp\", "
          "group = \"g\" */",
          "/* @cdd conflicts_with = \"cw\", requires = \"rq\", "
          "required_unless = \"ru\", skip = false, cli_skip = false, "
          "skip_to_cli = false, skip_from_cli = false, skip_if = \"null\", "
          "skip_if = \"my_pred\", default = \"dv\", default_fn = \"dfn\", "
          "with = \"w\", serialize_with = \"sw\", deserialize_with = \"dw\", "
          "c_type = \"int\", nullable_ptr = true, short, long, env, "
          "snake_case, unknown_bare */"};
      int pi;

      for (pi = 0; pi < 3; ++pi) {
        for (k = 1; k <= 300; ++k) {
          struct StructFields s_step;
          cdd_c_error_t s_rc;
          g_cdd_last_alloc_err = struct_fields_init(&s_step);
          g_cdd_step_fail = k;
          s_rc = cdd_serde_parse_container_comment(cont_parts[pi], &s_step);
          g_cdd_step_fail = 0;
          g_cdd_last_alloc_err = struct_fields_free(&s_step);
          if (s_rc == CDD_C_SUCCESS)
            break;
        }
      }
      for (k = 1; k <= 30; ++k) {
        struct StructFields s_step;
        cdd_c_error_t s_rc;
        g_cdd_last_alloc_err = struct_fields_init(&s_step);
        g_cdd_step_fail = k;
        s_rc = cdd_serde_parse_container_comment("/* @cdd version */", &s_step);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = struct_fields_free(&s_step);
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      for (k = 1; k <= 120; ++k) {
        struct EnumMembers e_step;
        cdd_c_error_t s_rc;
        g_cdd_last_alloc_err = enum_members_init(&e_step);
        g_cdd_step_fail = k;
        s_rc = cdd_serde_parse_enum_comment(
            "/* @cdd replace_all = (\"a\" -> \"b\"), tag = \"t\", "
            "content = \"c\", untagged */",
            &e_step);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = enum_members_free(&e_step);
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      for (pi = 0; pi < 4; ++pi) {
        for (k = 1; k <= 350; ++k) {
          struct StructFields s_step;
          cdd_c_error_t s_rc;
          g_cdd_last_alloc_err = struct_fields_init(&s_step);
          g_cdd_last_alloc_err = struct_fields_add(&s_step, "my_field",
                                                   "string", NULL, NULL, NULL);
          g_cdd_step_fail = k;
          s_rc =
              cdd_serde_parse_field_comment(fld_parts[pi], &s_step.fields[0]);
          g_cdd_step_fail = 0;
          g_cdd_last_alloc_err = struct_fields_free(&s_step);
          if (s_rc == CDD_C_SUCCESS)
            break;
        }
      }
      for (k = 1; k <= 120; ++k) {
        struct StructField f_step;
        cdd_c_error_t s_rc;
        memset(&f_step, 0, sizeof(f_step));
        g_cdd_step_fail = k;
        s_rc = cdd_serde_parse_field_comment(
            "/* @cdd help = \"H\", env = true, env */", &f_step);
        g_cdd_step_fail = 0;
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      for (k = 1; k <= 120; ++k) {
        struct StructField f_step;
        cdd_c_error_t s_rc;
        memset(&f_step, 0, sizeof(f_step));
        CDD_STRCPY(f_step.name, sizeof(f_step.name), "my_flag");
        g_cdd_step_fail = k;
        s_rc = cdd_serde_parse_field_comment("/* @cdd long = true */", &f_step);
        g_cdd_step_fail = 0;
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      for (k = 1; k <= 120; ++k) {
        struct StructField f_step;
        cdd_c_error_t s_rc;
        memset(&f_step, 0, sizeof(f_step));
        CDD_STRCPY(f_step.name, sizeof(f_step.name), "my_flag");
        g_cdd_step_fail = k;
        s_rc = cdd_serde_parse_field_comment("/* @cdd long */", &f_step);
        g_cdd_step_fail = 0;
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      for (k = 1; k <= 250; ++k) {
        struct EnumMembers e_step;
        char ren[64], rf[64], rt[64];
        int sk = 0, oth = 0;
        enum CddSerdeCaseRule vcase = CDD_SERDE_CASE_NONE;
        cdd_c_error_t s_rc;
        g_cdd_last_alloc_err = enum_members_init(&e_step);
        g_cdd_last_alloc_err = enum_members_add(&e_step, "V1");
        g_cdd_step_fail = k;
        s_rc = cdd_serde_parse_enum_variant_comment_ex(
            "/* @cdd + other, rename = \"vr\", replace = (\"a\" -> \"b\"), "
            "alias = \"va\", help = \"vh\" */",
            ren, sizeof(ren), &sk, &vcase, rf, sizeof(rf), rt, sizeof(rt), &oth,
            &e_step, 0);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = enum_members_free(&e_step);
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      /* Direct step-fail checks on cdd_serde.c resolvers & helpers */
      {
        const char *os = NULL;
        struct StructFields r_sf;
        struct EnumMembers r_em;
        char s_out[64], d_out[64];

        for (k = 1; k <= 2; ++k) {
          g_cdd_step_fail = k;
          g_cdd_last_alloc_err =
              cdd_serde_case_rule_to_str(CDD_SERDE_CASE_NONE, &os);
          g_cdd_step_fail = k;
          g_cdd_last_alloc_err =
              cdd_cli_action_to_str(CDD_CLI_ACTION_AUTO, &os);
          g_cdd_step_fail = k;
          g_cdd_last_alloc_err =
              cdd_cli_value_hint_to_str(CDD_CLI_HINT_NONE, &os);
          g_cdd_step_fail = k;
          g_cdd_last_alloc_err = cdd_escape_json_c_str("a", s_out, 8);
          g_cdd_step_fail = k;
          g_cdd_last_alloc_err = cdd_escape_comment_str("a", s_out, 8);
          g_cdd_step_fail = 0;
        }

        for (k = 1; k <= 20; ++k) {
          g_cdd_step_fail = k;
          if (cdd_serde_transform_case("a_b", CDD_SERDE_CASE_SNAKECASE, s_out,
                                       sizeof(s_out)) == CDD_C_SUCCESS) {
            g_cdd_step_fail = 0;
            break;
          }
          g_cdd_step_fail = 0;
        }
        for (k = 1; k <= 20; ++k) {
          g_cdd_step_fail = k;
          if (cdd_serde_transform_case("___", CDD_SERDE_CASE_SNAKECASE, s_out,
                                       sizeof(s_out)) == CDD_C_SUCCESS) {
            g_cdd_step_fail = 0;
            break;
          }
          g_cdd_step_fail = 0;
        }

        g_cdd_last_alloc_err = struct_fields_init(&r_sf);
        g_cdd_last_alloc_err =
            struct_fields_add(&r_sf, "alpha_beta", "string", NULL, NULL, NULL);
        g_cdd_last_alloc_err =
            struct_fields_add(&r_sf, "gamma_delta", "string", NULL, NULL, NULL);
        CDD_STRCPY(r_sf.serde_prefix, sizeof(r_sf.serde_prefix), "p_");
        CDD_STRCPY(r_sf.serde_suffix, sizeof(r_sf.serde_suffix), "_s");
        r_sf.serde_rename_all = CDD_SERDE_CASE_CAMELCASE;
        CDD_STRCPY(r_sf.serde_replace_from, sizeof(r_sf.serde_replace_from),
                   "_");
        CDD_STRCPY(r_sf.serde_replace_to, sizeof(r_sf.serde_replace_to), "-");
        r_sf.fields[0].serde_case = CDD_SERDE_CASE_SNAKECASE;
        CDD_STRCPY(r_sf.fields[0].serde_replace_from,
                   sizeof(r_sf.fields[0].serde_replace_from), "a");
        CDD_STRCPY(r_sf.fields[0].serde_replace_to,
                   sizeof(r_sf.fields[0].serde_replace_to), "b");

        for (k = 1; k <= 40; ++k) {
          cdd_c_error_t s_rc;
          g_cdd_step_fail = k;
          s_rc = cdd_serde_resolve_field_names(&r_sf, 0, s_out, sizeof(s_out),
                                               d_out, sizeof(d_out));
          g_cdd_step_fail = 0;
          if (s_rc == CDD_C_SUCCESS)
            break;
        }
        for (k = 1; k <= 40; ++k) {
          cdd_c_error_t s_rc;
          g_cdd_step_fail = k;
          s_rc = cdd_serde_resolve_field_names(&r_sf, 1, s_out, sizeof(s_out),
                                               d_out, sizeof(d_out));
          g_cdd_step_fail = 0;
          if (s_rc == CDD_C_SUCCESS)
            break;
        }
        g_cdd_last_alloc_err = struct_fields_free(&r_sf);

        g_cdd_last_alloc_err = enum_members_init(&r_em);
        g_cdd_last_alloc_err = enum_members_add(&r_em, "MY_VAR");
        r_em.serde_rename_all = CDD_SERDE_CASE_KEBABCASE;
        CDD_STRCPY(r_em.serde_replace_from, sizeof(r_em.serde_replace_from),
                   "-");
        CDD_STRCPY(r_em.serde_replace_to, sizeof(r_em.serde_replace_to), "_");
        for (k = 1; k <= 30; ++k) {
          cdd_c_error_t s_rc;
          g_cdd_step_fail = k;
          s_rc = cdd_serde_resolve_enum_member_name(&r_em, 0, s_out,
                                                    sizeof(s_out));
          g_cdd_step_fail = 0;
          if (s_rc == CDD_C_SUCCESS)
            break;
        }
        g_cdd_last_alloc_err = enum_members_free(&r_em);
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Verifies that write_struct_to_json_func and cdd_json_escape_str
 * properly escape quotes, backslashes, and control characters in string fields
 * and string arrays, including OOM branches.
 * @return greatest_test_res
 */
TEST test_json_string_escaping_and_oom(void) {
  struct StructFields sf;
  FILE *tmp = NULL;
  char *content = NULL;
  long sz = 0;
  char *esc = NULL;

  /* 1. Direct cdd_json_escape_str unit tests */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_escape_str(NULL, &esc));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_escape_str("abc", NULL));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_escape_str(
                               "hello \"world\" \\ \b\f\n\r\t\x01\x1f!", &esc));
  ASSERT(esc != NULL);
  ASSERT_STR_EQ("hello \\\"world\\\" \\\\ \\b\\f\\n\\r\\t\\u0001\\u001f!", esc);
  C_CDD_FREE(esc);
  esc = NULL;

#ifdef CDD_BUILD_TESTS
  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_json_escape_str("hello \"world\"", &esc));
  g_cdd_alloc_fail = 0;
#endif

  /* 2. Verify write_struct_to_json_func emits escaping for string fields
   * (pointer and fixed array) and string array elements */
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "msg", "string", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "fixed_msg", "string", NULL, NULL, NULL));
  sf.fields[1].fixed_array_len = 16;
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "lines", "array", "string", NULL, NULL));

  tmp = cdd_test_tmpfile_global();
  ASSERT(tmp != NULL);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_to_json_func(tmp, "EscModel", &sf, NULL));

  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)calloc(1, (size_t)sz + 1);
  ASSERT(content != NULL);
  if (fread(content, 1, (size_t)sz, tmp)) {
  }

  ASSERT(strstr(content, "_cdd_json_escape_str(const char *s, char **out)"));
  ASSERT(strstr(content, "_cdd_json_escape_str(obj->msg, &_esc)"));
  ASSERT(strstr(content, "_cdd_json_escape_str(obj->fixed_msg, &_esc)"));
  ASSERT(strstr(content, "_cdd_json_escape_str(obj->lines[i], &_esc)"));
  ASSERT(strstr(content, "else if (c < 0x20)"));

  free(content);
  fclose(tmp);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  PASS();
}

/**
 * @brief Verifies 64-bit and 128-bit integer field codegen in
 * write_struct_to_json_func and write_struct_from_jsonObject_func.
 * @return greatest_test_res
 */
TEST test_json_int64_and_int128_codegen(void) {
  struct StructFields sf;
  FILE *tmp = NULL;
  char *content = NULL;
  long sz = 0;
  int k;

  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "id64", "int64_t", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "id64_alt", "int64", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "id64_fmt", "integer", NULL, NULL, NULL));
  CDD_STRCPY(sf.fields[sf.size - 1].format,
             sizeof(sf.fields[sf.size - 1].format), "int64");
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "u64", "uint64_t", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "u64_alt", "uint64", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "u64_fmt", "integer", NULL, NULL, NULL));
  CDD_STRCPY(sf.fields[sf.size - 1].format,
             sizeof(sf.fields[sf.size - 1].format), "uint64");
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "i128", "cdd_int128_t", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "i128_alt", "int128", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "u128", "cdd_uint128_t", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "u128_alt", "uint128", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "fix_empty", "string", NULL, NULL, NULL));
  sf.fields[sf.size - 1].fixed_array_len = 8;
  sf.fields[sf.size - 1].serde_skip_if_kind = CDD_SERDE_SKIP_IF_EMPTY;
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "ro_bf_def", "integer", NULL, NULL, "4"));
  sf.fields[sf.size - 1].read_only = 1;
  CDD_STRCPY(sf.fields[sf.size - 1].serde_default_fn,
             sizeof(sf.fields[sf.size - 1].serde_default_fn), "def_bf_fn");
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "ro_fix_str", "string", NULL, "abc", NULL));
  sf.fields[sf.size - 1].read_only = 1;
  sf.fields[sf.size - 1].fixed_array_len = 8;
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "bf_de_with", "integer", NULL, NULL, "4"));
  CDD_STRCPY(sf.fields[sf.size - 1].serde_deserialize_with,
             sizeof(sf.fields[sf.size - 1].serde_deserialize_with),
             "custom_bf_de");
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "bf_int_def", "integer", NULL, NULL, "4"));
  CDD_STRCPY(sf.fields[sf.size - 1].serde_default_fn,
             sizeof(sf.fields[sf.size - 1].serde_default_fn), "def_bf_int");
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "bf_bool", "boolean", NULL, NULL, "1"));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "bf_bool_def", "boolean", NULL, NULL, "1"));
  CDD_STRCPY(sf.fields[sf.size - 1].serde_default_fn,
             sizeof(sf.fields[sf.size - 1].serde_default_fn), "def_bf_bool");
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "str_def_fn", "string", NULL, NULL, NULL));
  CDD_STRCPY(sf.fields[sf.size - 1].serde_default_fn,
             sizeof(sf.fields[sf.size - 1].serde_default_fn), "def_str_fn");
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "bf_enum", "enum",
                                             "#/definitions/E", NULL, "2"));
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "arr_bool_fix", "array",
                                             "boolean", NULL, NULL));
  sf.fields[sf.size - 1].fixed_array_len = 2;
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "arr_num_fix", "array",
                                             "number", NULL, NULL));
  sf.fields[sf.size - 1].fixed_array_len = 2;
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "arr_str_fix", "array",
                                             "string", NULL, NULL));
  sf.fields[sf.size - 1].fixed_array_len = 2;
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "arr_sub_fix", "array",
                                             "#/definitions/Sub", NULL, NULL));
  sf.fields[sf.size - 1].fixed_array_len = 2;
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "arr_bool_dyn", "array",
                                             "boolean", NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, struct_fields_add(&sf, "arr_num_dyn", "array",
                                             "number", NULL, NULL));

  tmp = cdd_test_tmpfile_global();
  ASSERT(tmp != NULL);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_to_json_func(tmp, "BigNums", &sf, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_from_jsonObject_func(tmp, "BigNums", &sf, NULL));

  for (k = 0; k < 120; ++k) {
    cdd_c_error_t rc_io;
    g_fail_io_after = k;
    g_io_calls = 0;
    rc_io = write_struct_to_json_func(tmp, "BigNums", &sf, NULL);
    g_fail_io_after = -1;
    if (rc_io == CDD_C_SUCCESS)
      break;
  }
  for (k = 0; k < 120; ++k) {
    cdd_c_error_t rc_io;
    g_fail_io_after = k;
    g_io_calls = 0;
    rc_io = write_struct_from_jsonObject_func(tmp, "BigNums", &sf, NULL);
    g_fail_io_after = -1;
    if (rc_io == CDD_C_SUCCESS)
      break;
  }
#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_str_after_last;
    g_cdd_fail_str_after_last = 2;
    ASSERT_NEQ(CDD_C_SUCCESS,
               write_struct_from_jsonObject_func(tmp, "BigNums", &sf, NULL));
    g_cdd_fail_str_after_last = 0;
  }
#endif

  rewind(tmp);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_to_json_func(tmp, "BigNums", &sf, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_from_jsonObject_func(tmp, "BigNums", &sf, NULL));

  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)calloc(1, (size_t)sz + 1);
  ASSERT(content != NULL);
  if (fread(content, 1, (size_t)sz, tmp)) {
  }

  ASSERT(strstr(content, "cdd_json_value_init_int128(obj->i128, &_v128)"));
  ASSERT(strstr(content, "cdd_json_value_init_uint128(obj->u128, &_v128)"));
  ASSERT(strstr(content,
                "cdd_json_object_get_int64(jsonObject, \"id64\", &ret->id64)"));
  ASSERT(strstr(content,
                "cdd_json_object_get_uint64(jsonObject, \"u64\", &ret->u64)"));
  ASSERT(strstr(
      content, "cdd_json_object_get_int128(jsonObject, \"i128\", &ret->i128)"));
  ASSERT(
      strstr(content,
             "cdd_json_object_get_uint128(jsonObject, \"u128\", &ret->u128)"));

  free(content);
  fclose(tmp);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  PASS();
}

/**
 * @brief Tests `write_struct_to_jsonObject_func` emission for all field types
 * and error paths.
 *
 * @return Greatest test result.
 */
TEST test_json_to_jsonObject_codegen(void) {
  struct StructFields sf;
  struct CodegenJsonConfig cfg;
  FILE *tmp = cdd_test_tmpfile_global();
  char *content = NULL;
  long sz;
  int io_step;

  ASSERT(tmp != NULL);
  memset(&cfg, 0, sizeof(cfg));
  cfg.guard_macro = "GUARD_DOM_TO_JSON";

  g_cdd_last_alloc_err = struct_fields_init(&sf);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            write_struct_to_jsonObject_func(NULL, "DomModel", &sf, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            write_struct_to_jsonObject_func(tmp, NULL, &sf, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            write_struct_to_jsonObject_func(tmp, "DomModel", NULL, NULL));

  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "id64", "int64", NULL, NULL, NULL);
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "fmt_i64", "integer", NULL, NULL, NULL));
#if defined(_MSC_VER)
  strcpy_s(sf.fields[sf.size - 1].format, sizeof(sf.fields[sf.size - 1].format),
           "int64");
#else
  strcpy(sf.fields[sf.size - 1].format, "int64");
#endif
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "u64", "uint64", NULL, NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS,
            struct_fields_add(&sf, "fmt_u64", "integer", NULL, NULL, NULL));
#if defined(_MSC_VER)
  strcpy_s(sf.fields[sf.size - 1].format, sizeof(sf.fields[sf.size - 1].format),
           "uint64");
#else
  strcpy(sf.fields[sf.size - 1].format, "uint64");
#endif
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "i128", "int128", NULL, NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "u128", "uint128", NULL, NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "count", "integer", NULL, NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "score", "number", NULL, NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "active", "boolean", NULL, NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "label", "string", NULL, NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "fixed_str", "string", NULL, NULL, NULL);
  sf.fields[sf.size - 1].fixed_array_len = 16;
  g_cdd_last_alloc_err = struct_fields_add(
      &sf, "sub", "object", "#/components/schemas/Sub", NULL, NULL);
  g_cdd_last_alloc_err = struct_fields_add(
      &sf, "status", "enum", "#/components/schemas/Status", NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "nums", "array", "integer", NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "floats", "array", "number", NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "flags", "array", "boolean", NULL, NULL);
  sf.fields[sf.size - 1].fixed_array_len = 4;
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "tags", "array", "string", NULL, NULL);
  g_cdd_last_alloc_err = struct_fields_add(
      &sf, "items", "array", "#/components/schemas/Item", NULL, NULL);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "secret", "string", NULL, NULL, NULL);
  sf.fields[sf.size - 1].write_only = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "skipped", "string", NULL, NULL, NULL);
  sf.fields[sf.size - 1].serde_skip = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "skip_ser", "string", NULL, NULL, NULL);
  sf.fields[sf.size - 1].serde_skip_serializing = 1;
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "unk", "custom_unknown", NULL, NULL, NULL);

  for (io_step = 0; io_step <= 45; ++io_step) {
    cdd_c_error_t rc_io;
    rewind(tmp);
    g_io_calls = 0;
    g_fail_io_after = io_step;
    rc_io = write_struct_to_jsonObject_func(tmp, "DomModel", &sf, &cfg);
    g_fail_io_after = -1;
    if (rc_io == CDD_C_SUCCESS)
      break;
  }

  rewind(tmp);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_to_jsonObject_func(tmp, "DomModel", &sf, NULL));
  rewind(tmp);
  ASSERT_EQ(CDD_C_SUCCESS,
            write_struct_to_jsonObject_func(tmp, "DomModel", &sf, &cfg));
  fseek(tmp, 0, SEEK_END);
  sz = ftell(tmp);
  rewind(tmp);
  content = (char *)calloc(1, (size_t)sz + 1);
  ASSERT(content != NULL);
  if (fread(content, 1, (size_t)sz, tmp)) {
  }

  ASSERT(strstr(content, "DomModel_to_jsonObject"));
  ASSERT(strstr(content, "cdd_json_object_set_int64"));
  ASSERT(strstr(content, "cdd_json_object_set_uint64"));
  ASSERT(strstr(content, "cdd_json_object_set_int128"));
  ASSERT(strstr(content, "cdd_json_object_set_uint128"));
  ASSERT(strstr(content, "cdd_json_object_set_number"));
  ASSERT(strstr(content, "cdd_json_object_set_boolean"));
  ASSERT(strstr(content, "cdd_json_object_set_string"));
  ASSERT(strstr(content, "Sub_to_jsonObject"));
  ASSERT(strstr(content, "Status_to_str"));
  ASSERT(strstr(content, "Item_to_jsonObject"));

  free(content);
  fclose(tmp);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  PASS();
}

/**
 * @brief codegen_json_suite
 */

SUITE(codegen_json_suite) {
  RUN_TEST(test_json_to_plain);
  RUN_TEST(test_json_from_plain);
  RUN_TEST(test_json_recursive_obj);
  RUN_TEST(test_json_array_logic);
  RUN_TEST(test_json_guards);
  RUN_TEST(test_struct_array_from_json);
  RUN_TEST(test_json_null_args);
  RUN_TEST(test_standalone_json_func);
  RUN_TEST(test_serde_case_and_replace_engine);
  RUN_TEST(test_serde_comment_parsing_and_codegen);
  RUN_TEST(test_serde_inspector_and_schema_roundtrip);
  RUN_TEST(test_serde_sum_types_enum_other_and_deepcopy);
  RUN_TEST(test_cdd_serde_exhaustive);
  RUN_TEST(test_json_string_escaping_and_oom);
  RUN_TEST(test_json_int64_and_int128_codegen);
  RUN_TEST(test_json_to_jsonObject_codegen);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_JSON_SERDE_H */
