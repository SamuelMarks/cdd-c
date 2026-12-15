/**
 * @file multicall.c
 * @brief Multicall applet cross-TU external-symbol discovery, CST-aware
 * identifier prefixing (`--multicall-prefix`), and `main` entry-point signature
 * normalization (`--rename-main` / `--normalize-main-signature`).
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "cdd_cst_transform.h"
#include "transformers/c_lowering/c_lowering_internal.h"
#include <string.h>
/* clang-format on */

/** @brief Keyword flag: `__attribute__`, `__attribute`, or `__declspec`. */
#define MC_KW_ATTR (1u << 0)
/** @brief Keyword flag: `extern`. */
#define MC_KW_EXTERN (1u << 1)
/** @brief Keyword flag: `static` or BSD `STATIC`. */
#define MC_KW_STATIC (1u << 2)
/** @brief Keyword flag: `typedef`. */
#define MC_KW_TYPEDEF (1u << 3)
/** @brief Keyword flag: `void`. */
#define MC_KW_VOID (1u << 4)
/** @brief Keyword flag: `const`, `__const`, or `__const__`. */
#define MC_KW_CONST (1u << 5)
/** @brief Keyword flag: `inline`, `__inline`, or `__inline__`. */
#define MC_KW_INLINE (1u << 6)
/** @brief Keyword flag: `struct`, `union`, or `enum`. */
#define MC_KW_AGG (1u << 7)
/** @brief Keyword flag: C control-flow or `sizeof` keyword. */
#define MC_KW_CTRL (1u << 8)
/** @brief Keyword flag: built-in C declaration specifier. */
#define MC_KW_DECL_SPEC (1u << 9)
/** @brief Keyword flag: FreeBSD `__unused`. */
#define MC_KW_UNUSED (1u << 10)
/** @brief Token flag: ternary `?` operator. */
#define MC_KW_QUESTION (1u << 11)
/** @brief Identifier flag: `main`. */
#define MC_KW_MAIN (1u << 12)

/** @brief Branch-minimal predicate: non-zero if `tk` is wiped or a `#...`
 * directive. */
#define MC_IS_SKIP_TOK(tk) (((tk)->length == 0u) | ((tk)->start[0] == '#'))

/** @brief Branch-minimal `#define` body whitespace/continuation predicate. */
#define MC_IS_DEF_WS(c)                                                        \
  (((c) == ' ') | ((c) == '\t') | ((c) == '\r') | ((c) == '\n') | ((c) == '\\'))

/** @brief Branch-minimal C statement boundary token kind predicate. */
#define MC_IS_STMT_BOUNDARY(k)                                                 \
  (((k) == CDD_TOKEN_SEMICOLON) | ((k) == CDD_TOKEN_LBRACE) |                  \
   ((k) == CDD_TOKEN_RBRACE) | ((k) == CDD_TOKEN_COLON))

/**
 * @brief Table entry mapping token spelling to `MC_KW_*` classification flags.
 */
struct mc_kw_entry_t {
  const char *name;   /**< Exact token text */
  size_t len;         /**< Byte length of `name` */
  unsigned int flags; /**< Bitmask of `MC_KW_*` flags */
};

/** @brief Unified C keyword and special-token classification table. */
static const struct mc_kw_entry_t k_mc_kw_table[] = {
    {"__attribute__", 13u, MC_KW_ATTR},
    {"__attribute", 11u, MC_KW_ATTR},
    {"__declspec", 10u, MC_KW_ATTR},
    {"__unused", 8u, MC_KW_UNUSED},
    {"?", 1u, MC_KW_QUESTION},
    {"main", 4u, MC_KW_MAIN},
    {"typedef", 7u, MC_KW_TYPEDEF},
    {"extern", 6u, MC_KW_EXTERN | MC_KW_DECL_SPEC},
    {"static", 6u, MC_KW_STATIC | MC_KW_DECL_SPEC},
    {"STATIC", 6u, MC_KW_STATIC | MC_KW_DECL_SPEC},
    {"void", 4u, MC_KW_VOID | MC_KW_DECL_SPEC},
    {"const", 5u, MC_KW_CONST | MC_KW_DECL_SPEC},
    {"__const", 7u, MC_KW_CONST | MC_KW_DECL_SPEC},
    {"__const__", 9u, MC_KW_CONST | MC_KW_DECL_SPEC},
    {"inline", 6u, MC_KW_INLINE | MC_KW_DECL_SPEC},
    {"__inline", 8u, MC_KW_INLINE | MC_KW_DECL_SPEC},
    {"__inline__", 10u, MC_KW_INLINE | MC_KW_DECL_SPEC},
    {"struct", 6u, MC_KW_AGG | MC_KW_DECL_SPEC},
    {"union", 5u, MC_KW_AGG},
    {"enum", 4u, MC_KW_AGG},
    {"char", 4u, MC_KW_DECL_SPEC},
    {"short", 5u, MC_KW_DECL_SPEC},
    {"int", 3u, MC_KW_DECL_SPEC},
    {"__int64", 7u, MC_KW_DECL_SPEC},
    {"__int128", 8u, MC_KW_DECL_SPEC},
    {"long", 4u, MC_KW_DECL_SPEC},
    {"float", 5u, MC_KW_DECL_SPEC},
    {"double", 6u, MC_KW_DECL_SPEC},
    {"signed", 6u, MC_KW_DECL_SPEC},
    {"unsigned", 8u, MC_KW_DECL_SPEC},
    {"_Bool", 5u, MC_KW_DECL_SPEC},
    {"bool", 4u, MC_KW_DECL_SPEC},
    {"volatile", 8u, MC_KW_DECL_SPEC},
    {"restrict", 8u, MC_KW_DECL_SPEC},
    {"__restrict", 10u, MC_KW_DECL_SPEC},
    {"__restrict__", 12u, MC_KW_DECL_SPEC},
    {"register", 8u, MC_KW_DECL_SPEC},
    {"auto", 4u, MC_KW_DECL_SPEC},
    {"if", 2u, MC_KW_CTRL},
    {"else", 4u, MC_KW_CTRL},
    {"return", 6u, MC_KW_CTRL},
    {"goto", 4u, MC_KW_CTRL},
    {"while", 5u, MC_KW_CTRL},
    {"do", 2u, MC_KW_CTRL},
    {"for", 3u, MC_KW_CTRL},
    {"switch", 6u, MC_KW_CTRL},
    {"case", 4u, MC_KW_CTRL},
    {"default", 7u, MC_KW_CTRL},
    {"break", 5u, MC_KW_CTRL},
    {"continue", 8u, MC_KW_CTRL},
    {"sizeof", 6u, MC_KW_CTRL}};

/**
 * @brief Classifies a token into a bitmask of `MC_KW_*` flags.
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_flags Receives `MC_KW_*` bitmask (`0` if unmatched).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
multicall_tok_kw_flags(const cdd_token_t *tk, unsigned int *out_flags) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_flags = 0u;
  for (k = 0u; k < sizeof(k_mc_kw_table) / sizeof(k_mc_kw_table[0]); k++) {
    if (tk->length == k_mc_kw_table[k].len &&
        memcmp(tk->start, k_mc_kw_table[k].name, k_mc_kw_table[k].len) == 0) {
      *out_flags = k_mc_kw_table[k].flags;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/** @brief Standard C, POSIX, and BSD external runtime symbols never prefixed.
 */
static const char *const k_std_external_symbols[] = {
    /* C keywords (guarded because lexer classifies most C keywords as idents)
     */
    "auto", "break", "case", "char", "const", "__const", "__const__",
    "continue", "default", "do", "double", "else", "enum", "extern", "float",
    "for", "goto", "if", "inline", "__inline", "__inline__", "int", "long",
    "register", "restrict", "__restrict", "__restrict__", "return", "short",
    "signed", "sizeof", "static", "STATIC", "struct", "switch", "typedef",
    "union", "unsigned", "void", "volatile", "while", "_Bool", "bool",
    "__unused", "main", "errno", "stdin", "stdout", "stderr", "optarg",
    "optind", "opterr", "optopt", "optreset", "suboptarg", "environ",
    "_environ", "daylight", "timezone", "_timezone", "tzname", "_tzname",
    "signgam", "__progname", "program_invocation_name",
    "program_invocation_short_name", "sys_errlist", "sys_nerr", "sys_siglist",
    "h_errno", "in6addr_any", "in6addr_loopback",
    /* <stdio.h> */
    "printf", "fprintf", "sprintf", "snprintf", "asprintf", "dprintf",
    "vprintf", "vfprintf", "vsprintf", "vsnprintf", "vasprintf", "vdprintf",
    "scanf", "fscanf", "sscanf", "vscanf", "vfscanf", "vsscanf", "fopen",
    "fdopen", "freopen", "fclose", "fflush", "fpurge", "fread", "fwrite",
    "fgetc", "getc", "getchar", "fputc", "putc", "putchar", "fgets", "fgetln",
    "fputs", "puts", "ungetc", "fseek", "fseeko", "ftell", "ftello", "rewind",
    "fgetpos", "fsetpos", "clearerr", "feof", "ferror", "fileno", "perror",
    "remove", "rename", "renameat", "tmpfile", "tmpnam", "tempnam", "setbuf",
    "setvbuf", "setbuffer", "setlinebuf", "popen", "pclose", "getline",
    "getdelim", "ctermid", "flockfile", "ftrylockfile", "funlockfile",
    /* <stdlib.h> */
    "malloc", "calloc", "realloc", "reallocarray", "reallocf", "free", "cfree",
    "aligned_alloc", "posix_memalign", "valloc", "alloca", "abort", "exit",
    "_Exit", "_exit", "atexit", "at_quick_exit", "quick_exit", "system",
    "getenv", "setenv", "unsetenv", "putenv", "clearenv", "atoi", "atol",
    "atoll", "atof", "strtol", "strtoll", "strtoul", "strtoull", "strtoimax",
    "strtoumax", "strtof", "strtod", "strtold", "strtonum", "bsearch", "qsort",
    "heapsort", "mergesort", "radixsort", "sradixsort", "abs", "labs", "llabs",
    "imaxabs", "div", "ldiv", "lldiv", "imaxdiv", "rand", "srand", "random",
    "srandom", "arc4random", "arc4random_buf", "arc4random_uniform", "mblen",
    "mbtowc", "wctomb", "mbstowcs", "wcstombs", "mktemp", "mkstemp", "mkostemp",
    "mkstemps", "mkdtemp", "realpath", "getsubopt", "getprogname",
    "setprogname", "daemon", "devname",
    /* <string.h> / <strings.h> */
    "memcpy", "mempcpy", "memmove", "memset", "memcmp", "memchr", "memrchr",
    "memmem", "memccpy", "bcopy", "bzero", "bcmp", "explicit_bzero", "strcpy",
    "strncpy", "stpcpy", "stpncpy", "strlcpy", "strcat", "strncat", "strlcat",
    "strcmp", "strncmp", "strcasecmp", "strncasecmp", "strcoll", "strxfrm",
    "strchr", "strrchr", "strchrnul", "strcspn", "strspn", "strpbrk", "strstr",
    "strcasestr", "strnstr", "strtok", "strtok_r", "strsep", "strdup",
    "strndup", "strlen", "strnlen", "strerror", "strerror_r", "strsignal",
    "strverscmp", "ffs", "ffsl", "ffsll", "fls", "flsl", "flsll", "index",
    "rindex",
    /* <ctype.h> / <wchar.h> / <wctype.h> */
    "isalnum", "isalpha", "isascii", "isblank", "iscntrl", "isdigit", "isgraph",
    "islower", "isprint", "ispunct", "isspace", "isupper", "isxdigit",
    "tolower", "toupper", "toascii", "iswalnum", "iswalpha", "iswblank",
    "iswcntrl", "iswdigit", "iswgraph", "iswlower", "iswprint", "iswpunct",
    "iswspace", "iswupper", "iswxdigit", "iswctype", "wctype", "towlower",
    "towupper", "towctrans", "wctrans", "mbrtowc", "wcrtomb", "mbsinit",
    "mbsrtowcs", "wcsrtombs", "mbrlen", "btowc", "wctob", "wcslen", "wcsnlen",
    "wcscpy", "wcsncpy", "wcslcpy", "wcscat", "wcsncat", "wcslcat", "wcscmp",
    "wcsncmp", "wcscasecmp", "wcsncasecmp", "wcschr", "wcsrchr", "wcsstr",
    "wcspbrk", "wcsspn", "wcscspn", "wcstok", "wcsdup", "wmemcpy", "wmemmove",
    "wmemset", "wmemcmp", "wmemchr", "wcwidth", "wcswidth", "fgetwc", "fputwc",
    "fgetws", "fputws", "getwc", "getwchar", "putwc", "putwchar", "ungetwc",
    "swprintf", "vswprintf", "fwprintf", "wprintf",
    /* POSIX / BSD */
    "open", "openat", "creat", "close", "read", "pread", "readv", "write",
    "pwrite", "writev", "lseek", "dup", "dup2", "dup3", "pipe", "pipe2",
    "fcntl", "ioctl", "access", "faccessat", "eaccess", "stat", "fstat",
    "lstat", "fstatat", "chmod", "fchmod", "lchmod", "fchmodat", "chown",
    "fchown", "lchown", "fchownat", "umask", "mkdir", "mkdirat", "rmdir",
    "unlink", "unlinkat", "link", "linkat", "symlink", "symlinkat", "readlink",
    "readlinkat", "chdir", "fchdir", "getcwd", "getwd", "chroot", "truncate",
    "ftruncate", "fsync", "fdatasync", "sync", "isatty", "ttyname", "ttyname_r",
    "sleep", "usleep", "nanosleep", "alarm", "pause", "fork", "vfork", "execve",
    "execv", "execvp", "execvpe", "execl", "execlp", "execle", "wait",
    "waitpid", "wait3", "wait4", "kill", "killpg", "raise", "signal",
    "sigaction", "sigprocmask", "sigemptyset", "sigfillset", "sigaddset",
    "sigdelset", "sigsuspend", "sigpending", "setjmp", "longjmp", "_setjmp",
    "_longjmp", "sigsetjmp", "siglongjmp", "getpid", "getppid", "getpgid",
    "setpgid", "getpgrp", "setpgrp", "setsid", "getsid", "getuid", "geteuid",
    "getgid", "getegid", "setuid", "seteuid", "setgid", "setegid", "getgroups",
    "setgroups", "getlogin", "gethostname", "sethostname", "sysconf",
    "pathconf", "fpathconf", "confstr", "getpagesize", "getdtablesize",
    "getopt", "getopt_long", "getopt_long_only", "err", "verr", "errx", "verrx",
    "warn", "vwarn", "warnx", "vwarnx", "errc", "verrc", "warnc", "vwarnc",
    "opendir", "fdopendir", "readdir", "readdir_r", "closedir", "rewinddir",
    "seekdir", "telldir", "scandir", "alphasort", "dirfd", "fts_open",
    "fts_read", "fts_children", "fts_set", "fts_close", "glob", "globfree",
    "fnmatch", "regcomp", "regexec", "regerror", "regfree", "basename",
    "dirname", "time", "difftime", "mktime", "localtime", "localtime_r",
    "gmtime", "gmtime_r", "asctime", "ctime", "strftime", "strptime", "tzset",
    "clock", "clock_gettime", "gettimeofday", "settimeofday", "utime", "utimes",
    "lutimes", "futimes", "futimens", "utimensat", "select", "pselect", "poll",
    "setlocale", "localeconv", "nl_langinfo", "gettext", "dgettext",
    "dcgettext", "ngettext", "textdomain", "bindtextdomain", "catopen",
    "catgets", "catclose", "iconv_open", "iconv", "iconv_close", "getpwnam",
    "getpwuid", "getgrnam", "getgrgid", "setmode", "getmode", "bsd_setmode",
    "bsd_getmode", "strmode", "vis", "strvis", "strvisx", "unvis", "strunvis",
    "humanize_number", "expand_number", "sin", "cos", "tan", "asin", "acos",
    "atan", "atan2", "sinh", "cosh", "tanh", "exp", "log", "log10", "log2",
    "pow", "sqrt", "cbrt", "hypot", "ceil", "floor", "trunc", "round", "fabs",
    "fmod", "ldexp", "frexp", "modf", "isnan", "isinf", "isfinite"};

/**
 * @brief Lexical local variable / parameter shadow entry inside a function.
 */
struct mc_shadow_var_t {
  const char *name; /**< Local identifier slice shadowing a file-scope symbol */
  size_t len;       /**< Byte length of `name` */
  int brace_lvl;    /**< Function brace level (`0` = param, `>= 1` = local) */
};

/*
 * @brief Frees a heap-allocated symbol string vector created by
 * `cdd_multicall_collect_symbols`.
 */
NO_DISCARD cdd_c_error_t cdd_multicall_symbols_free(char **syms,
                                                    size_t num_syms) {
  size_t i;
  if (!syms) {
    return CDD_C_SUCCESS;
  }
  for (i = 0u; i < num_syms; i++) {
    C_CDD_FREE(syms[i]);
  }
  C_CDD_FREE(syms);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `sym[0..len)` is a standard C/POSIX/BSD symbol, `main`,
 * `rename_main`, or an already-prefixed identifier that must not be renamed.
 *
 * @param[in] sym Candidate identifier bytes.
 * @param[in] len Byte length of `sym`.
 * @param[in] config Active transformation configuration.
 * @param[out] out_excl Set to 1 if `sym` is excluded from prefixing.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_is_excluded_symbol(
    const char *sym, size_t len, const cdd_transform_config_t *config,
    int *out_excl) {
  static const char *const k_excl_prefixes[] = {"__cdd_", "__awm_",
                                                "__builtin_"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_excl = 0;
  for (k = 0u; k < sizeof(k_excl_prefixes) / sizeof(k_excl_prefixes[0]); k++) {
    size_t plen = strlen(k_excl_prefixes[k]);
    if (len >= plen && memcmp(sym, k_excl_prefixes[k], plen) == 0) {
      *out_excl = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (config) {
    if (config->rename_main && strlen(config->rename_main) == len &&
        memcmp(sym, config->rename_main, len) == 0) {
      *out_excl = 1;
      return CDD_C_SUCCESS;
    }
    if (config->multicall_prefix && config->multicall_prefix[0] != '\0') {
      size_t pfx_len = strlen(config->multicall_prefix);
      if (len >= pfx_len &&
          memcmp(sym, config->multicall_prefix, pfx_len) == 0) {
        *out_excl = 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  for (k = 0u;
       k < sizeof(k_std_external_symbols) / sizeof(k_std_external_symbols[0]);
       k++) {
    size_t slen = strlen(k_std_external_symbols[k]);
    if (slen == len && memcmp(sym, k_std_external_symbols[k], len) == 0) {
      *out_excl = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `sym[0..len)` to `*io_syms` if not excluded and not already
 * present.
 *
 * @param[in] sym Candidate symbol slice.
 * @param[in] len Byte length of `sym`.
 * @param[in] config Active transformation configuration.
 * @param[in,out] io_syms Dynamic string array.
 * @param[in,out] io_num_syms Current symbol count.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t multicall_add_symbol_unique(
    const char *sym, size_t len, const cdd_transform_config_t *config,
    char ***io_syms, size_t *io_num_syms) {
  int excl = 0;
  size_t i;
  char *dup_s;
  char **narr;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = multicall_is_excluded_symbol(sym, len, config, &excl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (excl)
    return CDD_C_SUCCESS;

  for (i = 0u; i < *io_num_syms; i++) {
    if (strlen((*io_syms)[i]) == len && memcmp((*io_syms)[i], sym, len) == 0) {
      return CDD_C_SUCCESS;
    }
  }

  dup_s = (char *)C_CDD_MALLOC(len + 1u);
  if (!dup_s)
    return CDD_C_ERROR_MEMORY;
  memcpy(dup_s, sym, len);
  dup_s[len] = '\0';

  narr = (char **)C_CDD_REALLOC(*io_syms, (*io_num_syms + 1u) * sizeof(char *));
  if (!narr) {
    C_CDD_FREE(dup_s);
    return CDD_C_ERROR_MEMORY;
  }
  narr[*io_num_syms] = dup_s;
  *io_syms = narr;
  *io_num_syms += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Skips `__attribute__((...))` / `__declspec(...)` when `kwf` has
 * `MC_KW_ATTR` and the following code token is `(`.
 *
 * @param[in] toks Base token array.
 * @param[in] k Index of attribute keyword token.
 * @param[in] limit Exclusive upper bound.
 * @param[in] kwf Pre-computed `MC_KW_*` flags for `toks[k]`.
 * @param[out] out_close Index of matching closing `)` when `*out_skipped == 1`.
 * @param[out] out_skipped Set to 1 if an attribute parenthesized argument list
 * was skipped, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_try_skip_attr(const cdd_token_t *toks,
                                                        size_t k, size_t limit,
                                                        unsigned int kwf,
                                                        size_t *out_close,
                                                        int *out_skipped) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_close = k;
  *out_skipped = 0;
  if (kwf & MC_KW_ATTR) {
    size_t nxt = 0u;
    rc = c_low_next_code_tok(toks, k + 1u, limit, &nxt);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[nxt].kind == CDD_TOKEN_LPAREN) {
      rc = c_low_find_matching_delim(toks, nxt, limit, out_close);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_skipped = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Enters an `extern "C"` or `extern "C" {` linkage header at file scope.
 *
 * @param[in] toks Base token array.
 * @param[in] s0 Index of leading token of file-scope item.
 * @param[in] total Total tokens in `toks`.
 * @param[out] out_next_cur Receives cursor after `extern "C"` / `{` when
 * `*out_skipped == 1`.
 * @param[out] out_skipped Set to 1 if `extern "..."` was consumed, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
multicall_try_skip_extern_c(const cdd_token_t *toks, size_t s0, size_t total,
                            size_t *out_next_cur, int *out_skipped) {
  unsigned int s0_kwf = 0u;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_next_cur = s0;
  *out_skipped = 0;
  rc = multicall_tok_kw_flags(&toks[s0], &s0_kwf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (s0_kwf & MC_KW_EXTERN) {
    size_t n1 = 0u;
    rc = c_low_next_code_tok(toks, s0 + 1u, total, &n1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (n1 < total && toks[n1].kind == CDD_TOKEN_STRING) {
      size_t n2 = 0u;
      rc = c_low_next_code_tok(toks, n1 + 1u, total, &n2);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_next_cur =
          (n2 < total && toks[n2].kind == CDD_TOKEN_LBRACE) ? n2 + 1u : n1 + 1u;
      *out_skipped = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans past a `{ ... }` block starting at `toks[lb_idx] == '{'`.
 *
 * @param[in] toks Base token array.
 * @param[in] lb_idx Index of opening `{` token.
 * @param[in] total Total tokens in `toks`.
 * @param[out] out_after Index immediately after matching `}`, or `total` if
 * unclosed.
 * @param[out] out_closed Set to 1 if matching `}` was found, 0 if unclosed.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_find_matching_rbrace(
    const cdd_token_t *toks, size_t lb_idx, size_t total, size_t *out_after,
    int *out_closed) {
  size_t m = lb_idx + 1u;
  int lbd = 1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (m < total && lbd > 0) {
    if (!MC_IS_SKIP_TOK(&toks[m])) {
      lbd += (toks[m].kind == CDD_TOKEN_LBRACE) -
             (toks[m].kind == CDD_TOKEN_RBRACE);
    }
    m++;
  }
  *out_after = m;
  *out_closed = (lbd == 0);
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts the declared identifier token and classifies whether a single
 * declarator slice `toks[ds..de)` declares a function (`*out_is_fn == 1`) or a
 * variable (`*out_is_fn == 0`).
 *
 * @param[in] toks Base token array.
 * @param[in] ds Inclusive start of declarator (after base type specifiers or
 * `,`).
 * @param[in] de Exclusive end of declarator (before `,`, `;`, `=`, or `{`).
 * @param[out] out_name_idx Receives index of declared identifier, or `de`.
 * @param[out] out_is_fn Set to 1 if function declarator, 0 if object/variable.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_extract_declarator_ident(
    const cdd_token_t *toks, size_t ds, size_t de, size_t *out_name_idx,
    int *out_is_fn) {
  size_t k;
  int pd = 0;
  int bd = 0;
  cdd_c_error_t rc;
  size_t outer_lp = de;
  size_t cand = de;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_name_idx = de;
  *out_is_fn = 0;

  for (k = ds; k < de; k++) {
    unsigned int kwf = 0u;
    size_t cl = k;
    int skipped = 0;
    if (MC_IS_SKIP_TOK(&toks[k]))
      continue;
    rc = multicall_tok_kw_flags(&toks[k], &kwf);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = multicall_try_skip_attr(toks, k, de, kwf, &cl, &skipped);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (skipped) {
      k = cl;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      if (((pd == 0) & (bd == 0) & (outer_lp == de)) != 0) {
        outer_lp = k;
      }
      pd++;
    } else if (toks[k].kind == CDD_TOKEN_RPAREN) {
      pd--;
    } else if (toks[k].kind == CDD_TOKEN_LBRACKET) {
      bd++;
    } else if (toks[k].kind == CDD_TOKEN_RBRACKET) {
      bd--;
    } else if (((pd == 0) & (bd == 0)) != 0 &&
               toks[k].kind == CDD_TOKEN_IDENTIFIER &&
               (kwf & (MC_KW_UNUSED | MC_KW_DECL_SPEC)) == 0u) {
      cand = k;
    }
  }

  /* Case 1: Direct identifier before `(` or `[` or end: `int foo(void)` or
     `int bar[4]` */
  if (cand < de) {
    *out_name_idx = cand;
    if (outer_lp < de) {
      *out_is_fn = 1;
    }
    return CDD_C_SUCCESS;
  }

  /* Case 2: Parenthesized declarator `int (*fp)(int)` or `int *(*fn(int))(int)`
   */
  if (outer_lp < de) {
    size_t outer_rp = 0u;
    size_t inner_name;
    int inner_is_fn = 0;
    rc = c_low_find_matching_delim(toks, outer_lp, de, &outer_rp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    inner_name = outer_rp;
    rc = multicall_extract_declarator_ident(toks, outer_lp + 1u, outer_rp,
                                            &inner_name, &inner_is_fn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (inner_name < outer_rp) {
      *out_name_idx = inner_name;
      if (inner_is_fn) {
        *out_is_fn = 1;
      } else {
        int has_ptr_star = 0;
        size_t m;
        for (m = outer_lp + 1u; m < inner_name; m++) {
          if (toks[m].kind == CDD_TOKEN_STAR) {
            has_ptr_star = 1;
            break;
          }
        }
        if (!has_ptr_star) {
          size_t after_rp = 0u;
          rc = c_low_next_code_tok(toks, outer_rp + 1u, de, &after_rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (after_rp < de && toks[after_rp].kind == CDD_TOKEN_LPAREN) {
            *out_is_fn = 1;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal worker collecting external (and optionally file-scope
 * `static`) symbols from `tree`.
 *
 * @param[in] tree Parsed CST tree.
 * @param[in] config Active transformation configuration.
 * @param[in] is_header 1 if `tree` is an applet-local `.h` header.
 * @param[in] include_statics 1 to also collect file-scope `static` symbols.
 * @param[in,out] io_syms Deduplicated heap symbol array.
 * @param[in,out] io_num_syms Count of entries in `*io_syms`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t multicall_collect_symbols_ex(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int is_header, int include_statics, char ***io_syms, size_t *io_num_syms) {
  const cdd_token_t *toks;
  size_t total;
  size_t cur = 0u;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!tree || !tree->base_tokens || !io_syms || !io_num_syms) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  while (cur < total) {
    size_t s0 = 0u;
    size_t scan;
    int pd = 0;
    int bd = 0;
    int has_static = 0;
    int has_extern = 0;
    int has_typedef = 0;
    size_t agg_end = 0u;
    size_t after_first_rp = total;
    int saw_assign = 0;

    rc = c_low_next_code_tok(toks, cur, total, &s0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (s0 >= total)
      break;

    if (toks[s0].kind == CDD_TOKEN_SEMICOLON ||
        toks[s0].kind == CDD_TOKEN_RBRACE) {
      cur = s0 + 1u;
      continue;
    }

    /* Enter `extern "C" { ... }` linkage block as file scope */
    {
      int skipped_ext = 0;
      rc = multicall_try_skip_extern_c(toks, s0, total, &cur, &skipped_ext);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (skipped_ext)
        continue;
    }

    /* Scan forward to end of file-scope declaration `;` or function body `{` */
    scan = s0;
    while (scan < total) {
      unsigned int skwf = 0u;
      if (MC_IS_SKIP_TOK(&toks[scan])) {
        scan++;
        continue;
      }
      rc = multicall_tok_kw_flags(&toks[scan], &skwf);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (((pd == 0) & (bd == 0) & (!saw_assign)) != 0) {
        if (skwf & MC_KW_STATIC) {
          has_static = 1;
        } else if (skwf & MC_KW_EXTERN) {
          has_extern = 1;
        } else if (skwf & MC_KW_TYPEDEF) {
          has_typedef = 1;
        } else if (toks[scan].kind == CDD_TOKEN_ASSIGN) {
          saw_assign = 1;
        }
      }

      if (toks[scan].kind == CDD_TOKEN_LPAREN) {
        pd++;
      } else if (toks[scan].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (((pd == 0) & (!saw_assign) & (after_first_rp == total)) != 0) {
          after_first_rp = scan + 1u;
        }
      } else if (toks[scan].kind == CDD_TOKEN_LBRACKET) {
        bd++;
      } else if (toks[scan].kind == CDD_TOKEN_RBRACKET) {
        bd--;
      } else if (((pd == 0) & (bd == 0) &
                  (toks[scan].kind == CDD_TOKEN_LBRACE)) != 0) {
        int is_agg = 0;
        if (!saw_assign) {
          rc = c_low_lbrace_is_agg(toks, scan, 1, NULL, &is_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (saw_assign || is_agg) {
          int closed_m = 0;
          rc = multicall_find_matching_rbrace(toks, scan, total, &scan,
                                              &closed_m);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_agg) {
            agg_end = scan;
          }
          continue;
        }
        break;
      } else if (((pd == 0) & (bd == 0) &
                  (toks[scan].kind == CDD_TOKEN_SEMICOLON)) != 0) {
        if (!saw_assign && !has_typedef && after_first_rp <= scan) {
          size_t after_rp = after_first_rp;
          while (after_rp < scan) {
            size_t nxt_c = 0u;
            unsigned int akwf = 0u;
            size_t rp_a = 0u;
            int sk_a = 0;
            rc = c_low_next_code_tok(toks, after_rp, scan + 1u, &nxt_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            after_rp = nxt_c;
            if (after_rp >= scan)
              break;
            if (((toks[after_rp].kind == CDD_TOKEN_LPAREN) |
                 (toks[after_rp].kind == CDD_TOKEN_LBRACKET)) != 0) {
              size_t rp_p = 0u;
              rc = c_low_find_matching_delim(toks, after_rp, scan, &rp_p);
              if (rc != CDD_C_SUCCESS)
                return rc;
              after_rp = rp_p + 1u;
              continue;
            }
            rc = multicall_tok_kw_flags(&toks[after_rp], &akwf);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = multicall_try_skip_attr(toks, after_rp, scan, akwf, &rp_a,
                                         &sk_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sk_a) {
              after_rp = rp_a + 1u;
              continue;
            }
            break;
          }
          if (after_rp < scan) {
            scan++;
            continue;
          }
        }
        break;
      }
      scan++;
    }

    if (scan >= total)
      break;

    if (toks[scan].kind == CDD_TOKEN_LBRACE) {
      size_t hdr_end = scan;
      int closed_b = 0;
      size_t k;
      int lpd = 0;

      for (k = after_first_rp; k < scan; k++) {
        if (MC_IS_SKIP_TOK(&toks[k]))
          continue;
        if (toks[k].kind == CDD_TOKEN_LPAREN)
          lpd++;
        else if (toks[k].kind == CDD_TOKEN_RPAREN)
          lpd--;
        else if (lpd == 0 && toks[k].kind == CDD_TOKEN_SEMICOLON) {
          hdr_end = after_first_rp;
          break;
        }
      }

      if (!has_static || include_statics) {
        size_t fn_idx = hdr_end;
        int is_fn = 0;
        rc = multicall_extract_declarator_ident(
            toks, agg_end > s0 ? agg_end : s0, hdr_end, &fn_idx, &is_fn);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fn_idx < hdr_end) {
          rc = multicall_add_symbol_unique((const char *)toks[fn_idx].start,
                                           toks[fn_idx].length, config, io_syms,
                                           io_num_syms);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }

      rc = multicall_find_matching_rbrace(toks, scan, total, &cur, &closed_b);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    /* File-scope declaration ending at `;` (`toks[scan] == ';'`). */
    if (!has_typedef) {
      size_t decl_s = (agg_end > s0) ? agg_end : s0;
      size_t item_s = decl_s;

      if (agg_end == 0u) {
        size_t k = s0;
        size_t last_spec_end = s0;
        while (k < scan) {
          unsigned int kkw = 0u;
          size_t cl = k;
          int sk_a = 0;
          if (MC_IS_SKIP_TOK(&toks[k])) {
            k++;
            continue;
          }
          rc = multicall_tok_kw_flags(&toks[k], &kkw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = multicall_try_skip_attr(toks, k, scan, kkw, &cl, &sk_a);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (sk_a) {
            k = cl + 1u;
            last_spec_end = k;
            continue;
          }
          if (toks[k].kind == CDD_TOKEN_STAR ||
              toks[k].kind == CDD_TOKEN_LPAREN) {
            break;
          }
          if (kkw & MC_KW_AGG) {
            size_t tag = 0u;
            rc = c_low_next_code_tok(toks, k + 1u, scan, &tag);
            if (rc != CDD_C_SUCCESS)
              return rc;
            k = (tag < scan) ? tag + 1u : scan;
            last_spec_end = k;
            continue;
          }
          if (kkw & MC_KW_DECL_SPEC) {
            k++;
            last_spec_end = k;
            continue;
          }
          {
            size_t nxt = 0u;
            rc = c_low_next_code_tok(toks, k + 1u, scan, &nxt);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (nxt < scan) {
              unsigned int nkw = 0u;
              rc = multicall_tok_kw_flags(&toks[nxt], &nkw);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (((toks[nxt].kind == CDD_TOKEN_IDENTIFIER) |
                   (toks[nxt].kind == CDD_TOKEN_STAR) |
                   ((nkw & MC_KW_DECL_SPEC) != 0u)) != 0) {
                k++;
                last_spec_end = k;
                continue;
              }
            }
          }
          break;
        }
        item_s = last_spec_end;
      }

      while (item_s < scan) {
        size_t item_e = item_s;
        size_t decl_only_e = scan;
        int ipd = 0;
        int ibd = 0;
        int ilbd = 0;

        while (item_e < scan) {
          if (MC_IS_SKIP_TOK(&toks[item_e])) {
            item_e++;
            continue;
          }
          if (toks[item_e].kind == CDD_TOKEN_LPAREN)
            ipd++;
          else if (toks[item_e].kind == CDD_TOKEN_RPAREN)
            ipd--;
          else if (toks[item_e].kind == CDD_TOKEN_LBRACKET)
            ibd++;
          else if (toks[item_e].kind == CDD_TOKEN_RBRACKET)
            ibd--;
          else if (toks[item_e].kind == CDD_TOKEN_LBRACE)
            ilbd++;
          else if (toks[item_e].kind == CDD_TOKEN_RBRACE)
            ilbd--;
          else if (ipd == 0 && ibd == 0 && ilbd == 0) {
            if (toks[item_e].kind == CDD_TOKEN_ASSIGN && decl_only_e == scan) {
              decl_only_e = item_e;
            } else if (toks[item_e].kind == CDD_TOKEN_COMMA) {
              break;
            }
          }
          item_e++;
        }
        if (decl_only_e > item_e) {
          decl_only_e = item_e;
        }

        if (decl_only_e > item_s) {
          size_t id_idx = decl_only_e;
          int is_fn = 0;
          rc = multicall_extract_declarator_ident(toks, item_s, decl_only_e,
                                                  &id_idx, &is_fn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (id_idx < decl_only_e) {
            int want = 0;
            if (is_fn) {
              if (is_header && !has_static)
                want = 1;
            } else {
              if (!has_static && !has_extern)
                want = 1;
              else if (has_extern && is_header)
                want = 1;
              else if (has_static && include_statics)
                want = 1;
            }
            if (want) {
              rc = multicall_add_symbol_unique((const char *)toks[id_idx].start,
                                               toks[id_idx].length, config,
                                               io_syms, io_num_syms);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }

        item_s = item_e + 1u;
      }
    }

    cur = scan + 1u;
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Collects external-linkage applet symbols (and applet-local header
 * `extern` declarations) from `tree` into a deduplicated string vector.
 */
NO_DISCARD cdd_c_error_t cdd_multicall_collect_symbols(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int is_header, char ***io_syms, size_t *io_num_syms) {
  return multicall_collect_symbols_ex(tree, config, is_header, 0, io_syms,
                                      io_num_syms);
}

/**
 * @brief Checks if `id[0..len)` appears in `syms[0..num_syms)`.
 *
 * @param[in] id Candidate identifier bytes.
 * @param[in] len Byte length of `id`.
 * @param[in] syms Symbol string table.
 * @param[in] num_syms Number of entries in `syms`.
 * @param[out] out_found Set to 1 if `id` is in `syms`, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_in_sym_table(const char *id,
                                                       size_t len,
                                                       const char *const *syms,
                                                       size_t num_syms,
                                                       int *out_found) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  for (i = 0u; i < num_syms; i++) {
    if (strlen(syms[i]) == len && memcmp(syms[i], id, len) == 0) {
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites applet symbols inside a `#define` replacement body while
 * skipping the macro name, macro formal parameter names, `#param`, `##`,
 * `.ident` / `->ident`, comments, and string/character literals.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok `#define` preprocessor token.
 * @param[in] prefix Symbol prefix string.
 * @param[in] syms Symbol string table.
 * @param[in] num_syms Number of entries in `syms`.
 * @param[out] io_mutated Set to 1 if `tok` was modified.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_rewrite_define_tok(
    cdd_cst_tree_t *tree, cdd_token_t *tok, const char *prefix,
    const char *const *syms, size_t num_syms, int *io_mutated) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 1u;
  size_t param_s = 0u;
  size_t param_e = 0u;
  struct c_low_strbuf_t sb;
  int changed = 0;
  int prev_nonspace_dot_or_hash = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_skip_hspace(s, p, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  p += 6u;
  rc = c_low_skip_hspace(s, p, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (p < len && C_LOW_IS_ID_CHAR(s[p]))
    p++;

  if (p < len && s[p] == '(') {
    p++;
    param_s = p;
    while (p < len && s[p] != ')') {
      p++;
    }
    param_e = p;
    if (p < len)
      p++;
  }

  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_len(&sb, s, p);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }

  while (p < len) {
    if (MC_IS_DEF_WS(s[p])) {
      rc = c_low_sb_append_len(&sb, s + p, 1u);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p++;
    } else if (s[p] == '"' || s[p] == '\'') {
      size_t qend = p;
      prev_nonspace_dot_or_hash = 0;
      rc = c_low_scan_quoted(s, p, len, &qend);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = c_low_sb_append_len(&sb, s + p, qend - p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p = qend;
    } else if (p + 1u < len && s[p] == '/' && s[p + 1u] == '*') {
      size_t cs = p;
      p += 2u;
      while (p + 1u < len && !(s[p] == '*' && s[p + 1u] == '/'))
        p++;
      p = (p + 1u < len) ? (p + 2u) : len;
      rc = c_low_sb_append_len(&sb, s + cs, p - cs);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else if (p + 1u < len && s[p] == '/' && s[p + 1u] == '/') {
      size_t cs = p;
      while (p < len && s[p] != '\n')
        p++;
      rc = c_low_sb_append_len(&sb, s + cs, p - cs);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else if (p + 1u < len && memcmp(s + p, "->", 2u) == 0) {
      prev_nonspace_dot_or_hash = 1;
      rc = c_low_sb_append_len(&sb, s + p, 2u);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p += 2u;
    } else if (s[p] == '.' || s[p] == '#') {
      prev_nonspace_dot_or_hash = 1;
      rc = c_low_sb_append_len(&sb, s + p, 1u);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p++;
    } else if (C_LOW_IS_ID_START(s[p])) {
      size_t id_s = p;
      size_t id_len;
      int is_param = 0;
      int next_is_paste = 0;
      int in_tbl = 0;
      size_t ps = param_s;
      size_t q;

      while (p < len && C_LOW_IS_ID_CHAR(s[p]))
        p++;
      id_len = p - id_s;

      while (ps < param_e) {
        if (C_LOW_IS_ID_START(s[ps])) {
          size_t pe = ps;
          while (pe < param_e && C_LOW_IS_ID_CHAR(s[pe]))
            pe++;
          if (pe - ps == id_len && memcmp(s + ps, s + id_s, id_len) == 0) {
            is_param = 1;
            break;
          }
          ps = pe;
        } else {
          ps++;
        }
      }

      rc = c_low_skip_hspace(s, p, len, &q);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (q + 1u < len && memcmp(s + q, "##", 2u) == 0) {
        next_is_paste = 1;
      }

      if (!(is_param | prev_nonspace_dot_or_hash | next_is_paste)) {
        rc = multicall_in_sym_table(s + id_s, id_len, syms, num_syms, &in_tbl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      prev_nonspace_dot_or_hash = 0;

      if (in_tbl) {
        changed = 1;
        rc = c_low_sb_append(&sb, prefix);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      rc = c_low_sb_append_len(&sb, s + id_s, id_len);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else {
      prev_nonspace_dot_or_hash = 0;
      rc = c_low_sb_append_len(&sb, s + p, 1u);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      p++;
    }
  }

  if (changed) {
    const char *pooled = NULL;
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    tok->start = (const uint8_t *)pooled;
    tok->length = strlen(pooled);
    *io_mutated = 1;
    return rc;
  }
  return c_low_sb_free(&sb);
}

/**
 * @brief Collects formal parameter identifiers from a function header parameter
 * list `toks[lp_idx + 1 .. rp_idx)` into `shadows`.
 *
 * @param[in] toks Base token array.
 * @param[in] lp_idx Opening `(` index of function parameter list.
 * @param[in] rp_idx Closing `)` index of function parameter list.
 * @param[out] shadows Local shadow stack array (capacity 64).
 * @param[in,out] io_nshadows Active count in `shadows`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_record_fn_param_shadows(
    const cdd_token_t *toks, size_t lp_idx, size_t rp_idx,
    struct mc_shadow_var_t *shadows, size_t *io_nshadows) {
  size_t item_s = lp_idx + 1u;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (item_s < rp_idx) {
    size_t item_e = item_s;
    rc = c_low_scan_init_item_end(toks, item_s, rp_idx, 0, &item_e);
    if (rc != CDD_C_SUCCESS)
      return rc;

    {
      size_t k;
      size_t last_id = item_e;
      size_t id_cnt = 0u;
      int bd = 0;
      for (k = item_s; k < item_e; k++) {
        unsigned int pkw = 0u;
        size_t cl = k;
        int sk_a = 0;
        if (MC_IS_SKIP_TOK(&toks[k]))
          continue;
        rc = multicall_tok_kw_flags(&toks[k], &pkw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = multicall_try_skip_attr(toks, k, item_e, pkw, &cl, &sk_a);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (sk_a) {
          k = cl;
          continue;
        }
        if (toks[k].kind == CDD_TOKEN_LPAREN) {
          size_t in_rp = 0u;
          size_t m;
          rc = c_low_find_matching_delim(toks, k, item_e, &in_rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          for (m = k + 1u; m < in_rp; m++) {
            if (toks[m].kind == CDD_TOKEN_IDENTIFIER) {
              last_id = m;
              id_cnt++;
            }
          }
          break;
        } else if (toks[k].kind == CDD_TOKEN_LBRACKET) {
          bd++;
        } else if (toks[k].kind == CDD_TOKEN_RBRACKET) {
          bd--;
        } else if (bd == 0 && (toks[k].kind == CDD_TOKEN_IDENTIFIER ||
                               (pkw & MC_KW_DECL_SPEC) != 0u)) {
          if ((pkw & MC_KW_UNUSED) == 0u) {
            id_cnt++;
            if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
                (pkw & MC_KW_DECL_SPEC) == 0u) {
              last_id = k;
            }
          }
        }
      }
      if (last_id < item_e && id_cnt >= 2u) {
        shadows[*io_nshadows].name = (const char *)toks[last_id].start;
        shadows[*io_nshadows].len = toks[last_id].length;
        shadows[*io_nshadows].brace_lvl = 0;
        *io_nshadows += 1u;
      }
    }
    item_s = item_e + 1u;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites identifier references matching `syms[0..num_syms)` to
 * `<prefix><ident>` across `tree->base_tokens` using CST-aware lexical scoping.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] prefix Multicall symbol prefix.
 * @param[in] syms Symbol string table.
 * @param[in] num_syms Number of entries in `syms`.
 * @param[out] out_mutated Set to 1 if any token was rewritten.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_rewrite_identifiers(
    cdd_cst_tree_t *tree, const char *prefix, const char *const *syms,
    size_t num_syms, int *out_mutated) {
  cdd_token_t *toks;
  size_t total;
  size_t i;
  int brace_depth = 0;
  int top_paren_depth = 0;
  int top_param_base_depth = 0;
  int top_bracket_depth = 0;
  int top_in_assign = 0;
  int *agg_stack;
  int fn_body_depth = -1;
  int ternary_q_depth = 0;
  struct mc_shadow_var_t *shadows;
  size_t nshadows = 0u;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;
  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  agg_stack = (int *)C_CDD_CALLOC(total + 1u, sizeof(int));
  if (!agg_stack) {
    return CDD_C_ERROR_MEMORY;
  }
  shadows = (struct mc_shadow_var_t *)C_CDD_CALLOC(
      total + 1u, sizeof(struct mc_shadow_var_t));
  if (!shadows) {
    C_CDD_FREE(agg_stack);
    return CDD_C_ERROR_MEMORY;
  }

  for (i = 0u; i < total; i++) {
    cdd_token_t *tk = &toks[i];
    if (tk->length == 0u)
      continue;

    if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE)
      continue;

    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = multicall_rewrite_define_tok(tree, tk, prefix, syms, num_syms,
                                        out_mutated);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      continue;
    }

    if (tk->start[0] == '#')
      continue;

    if (tk->length == 1u && tk->start[0] == '?') {
      ternary_q_depth++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_COLON && ternary_q_depth > 0) {
      ternary_q_depth--;
      continue;
    }
    if (tk->kind == CDD_TOKEN_SEMICOLON) {
      ternary_q_depth = 0;
      if (brace_depth == 0) {
        top_in_assign = 0;
        top_paren_depth = 0;
        top_param_base_depth = 0;
        top_bracket_depth = 0;
      }
      continue;
    }

    if (brace_depth == 0) {
      if (tk->kind == CDD_TOKEN_ASSIGN && top_paren_depth == 0) {
        top_in_assign = 1;
        continue;
      }
      if (tk->kind == CDD_TOKEN_LBRACKET) {
        top_bracket_depth++;
        continue;
      }
      if (tk->kind == CDD_TOKEN_RBRACKET) {
        top_bracket_depth--;
        continue;
      }
      if (tk->kind == CDD_TOKEN_LPAREN) {
        if (!top_in_assign && top_param_base_depth == 0) {
          size_t pv_lp = 0u;
          rc = c_low_prev_nz(toks, i, &pv_lp);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(shadows);
            C_CDD_FREE(agg_stack);
            return rc;
          }
          if (pv_lp > 0u) {
            const cdd_token_t *ptk = &toks[pv_lp - 1u];
            if (ptk->kind == CDD_TOKEN_RPAREN) {
              top_param_base_depth = top_paren_depth + 1;
            } else if (ptk->kind == CDD_TOKEN_IDENTIFIER) {
              unsigned int ptk_kw = 0u;
              rc = multicall_tok_kw_flags(ptk, &ptk_kw);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(shadows);
                C_CDD_FREE(agg_stack);
                return rc;
              }
              if ((ptk_kw & (MC_KW_DECL_SPEC | MC_KW_ATTR | MC_KW_CTRL |
                             MC_KW_AGG | MC_KW_TYPEDEF)) == 0u) {
                size_t in_c = 0u;
                size_t rp_c = 0u;
                size_t af_c = total;
                rc = c_low_next_code_tok(toks, i + 1u, total, &in_c);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(shadows);
                  C_CDD_FREE(agg_stack);
                  return rc;
                }
                rc = c_low_find_matching_delim(toks, i, total, &rp_c);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(shadows);
                  C_CDD_FREE(agg_stack);
                  return rc;
                }
                if (rp_c < total) {
                  rc = c_low_next_code_tok(toks, rp_c + 1u, total, &af_c);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(shadows);
                    C_CDD_FREE(agg_stack);
                    return rc;
                  }
                }
                if (toks[in_c].kind != CDD_TOKEN_STAR &&
                    !(af_c < total && toks[af_c].kind == CDD_TOKEN_LPAREN)) {
                  top_param_base_depth = top_paren_depth + 1;
                }
              }
            }
          }
        }
        top_paren_depth++;
        continue;
      }
      if (tk->kind == CDD_TOKEN_RPAREN) {
        if (top_paren_depth == top_param_base_depth) {
          top_param_base_depth = 0;
        }
        top_paren_depth--;
        continue;
      }
    }

    if (tk->kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      int is_enum = 0;
      size_t pv_lb = 0u;
      int parent_agg;
      if (brace_depth == 0) {
        top_in_assign = 0;
        top_paren_depth = 0;
        top_param_base_depth = 0;
        top_bracket_depth = 0;
      }
      rc = c_low_prev_nz(toks, i, &pv_lb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (brace_depth == 0 && pv_lb > 0u &&
          toks[pv_lb - 1u].kind == CDD_TOKEN_STRING) {
        continue;
      }
      rc = c_low_lbrace_is_agg(toks, i, 1, &is_enum, &is_agg);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      parent_agg = (brace_depth > 0) ? agg_stack[brace_depth - 1] : 0;
      agg_stack[brace_depth] =
          (((is_agg != 0) & (is_enum == 0)) | (parent_agg != 0));

      if (brace_depth == 0 && !is_agg) {
        if (pv_lb > 0u && toks[pv_lb - 1u].kind != CDD_TOKEN_ASSIGN) {
          fn_body_depth = 1;
          nshadows = 0u;
          if (toks[pv_lb - 1u].kind == CDD_TOKEN_RPAREN) {
            size_t rp_idx = pv_lb - 1u;
            size_t k = rp_idx;
            int pd = 1;
            while (pd > 0) {
              k--;
              if (!MC_IS_SKIP_TOK(&toks[k])) {
                if (toks[k].kind == CDD_TOKEN_RPAREN)
                  pd++;
                else if (toks[k].kind == CDD_TOKEN_LPAREN)
                  pd--;
              }
            }
            rc = multicall_record_fn_param_shadows(toks, k, rp_idx, shadows,
                                                   &nshadows);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(shadows);
              C_CDD_FREE(agg_stack);
              return rc;
            }
          }
        }
      }
      brace_depth++;
      continue;
    }

    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (brace_depth > 0) {
        while (nshadows > 0u &&
               shadows[nshadows - 1u].brace_lvl >= brace_depth) {
          nshadows--;
        }
        brace_depth--;
        if (brace_depth == 0 && fn_body_depth > 0) {
          fn_body_depth = -1;
          nshadows = 0u;
        }
      }
      continue;
    }

    if (tk->kind == CDD_TOKEN_IDENTIFIER) {
      int in_struct_body = (brace_depth > 0 && agg_stack[brace_depth - 1]);
      size_t pv = 0u;
      size_t nx = 0u;
      int in_tbl = 0;

      if (((brace_depth == 0) & (top_param_base_depth > 0) &
           (top_bracket_depth == 0)) != 0) {
        rc = c_low_next_code_tok(toks, i + 1u, total, &nx);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return rc;
        }
        if (nx < total) {
          unsigned int nx_kw = 0u;
          rc = multicall_tok_kw_flags(&toks[nx], &nx_kw);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(shadows);
            C_CDD_FREE(agg_stack);
            return rc;
          }
          if (toks[nx].kind == CDD_TOKEN_COMMA ||
              toks[nx].kind == CDD_TOKEN_RPAREN ||
              toks[nx].kind == CDD_TOKEN_LBRACKET ||
              (nx_kw & (MC_KW_ATTR | MC_KW_UNUSED)) != 0u) {
            continue;
          }
        }
      }

      if (in_struct_body) {
        rc = c_low_next_code_tok(toks, i + 1u, total, &nx);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return rc;
        }
        if (nx < total && ((toks[nx].kind == CDD_TOKEN_SEMICOLON) |
                           (toks[nx].kind == CDD_TOKEN_COMMA) |
                           (toks[nx].kind == CDD_TOKEN_COLON) |
                           (toks[nx].kind == CDD_TOKEN_LBRACKET))) {
          continue;
        }
      }

      rc = c_low_prev_nz(toks, i, &pv);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (pv > 0u) {
        enum cdd_token_kind_t pk = toks[pv - 1u].kind;
        unsigned int pv_kw = 0u;
        rc = multicall_tok_kw_flags(&toks[pv - 1u], &pv_kw);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return rc;
        }
        if (((pk == CDD_TOKEN_DOT) | (pk == CDD_TOKEN_ARROW) |
             (pk == CDD_TOKEN_KEYWORD_GOTO) | ((pv_kw & MC_KW_AGG) != 0u)) !=
            0) {
          continue;
        }
      }

      /* Skip statement jump labels `label:` */
      rc = c_low_next_code_tok(toks, i + 1u, total, &nx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (nx < total &&
          ((toks[nx].kind == CDD_TOKEN_COLON) & (ternary_q_depth == 0) &
           (pv > 0u)) != 0 &&
          MC_IS_STMT_BOUNDARY(toks[pv - 1u].kind)) {
        continue;
      }

      if (fn_body_depth > 0) {
        int is_local_decl = 0;
        if (nx < total && ((toks[nx].kind == CDD_TOKEN_ASSIGN) |
                           (toks[nx].kind == CDD_TOKEN_SEMICOLON) |
                           (toks[nx].kind == CDD_TOKEN_COMMA) |
                           (toks[nx].kind == CDD_TOKEN_LBRACKET))) {
          size_t st_s = pv;
          int saw_extern = 0;
          int saw_type_kw = 0;
          int saw_stmt_op = 0;
          while (!MC_IS_STMT_BOUNDARY(toks[st_s - 1u].kind)) {
            const cdd_token_t *stk = &toks[st_s - 1u];
            enum cdd_token_kind_t sk = stk->kind;
            unsigned int skw = 0u;
            if (MC_IS_SKIP_TOK(stk)) {
              st_s--;
              continue;
            }
            rc = multicall_tok_kw_flags(stk, &skw);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(shadows);
              C_CDD_FREE(agg_stack);
              return rc;
            }
            if (skw & MC_KW_EXTERN) {
              saw_extern = 1;
            } else if ((skw & (MC_KW_CTRL | MC_KW_QUESTION)) != 0u ||
                       sk == CDD_TOKEN_ASSIGN || sk == CDD_TOKEN_LPAREN) {
              saw_stmt_op = 1;
            } else if ((skw & (MC_KW_DECL_SPEC | MC_KW_AGG)) != 0u ||
                       sk == CDD_TOKEN_IDENTIFIER) {
              saw_type_kw = 1;
            }
            st_s--;
          }
          if (saw_type_kw && !saw_extern && !saw_stmt_op) {
            is_local_decl = 1;
          }
        }
        if (is_local_decl) {
          shadows[nshadows].name = (const char *)tk->start;
          shadows[nshadows].len = tk->length;
          shadows[nshadows].brace_lvl = brace_depth;
          nshadows++;
          continue;
        }
        {
          size_t si;
          int shadowed = 0;
          for (si = 0u; si < nshadows; si++) {
            if (shadows[si].len == tk->length &&
                memcmp(shadows[si].name, tk->start, tk->length) == 0) {
              shadowed = 1;
              break;
            }
          }
          if (shadowed)
            continue;
        }
      }

      rc = multicall_in_sym_table((const char *)tk->start, tk->length, syms,
                                  num_syms, &in_tbl);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (in_tbl) {
        struct c_low_strbuf_t psb;
        const char *pooled = NULL;
        memset(&psb, 0, sizeof(psb));
        rc = c_low_sb_append(&psb, prefix);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
        rc = c_low_sb_append_len(&psb, (const char *)tk->start, tk->length);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
        rc = cdd_pool_string_safe(tree, psb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
        rc = c_low_sb_free(&psb);
        tk->start = (const uint8_t *)pooled;
        tk->length = strlen(pooled);
        *out_mutated = 1;
      }
    }
  }
  C_CDD_FREE(shadows);
  C_CDD_FREE(agg_stack);
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts parameter name and pointee-`const` flag from a single formal
 * parameter token slice `toks[ps..pe)`.
 *
 * @param[in] toks Base token array.
 * @param[in] ps Inclusive start index of parameter.
 * @param[in] pe Exclusive end index of parameter.
 * @param[out] name_buf Output parameter identifier (`""` if unnamed/`void`).
 * @param[in] name_cap Capacity of `name_buf`.
 * @param[out] out_is_void Set to 1 if parameter is sole `void`.
 * @param[out] out_has_pointee_const Set to 1 if `const` precedes `*`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_inspect_param_slice(
    const cdd_token_t *toks, size_t ps, size_t pe, char *name_buf,
    size_t name_cap, int *out_is_void, int *out_has_pointee_const) {
  size_t k;
  size_t non_attr_count = 0u;
  int saw_void = 0;
  int saw_const_before_star = 0;
  int saw_const = 0;
  size_t last_id = pe;
  int pd = 0;
  int bd = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  name_buf[0] = '\0';
  *out_is_void = 0;
  *out_has_pointee_const = 0;

  for (k = ps; k < pe; k++) {
    unsigned int pkw = 0u;
    size_t cl_a = k;
    int sk_a = 0;
    if (MC_IS_SKIP_TOK(&toks[k]))
      continue;
    rc = multicall_tok_kw_flags(&toks[k], &pkw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = multicall_try_skip_attr(toks, k, pe, pkw, &cl_a, &sk_a);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sk_a) {
      k = cl_a;
      continue;
    }
    if (pkw & MC_KW_UNUSED) {
      continue;
    }
    non_attr_count++;
    if (pkw & MC_KW_VOID)
      saw_void = 1;
    if (pkw & MC_KW_CONST)
      saw_const = 1;
    if (toks[k].kind == CDD_TOKEN_STAR && saw_const)
      saw_const_before_star = 1;

    if (toks[k].kind == CDD_TOKEN_LPAREN)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN)
      pd--;
    else if (toks[k].kind == CDD_TOKEN_LBRACKET)
      bd++;
    else if (toks[k].kind == CDD_TOKEN_RBRACKET)
      bd--;
    else if (pd == 0 && bd == 0 && toks[k].kind == CDD_TOKEN_IDENTIFIER &&
             (pkw & MC_KW_DECL_SPEC) == 0u)
      last_id = k;
  }

  if (saw_void && non_attr_count == 1u) {
    *out_is_void = 1;
    return CDD_C_SUCCESS;
  }
  *out_has_pointee_const = saw_const_before_star;
  if (last_id < pe) {
    size_t n = toks[last_id].length;
    if (n >= name_cap)
      n = name_cap - 1u;
    memcpy(name_buf, toks[last_id].start, n);
    name_buf[n] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wipes `toks[s..e_excl)` text and internal trivia in-place (preserving
 * `toks[s].leading_trivia`).
 *
 * @param[in,out] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t multicall_wipe_tok_range_free(cdd_token_t *toks, size_t s,
                                                   size_t e_excl) {
  size_t k;
  for (k = s; k < e_excl; k++) {
    if (k > s) {
      cdd_trivia_t *t = toks[k].leading_trivia;
      while (t) {
        cdd_trivia_t *n = t->next;
        C_CDD_FREE(t);
        t = n;
      }
      toks[k].leading_trivia = NULL;
    }
    {
      cdd_trivia_t *t = toks[k].trailing_trivia;
      while (t) {
        cdd_trivia_t *n = t->next;
        C_CDD_FREE(t);
        t = n;
      }
      toks[k].trailing_trivia = NULL;
    }
    toks[k].start = (const uint8_t *)"";
    toks[k].length = 0u;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Renames file-scope `main` definitions/prototypes to `target_main`,
 * normalizes signatures (`main(void)`, `main()`, 2-arg `__unused`, 3-arg
 * `envp`, K&R `main`) to `int <target_main>(int argc, char *argv[])` without
 * `(void)` discards, and updates recursive `main(...)` calls.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] target_main New entry-point function identifier.
 * @param[out] out_mutated Set to 1 if any token in `tree` was modified.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_normalize_and_rename_main(
    cdd_cst_tree_t *tree, const char *target_main, int *out_mutated) {
  static const char k_environ_guard[] =
      "#if defined(_MSC_VER) && defined(_environ) && !defined(environ)\n"
      "#define environ _environ\n"
      "#endif\n"
      "#ifndef environ\n"
      "extern char **environ;\n"
      "#endif\n";
  cdd_token_t *toks;
  size_t total;
  size_t cur = 0u;
  int found_file_scope_main = 0;
  int emitted_environ_guard = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;
  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  /* Pass 1: Locate and normalize file-scope `main` prototypes & definitions */
  while (cur < total) {
    size_t s0 = 0u;
    size_t scan;
    int pd = 0;
    int bd = 0;
    int has_typedef = 0;
    int has_void_ret = 0;
    int has_static = 0;
    int saw_assign = 0;
    size_t main_idx = total;
    size_t lp_idx = total;

    rc = c_low_next_code_tok(toks, cur, total, &s0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (s0 >= total)
      break;

    if (toks[s0].kind == CDD_TOKEN_SEMICOLON ||
        toks[s0].kind == CDD_TOKEN_RBRACE) {
      cur = s0 + 1u;
      continue;
    }

    {
      int skipped_ext = 0;
      rc = multicall_try_skip_extern_c(toks, s0, total, &cur, &skipped_ext);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (skipped_ext)
        continue;
    }

    scan = s0;
    while (scan < total) {
      unsigned int skw = 0u;
      if (MC_IS_SKIP_TOK(&toks[scan])) {
        scan++;
        continue;
      }
      rc = multicall_tok_kw_flags(&toks[scan], &skw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (((pd == 0) & (bd == 0) & (!saw_assign)) != 0) {
        if (skw & MC_KW_TYPEDEF)
          has_typedef = 1;
        else if ((((skw & MC_KW_VOID) != 0u) & (lp_idx == total)) != 0)
          has_void_ret = 1;
        else if (skw & MC_KW_STATIC)
          has_static = 1;
        else if (toks[scan].kind == CDD_TOKEN_ASSIGN)
          saw_assign = 1;
      }

      if (toks[scan].kind == CDD_TOKEN_LPAREN) {
        if (((pd == 0) & (bd == 0) & (!has_typedef) & (lp_idx == total)) != 0) {
          size_t pv = 0u;
          rc = c_low_prev_nz(toks, scan, &pv);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pv > 0u) {
            unsigned int mkw = 0u;
            rc = multicall_tok_kw_flags(&toks[pv - 1u], &mkw);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (mkw & MC_KW_MAIN) {
              main_idx = pv - 1u;
              lp_idx = scan;
            }
          }
        }
        pd++;
      } else if (toks[scan].kind == CDD_TOKEN_RPAREN) {
        pd--;
      } else if (toks[scan].kind == CDD_TOKEN_LBRACKET) {
        bd++;
      } else if (toks[scan].kind == CDD_TOKEN_RBRACKET) {
        bd--;
      } else if (((pd == 0) & (bd == 0) &
                  (toks[scan].kind == CDD_TOKEN_LBRACE)) != 0) {
        int is_agg = 0;
        if (!saw_assign) {
          rc = c_low_lbrace_is_agg(toks, scan, 1, NULL, &is_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (saw_assign || is_agg) {
          int closed_m = 0;
          rc = multicall_find_matching_rbrace(toks, scan, total, &scan,
                                              &closed_m);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        break;
      } else if (((pd == 0) & (bd == 0) &
                  (toks[scan].kind == CDD_TOKEN_SEMICOLON)) != 0) {
        if (main_idx < total) {
          size_t rp_test = 0u;
          size_t after_rp = 0u;
          rc = c_low_find_matching_delim(toks, lp_idx, scan, &rp_test);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_code_tok(toks, rp_test + 1u, scan + 1u, &after_rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (after_rp < scan) {
            scan++;
            continue;
          }
        }
        break;
      }
      scan++;
    }

    if (scan >= total)
      break;

    if (main_idx < total) {
      size_t rp_idx = 0u;
      rc = c_low_find_matching_delim(toks, lp_idx, scan, &rp_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (toks[scan].kind == CDD_TOKEN_SEMICOLON) {
        struct c_low_strbuf_t hsb;
        const char *pooled = NULL;
        found_file_scope_main = 1;
        memset(&hsb, 0, sizeof(hsb));
        rc = c_low_sb_append_n(&hsb, 3u, "int ", target_main,
                               "(int argc, char *argv[]);");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
        }
        rc = cdd_pool_string_safe(tree, hsb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
        }
        rc = cdd_c_keep_err(c_low_sb_free(&hsb),
                            multicall_wipe_tok_range_free(toks, s0, scan + 1u));
        if (rc != CDD_C_SUCCESS)
          return rc;
        toks[s0].start = (const uint8_t *)pooled;
        toks[s0].length = strlen(pooled);
        *out_mutated = 1;
        cur = scan + 1u;
        continue;
      }

      {
        size_t lb_idx = scan;
        size_t after_rb = total;
        int closed_rb = 0;
        size_t rb_idx;
        int is_kr = 0;
        size_t p_starts[4] = {0u, 0u, 0u, 0u};
        size_t p_ends[4] = {0u, 0u, 0u, 0u};
        size_t nparams = 0u;
        char p_names[4][96];
        int p_void[4] = {0, 0, 0, 0};
        int p_pconst[4] = {0, 0, 0, 0};
        struct c_low_strbuf_t hdr_sb;
        struct c_low_strbuf_t body_pre_sb;
        int wrap_inner_block = 0;
        int need_env_guard = 0;
        cdd_c_error_t rc_wipe = CDD_C_SUCCESS;

        found_file_scope_main = 1;

        rc = multicall_find_matching_rbrace(toks, lb_idx, total, &after_rb,
                                            &closed_rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!closed_rb) {
          cur = scan + 1u;
          continue;
        }
        rb_idx = after_rb - 1u;

        {
          size_t k;
          for (k = rp_idx + 1u; k < lb_idx; k++) {
            if (toks[k].kind == CDD_TOKEN_SEMICOLON) {
              is_kr = 1;
              break;
            }
          }
        }

        {
          size_t ps = lp_idx + 1u;
          size_t first_code = 0u;
          rc = c_low_next_code_tok(toks, ps, rp_idx, &first_code);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (first_code < rp_idx) {
            while (ps < rp_idx && nparams < 4u) {
              size_t pe = ps;
              rc = c_low_scan_init_item_end(toks, ps, rp_idx, 0, &pe);
              if (rc != CDD_C_SUCCESS)
                return rc;
              p_starts[nparams] = ps;
              p_ends[nparams] = pe;
              rc = multicall_inspect_param_slice(
                  toks, ps, pe, p_names[nparams], sizeof(p_names[0]),
                  &p_void[nparams], &p_pconst[nparams]);
              if (rc != CDD_C_SUCCESS)
                return rc;
              nparams++;
              ps = pe + 1u;
            }
          }
        }

        memset(&hdr_sb, 0, sizeof(hdr_sb));
        memset(&body_pre_sb, 0, sizeof(body_pre_sb));

        if (!is_kr && nparams == 2u && !has_void_ret && p_names[0][0] != '\0' &&
            p_names[1][0] != '\0' && !p_pconst[1]) {
          /* Fast path: preserve exact 2-arg tokens, storage class, and
             parameter attributes (such as FreeBSD `__unused`) in-place, only
             renaming `main` (and adding `int ` if implicit-int `main(...)`)! */
          int has_ret_tok = 0;
          size_t k;
          const char *pooled_nm = NULL;
          for (k = s0; k < main_idx; k++) {
            if (!MC_IS_SKIP_TOK(&toks[k])) {
              unsigned int rkw = 0u;
              rc = multicall_tok_kw_flags(&toks[k], &rkw);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
              if ((rkw & (MC_KW_STATIC | MC_KW_EXTERN | MC_KW_INLINE)) == 0u) {
                has_ret_tok = 1;
                break;
              }
            }
          }
          if (!has_ret_tok) {
            rc = c_low_sb_append_n(&hdr_sb, 2u, "int ", target_main);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          } else {
            rc = c_low_sb_append(&hdr_sb, target_main);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          }
          rc = cdd_pool_string_safe(tree, hdr_sb.data, &pooled_nm);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          rc = cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                              c_low_sb_free(&body_pre_sb));
          if (rc != CDD_C_SUCCESS)
            return rc;
          toks[main_idx].start = (const uint8_t *)pooled_nm;
          toks[main_idx].length = strlen(pooled_nm);
          *out_mutated = 1;
          cur = rb_idx + 1u;
          continue;
        }

        if (nparams >= 3u) {
          need_env_guard = 1;
        }
        if (need_env_guard && !emitted_environ_guard) {
          emitted_environ_guard = 1;
          rc = c_low_sb_append(&hdr_sb, k_environ_guard);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
        }

        if (has_static) {
          rc = c_low_sb_append(&hdr_sb, "static ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
        }

        if (nparams == 0u || (nparams == 1u && p_void[0])) {
          /* `main()` or `main(void)` */
          rc = c_low_sb_append_n(&hdr_sb, 3u, "int ", target_main,
                                 "(int __cdd_argc, char *__cdd_argv[]) ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          rc = c_low_sb_append(
              &body_pre_sb, "{ if (__cdd_argc != 0 && __cdd_argv != 0) {} {");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          wrap_inner_block = 1;
        } else if (is_kr) {
          /* K&R `main(argc [, argv [, envp]]) ...` */
          const char *a1 = p_names[0];
          const char *a2 = (nparams >= 2u) ? p_names[1] : "__cdd_argv";
          rc = c_low_sb_append_n(&hdr_sb, 7u, "int ", target_main, "(int ", a1,
                                 ", char *", a2, "[]) ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          if (nparams == 1u) {
            rc = c_low_sb_append(&body_pre_sb, "{ if (__cdd_argv != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            wrap_inner_block = 1;
          } else if (nparams >= 3u) {
            rc = c_low_sb_append_n(&body_pre_sb, 5u, "{ char **", p_names[2],
                                   " = environ; if (", p_names[2],
                                   " != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            wrap_inner_block = 1;
          }
        } else if (nparams == 1u) {
          /* 1-arg ANSI `int main(int argc)` */
          char *p1_txt = NULL;
          rc = c_low_slice_text_dup(toks, p_starts[0], p_ends[0], &p1_txt);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          if (p_names[0][0] == '\0') {
            C_CDD_FREE(p1_txt);
            rc = c_low_sb_append_n(&hdr_sb, 3u, "int ", target_main,
                                   "(int __cdd_argc, char *__cdd_argv[]) ");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            rc = c_low_sb_append(
                &body_pre_sb, "{ if (__cdd_argc != 0 && __cdd_argv != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          } else {
            rc = c_low_sb_append_n(&hdr_sb, 5u, "int ", target_main, "(",
                                   p1_txt, ", char *__cdd_argv[]) ");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(p1_txt);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            C_CDD_FREE(p1_txt);
            rc = c_low_sb_append(&body_pre_sb, "{ if (__cdd_argv != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          }
          wrap_inner_block = 1;
        } else {
          /* 2-arg (requiring normalization) or 3-arg ANSI `main` */
          int need_p1_synth = (p_names[0][0] == '\0');
          int need_p2_synth = (p_names[1][0] == '\0' || p_pconst[1]);

          {
            char *p1_txt = NULL;
            char *p2_txt = NULL;
            if (!need_p1_synth) {
              rc = c_low_slice_text_dup(toks, p_starts[0], p_ends[0], &p1_txt);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (!need_p2_synth) {
              rc = c_low_slice_text_dup(toks, p_starts[1], p_ends[1], &p2_txt);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(p1_txt);
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            rc = c_low_sb_append_n(
                &hdr_sb, 7u, "int ", target_main, "(",
                need_p1_synth ? "int __cdd_argc" : p1_txt, ", ",
                need_p2_synth ? "char *__cdd_argv[]" : p2_txt, ") ");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(p1_txt);
              C_CDD_FREE(p2_txt);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            C_CDD_FREE(p1_txt);
            C_CDD_FREE(p2_txt);

            rc = c_low_sb_append(&body_pre_sb, "{ ");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            if (p_pconst[1] && p_names[1][0] != '\0') {
              rc = c_low_sb_append_n(&body_pre_sb, 3u, "const char **",
                                     p_names[1],
                                     " = (const char **)__cdd_argv; ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (nparams >= 3u && p_names[2][0] != '\0') {
              rc = c_low_sb_append_n(
                  &body_pre_sb, 3u, p_pconst[2] ? "const char **" : "char **",
                  p_names[2],
                  p_pconst[2] ? " = (const char **)environ; " : " = environ; ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (need_p1_synth) {
              rc = c_low_sb_append(&body_pre_sb, "if (__cdd_argc != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (p_names[1][0] == '\0') {
              rc = c_low_sb_append(&body_pre_sb, "if (__cdd_argv != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            } else if (p_pconst[1]) {
              rc = c_low_sb_append_n(&body_pre_sb, 3u, "if (", p_names[1],
                                     " != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (nparams >= 3u && p_names[2][0] != '\0') {
              rc = c_low_sb_append_n(&body_pre_sb, 3u, "if (", p_names[2],
                                     " != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            rc = c_low_sb_append(&body_pre_sb, "{");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            wrap_inner_block = 1;
          }
        }

        /* Apply rewritten header onto `toks[s0..lb_idx)` */
        {
          const char *pooled_hdr = NULL;
          rc = cdd_pool_string_safe(tree, hdr_sb.data, &pooled_hdr);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          rc_wipe = multicall_wipe_tok_range_free(toks, s0, lb_idx);
          toks[s0].start = (const uint8_t *)pooled_hdr;
          toks[s0].length = strlen(pooled_hdr);
        }

        /* Apply body wrapper if needed (`wrap_inner_block` or `has_void_ret`)
         */
        if (wrap_inner_block) {
          const char *pooled_lb = NULL;
          const char *pooled_rb = NULL;
          const char *rb_repl = has_void_ret ? " return 0; } }" : " } }";
          rc = cdd_pool_string_safe(tree, body_pre_sb.data, &pooled_lb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
          }
          rc = cdd_pool_string_safe(tree, rb_repl, &pooled_rb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
          }
          toks[lb_idx].start = (const uint8_t *)pooled_lb;
          toks[lb_idx].length = strlen(pooled_lb);
          toks[rb_idx].start = (const uint8_t *)pooled_rb;
          toks[rb_idx].length = strlen(pooled_rb);
        } else if (has_void_ret) {
          const char *pooled_rb = NULL;
          rc = cdd_pool_string_safe(tree, " return 0; }", &pooled_rb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
          }
          toks[rb_idx].start = (const uint8_t *)pooled_rb;
          toks[rb_idx].length = strlen(pooled_rb);
        }

        if (has_void_ret) {
          size_t bk;
          for (bk = lb_idx + 1u; bk < rb_idx; bk++) {
            if (toks[bk].kind == CDD_TOKEN_KEYWORD_RETURN) {
              size_t nr = 0u;
              rc = c_low_next_code_tok(toks, bk + 1u, rb_idx, &nr);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc,
                    cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
              }
              if (toks[nr].kind == CDD_TOKEN_SEMICOLON) {
                const char *pr = NULL;
                rc = cdd_pool_string_safe(tree, "return 0", &pr);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(
                      rc, cdd_c_keep_err(
                              rc_wipe,
                              cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                             c_low_sb_free(&body_pre_sb))));
                }
                toks[bk].start = (const uint8_t *)pr;
                toks[bk].length = strlen(pr);
              }
            }
          }
        }

        rc = cdd_c_keep_err(rc_wipe,
                            cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                           c_low_sb_free(&body_pre_sb)));
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_mutated = 1;
        cur = rb_idx + 1u;
        continue;
      }
    }

    if (toks[scan].kind == CDD_TOKEN_LBRACE) {
      int closed_m = 0;
      rc = multicall_find_matching_rbrace(toks, scan, total, &cur, &closed_m);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      cur = scan + 1u;
    }
  }

  /* Pass 2: Rewrite unshadowed recursive `main(...)` calls inside function
     bodies when `found_file_scope_main` is 1 */
  if (found_file_scope_main) {
    int bdepth = 0;
    int fn_shadow_main = 0;
    size_t i;

    for (i = 0u; i < total; i++) {
      if (MC_IS_SKIP_TOK(&toks[i]))
        continue;
      if (toks[i].kind == CDD_TOKEN_LBRACE) {
        size_t pv_lb = 0u;
        rc = c_low_prev_nz(toks, i, &pv_lb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (bdepth == 0 && pv_lb > 0u &&
            toks[pv_lb - 1u].kind == CDD_TOKEN_STRING) {
          continue;
        }
        if (bdepth == 0) {
          fn_shadow_main = 0;
          if (pv_lb > 0u && toks[pv_lb - 1u].kind == CDD_TOKEN_RPAREN) {
            size_t rp = pv_lb - 1u;
            size_t k = rp;
            int pd = 1;
            while (pd > 0) {
              k--;
              if (!MC_IS_SKIP_TOK(&toks[k])) {
                if (toks[k].kind == CDD_TOKEN_RPAREN)
                  pd++;
                else if (toks[k].kind == CDD_TOKEN_LPAREN)
                  pd--;
                if (pd > 0) {
                  unsigned int pmkw = 0u;
                  rc = multicall_tok_kw_flags(&toks[k], &pmkw);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (pmkw & MC_KW_MAIN) {
                    fn_shadow_main = 1;
                  }
                }
              }
            }
          }
        }
        bdepth++;
        continue;
      }
      if (toks[i].kind == CDD_TOKEN_RBRACE) {
        if (bdepth > 0) {
          bdepth--;
          if (bdepth == 0)
            fn_shadow_main = 0;
        }
        continue;
      }

      if (bdepth > 0 && !fn_shadow_main && toks[i].length == 4u &&
          memcmp(toks[i].start, "main", 4u) == 0) {
        size_t pv = 0u;
        size_t lp = 0u;
        rc = c_low_prev_nz(toks, i, &pv);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (((toks[pv - 1u].kind == CDD_TOKEN_DOT) |
             (toks[pv - 1u].kind == CDD_TOKEN_ARROW)) != 0) {
          continue;
        }
        rc = c_low_next_code_tok(toks, i + 1u, total, &lp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (lp < total && toks[lp].kind == CDD_TOKEN_LPAREN) {
          size_t rp = 0u;
          rc = c_low_find_matching_delim(toks, lp, total, &rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp < total) {
            size_t a_starts[4] = {0u, 0u, 0u, 0u};
            size_t a_ends[4] = {0u, 0u, 0u, 0u};
            size_t nargs = 0u;
            size_t as = lp + 1u;
            size_t fc = 0u;

            rc = c_low_next_code_tok(toks, as, rp, &fc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (fc < rp) {
              while (as < rp && nargs < 4u) {
                size_t ae = as;
                rc = c_low_scan_init_item_end(toks, as, rp, 0, &ae);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                a_starts[nargs] = as;
                a_ends[nargs] = ae;
                nargs++;
                as = ae + 1u;
              }
            }

            if (nargs == 2u) {
              const char *pooled_nm = NULL;
              rc = cdd_pool_string_safe(tree, target_main, &pooled_nm);
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks[i].start = (const uint8_t *)pooled_nm;
              toks[i].length = strlen(pooled_nm);
            } else {
              struct c_low_strbuf_t csb;
              const char *pooled_call = NULL;
              memset(&csb, 0, sizeof(csb));
              if (nargs == 0u) {
                rc =
                    c_low_sb_append_n(&csb, 2u, target_main, "(0, (char **)0)");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
              } else if (nargs == 1u) {
                char *a1 = NULL;
                rc = c_low_slice_text_dup(toks, a_starts[0], a_ends[0], &a1);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_sb_append_n(&csb, 4u, target_main, "(", a1,
                                       ", (char **)0)");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(a1);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                C_CDD_FREE(a1);
              } else {
                char *a1 = NULL;
                char *a2 = NULL;
                rc = c_low_slice_text_dup(toks, a_starts[0], a_ends[0], &a1);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_slice_text_dup(toks, a_starts[1], a_ends[1], &a2);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(a1);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_sb_append_n(&csb, 6u, target_main, "(", a1, ", ", a2,
                                       ")");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(a1);
                  C_CDD_FREE(a2);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                C_CDD_FREE(a1);
                C_CDD_FREE(a2);
              }
              rc = cdd_pool_string_safe(tree, csb.data, &pooled_call);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&csb));
              }
              {
                cdd_trivia_t *saved_trail = toks[rp].trailing_trivia;
                toks[rp].trailing_trivia = NULL;
                rc = multicall_wipe_tok_range_free(toks, i, rp + 1u);
                toks[i].start = (const uint8_t *)pooled_call;
                toks[i].length = strlen(pooled_call);
                toks[i].trailing_trivia = saved_trail;
                rc = CDD_C_FIRST_ERR(rc, c_low_sb_free(&csb));
                if (rc != CDD_C_SUCCESS) {
                  return rc;
                }
              }
              i = rp;
            }
            *out_mutated = 1;
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Applies multicall applet symbol prefixing (`--multicall-prefix`) and
 * `main` signature normalization (`--rename-main` /
 * `--normalize-main-signature`) to `tree`.
 */
NO_DISCARD cdd_c_error_t cdd_multicall_apply(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int has_prefix;
  int has_rename;
  char auto_main_buf[160];
  const char *eff_main = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!config) {
    return CDD_C_SUCCESS;
  }

  has_prefix =
      (config->multicall_prefix != NULL && config->multicall_prefix[0] != '\0');
  has_rename = (config->rename_main != NULL && config->rename_main[0] != '\0');

  if (has_rename) {
    eff_main = config->rename_main;
  } else if (has_prefix && config->normalize_main_signature) {
    CDD_STRCPY(auto_main_buf, sizeof(auto_main_buf), config->multicall_prefix);
    CDD_STRCAT(auto_main_buf, sizeof(auto_main_buf), "main");
    eff_main = auto_main_buf;
  }

  if (!has_prefix && !eff_main) {
    return CDD_C_SUCCESS;
  }

  /* Ensure `tree->base_tokens` reflects any prior node-level mutations */
  if (!tree->base_tokens) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (has_prefix) {
    char **local_syms = NULL;
    size_t num_local = 0u;
    size_t si;
    int mutated_mc = 0;

    if (config->num_multicall_symbols > 0u) {
      for (si = 0u; si < config->num_multicall_symbols; si++) {
        if (config->multicall_symbols[si]) {
          rc =
              multicall_add_symbol_unique(config->multicall_symbols[si],
                                          strlen(config->multicall_symbols[si]),
                                          config, &local_syms, &num_local);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_multicall_symbols_free(local_syms, num_local));
          }
        }
      }
    }

    rc = multicall_collect_symbols_ex(tree, config, 0,
                                      config->multicall_rename_statics,
                                      &local_syms, &num_local);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc,
                            cdd_multicall_symbols_free(local_syms, num_local));
    }

    if (num_local > 0u) {
      rc = multicall_rewrite_identifiers(tree, config->multicall_prefix,
                                         (const char *const *)local_syms,
                                         num_local, &mutated_mc);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_multicall_symbols_free(local_syms, num_local));
      }
    }
    rc_free = CDD_C_FIRST_ERR(
        rc_free, cdd_multicall_symbols_free(local_syms, num_local));

    if (mutated_mc) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
  }

  if (eff_main) {
    int mutated_main = 0;
    rc = multicall_normalize_and_rename_main(tree, eff_main, &mutated_main);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    if (mutated_main) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
  }

  return rc_free;
}
