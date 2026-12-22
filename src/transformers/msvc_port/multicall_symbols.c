/**
 * @file multicall_symbols.c
 * @brief Standard C/POSIX/BSD symbol tables, declarator identifier extraction,
 * cross-TU external-symbol discovery (`cdd_multicall_collect_symbols`),
 * `#define` replacement-body prefixing, and parameter shadow tracking.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/multicall_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `multicall_symbols.c`. */
#define C_LOW_FILE_SALT 0x43000
#endif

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

/*
 * @brief Classifies a token into a bitmask of `MC_KW_*` flags.
 */
NO_DISCARD cdd_c_error_t multicall_tok_kw_flags(const cdd_token_t *tk,
                                                unsigned int *out_flags) {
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

/*
 * @brief Appends `sym[0..len)` to `*io_syms` if not excluded and not already
 * present.
 */
NO_DISCARD cdd_c_error_t multicall_add_symbol_unique(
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

/*
 * @brief Skips `__attribute__((...))` / `__declspec(...)` when `kwf` has
 * `MC_KW_ATTR` and the following code token is `(`.
 */
NO_DISCARD cdd_c_error_t multicall_try_skip_attr(const cdd_token_t *toks,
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

/*
 * @brief Enters an `extern "C"` or `extern "C" {` linkage header at file scope.
 */
NO_DISCARD cdd_c_error_t multicall_try_skip_extern_c(const cdd_token_t *toks,
                                                     size_t s0, size_t total,
                                                     size_t *out_next_cur,
                                                     int *out_skipped) {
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

/*
 * @brief Scans past a `{ ... }` block starting at `toks[lb_idx] == '{'`.
 */
NO_DISCARD cdd_c_error_t multicall_find_matching_rbrace(const cdd_token_t *toks,
                                                        size_t lb_idx,
                                                        size_t total,
                                                        size_t *out_after,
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

/*
 * @brief Internal worker collecting external (and optionally file-scope
 * `static`) symbols from `tree`.
 */
/**
 * @brief Adds `sym[0..sym_len)` to `*io_syms` unless `#define <sym>` appears
 * anywhere in `toks[0..total)`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Number of tokens in `toks`.
 * @param[in] sym Candidate identifier bytes.
 * @param[in] sym_len Byte length of `sym`.
 * @param[in] config Active transformation configuration.
 * @param[in,out] io_syms Heap-allocated symbol vector.
 * @param[in,out] io_num_syms Number of entries in `*io_syms`.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_collect_add_sym(
    const cdd_token_t *toks, size_t total, const char *sym, size_t sym_len,
    const cdd_transform_config_t *config, char ***io_syms,
    size_t *io_num_syms) {
  size_t i;
  cdd_c_error_t rc;
  for (i = 0u; i < total; i++) {
    if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *s = (const char *)toks[i].start;
      size_t len = toks[i].length;
      size_t p = 1u;
      size_t nm_s;
      rc = c_low_skip_hspace(s, p, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      p += 6u;
      rc = c_low_skip_hspace(s, p, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_s = p;
      while (p < len && C_LOW_IS_ID_CHAR(s[p]))
        p++;
      if (p - nm_s == sym_len && memcmp(s + nm_s, sym, sym_len) == 0) {
        return CDD_C_SUCCESS;
      }
    }
  }
  return multicall_add_symbol_unique(sym, sym_len, config, io_syms,
                                     io_num_syms);
}

NO_DISCARD cdd_c_error_t multicall_collect_symbols_ex(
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
        size_t fn_s =
            (size_t)(agg_end > s0) * agg_end + (size_t)(agg_end <= s0) * s0;
        int is_fn = 0;
        rc = multicall_extract_declarator_ident(toks, fn_s, hdr_end, &fn_idx,
                                                &is_fn);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fn_idx < hdr_end) {
          rc = multicall_collect_add_sym(
              toks, total, (const char *)toks[fn_idx].start,
              toks[fn_idx].length, config, io_syms, io_num_syms);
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
              rc = multicall_collect_add_sym(
                  toks, total, (const char *)toks[id_idx].start,
                  toks[id_idx].length, config, io_syms, io_num_syms);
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

/*
 * @brief Checks if `id[0..len)` appears in `syms[0..num_syms)`.
 */
NO_DISCARD cdd_c_error_t multicall_in_sym_table(const char *id, size_t len,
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

/*
 * @brief Rewrites applet symbols inside a `#define` replacement body while
 * skipping the macro name, macro formal parameter names, `#param`, `##`,
 * `.ident` / `->ident`, comments, and string/character literals.
 */
NO_DISCARD cdd_c_error_t multicall_rewrite_define_tok(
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

/*
 * @brief Collects formal parameter identifiers from a function header parameter
 * list `toks[lp_idx + 1 .. rp_idx)` into `shadows`.
 */
NO_DISCARD cdd_c_error_t multicall_record_fn_param_shadows(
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
