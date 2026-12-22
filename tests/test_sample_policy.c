/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#include "../borland_sample_policy.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "sample policy:%d: %s\n", __LINE__, #x);                 \
      return 1;                                                                \
    }                                                                          \
  } while (0)
int main(void) {
  const char *args[] = {
      "sample",          "--demo", "file with spaces;$.c", "--ascii",
      "--frames",        "42",     "--compile-timeout-ms", "90",
      "--cancel-compile"};
  const char *bad[][4] = {{"sample", "--frames", "0", NULL},
                          {"sample", "--frames", "-1", NULL},
                          {"sample", "--frames", "100001", NULL},
                          {"sample", "--frames", "184467440737095516160", NULL},
                          {"sample", "--demo", NULL, NULL},
                          {"sample", "one", "two", NULL},
                          {"sample", "--unknown", NULL, NULL},
                          {"sample", "--lang", NULL, NULL},
                          {"sample", "--lang", "cobol", NULL},
                          {"sample", "--lang=fortran", NULL, NULL}};
  BorlandSampleArgs parsed, saved;
  char output[128], small[5] = "!!!!";
  const char tool[] =
      "compiler\033]52;c;bad\a\n\t\r\177\302\200\377 caf\303\251";
  size_t i;
  CHECK(borland_sample_parse_args(9, args, "untitled.c", &parsed) ==
        TURBO_C_OK);
  CHECK(parsed.demo && parsed.ascii && parsed.cancel_compile &&
        parsed.frames == 42 && parsed.compile_timeout_ms == 90);
  CHECK(!strcmp(parsed.path, "file with spaces;$.c"));
  saved = parsed;
  for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
    int n = bad[i][2] ? 3 : 2;
    CHECK(borland_sample_parse_args(n, bad[i], "untitled.c", &parsed) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(!memcmp(&parsed, &saved, sizeof parsed));
  }
  {
    const char *literal[] = {"sample", "--demo", "--", "-source;$.c"};
    CHECK(borland_sample_parse_args(4, literal, "untitled.c", &parsed) ==
          TURBO_C_OK);
    CHECK(parsed.demo && !strcmp(parsed.path, "-source;$.c"));
  }
  CHECK(borland_sample_parse_args(1, args, "untitled.c", &parsed) ==
        TURBO_C_OK);
  CHECK(!parsed.demo && !parsed.frames && !strcmp(parsed.path, "untitled.c"));
  {
    const char *readonly[] = {"sample", "--read-only", "source.c"};
    const char *refused[] = {"sample", "--read-only", "--demo", "source.c"};
    CHECK(borland_sample_parse_args(3, readonly, "untitled.c", &parsed) ==
          TURBO_C_OK);
    CHECK(parsed.read_only && !parsed.demo && !strcmp(parsed.path, "source.c"));
    saved = parsed;
    CHECK(borland_sample_parse_args(4, refused, "untitled.c", &parsed) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(!memcmp(&parsed, &saved, sizeof parsed));
  }
  {
    const char *scheme_args[] = {"sample", "--lang", "scheme", "source.ss"};
    const char *prolog_args[] = {"sample", "--lang=prolog", "source.pl"};
    const char *haskell_args[] = {"sample", "--lang", "haskell", "source.hs"};
    const char *c11_args[] = {"sample", "--lang", "c11", "source.c"};
    const char *missing_args[] = {"sample", "--lang", NULL};
    const char *cobol_args[] = {"sample", "--lang", "cobol", NULL};
    const char *fortran_args[] = {"sample", "--lang=fortran", NULL};

    CHECK(borland_sample_parse_args(4, scheme_args, "untitled.c", &parsed) ==
          TURBO_C_OK);
    CHECK(parsed.lang && !strcmp(parsed.lang, "scheme"));
    CHECK(!strcmp(parsed.path, "source.ss"));

    CHECK(borland_sample_parse_args(3, prolog_args, "untitled.c", &parsed) ==
          TURBO_C_OK);
    CHECK(parsed.lang && !strcmp(parsed.lang, "prolog"));
    CHECK(!strcmp(parsed.path, "source.pl"));

    CHECK(borland_sample_parse_args(4, haskell_args, "untitled.c", &parsed) ==
          TURBO_C_OK);
    CHECK(parsed.lang && !strcmp(parsed.lang, "haskell"));
    CHECK(!strcmp(parsed.path, "source.hs"));

    CHECK(borland_sample_parse_args(4, c11_args, "untitled.c", &parsed) ==
          TURBO_C_OK);
    CHECK(parsed.lang && !strcmp(parsed.lang, "c11"));
    CHECK(!strcmp(parsed.path, "source.c"));

    saved = parsed;
    CHECK(borland_sample_parse_args(2, missing_args, "untitled.c", &parsed) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(!memcmp(&parsed, &saved, sizeof parsed));

    CHECK(borland_sample_parse_args(3, missing_args, "untitled.c", &parsed) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(!memcmp(&parsed, &saved, sizeof parsed));

    CHECK(borland_sample_parse_args(3, cobol_args, "untitled.c", &parsed) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(!memcmp(&parsed, &saved, sizeof parsed));

    CHECK(borland_sample_parse_args(2, fortran_args, "untitled.c", &parsed) ==
          TURBO_C_INVALID_ARGUMENT);
    CHECK(!memcmp(&parsed, &saved, sizeof parsed));
  }
  {
    /* CABOL family: canonical and branded aliases accepted, cobol not. */
    static const struct {
      const char *lang, *path;
    } kFamily[] = {{"cabol", "contract.cabol"},
                   {"CABOL", "contract.cabol"},
                   {"Cabol", "contract.cabol"},
                   {"turbocabol", "contract.cabol"},
                   {"TurboCABOL", "contract.cabol"},
                   {"pascard", "demo.pascard"},
                   {"TurboPasCard", "demo.pascard"},
                   {"adabasic", "demo.abas"},
                   {"abas", "demo.abas"},
                   {"TurboAdaBasic", "demo.abas"},
                   {"cardalog", "demo.clog"},
                   {"clog", "demo.clog"},
                   {"TurboCardaLog", "demo.clog"},
                   {"karda", "demo.karda"},
                   {"TurboKarda", "demo.karda"},
                   {"uplc", "demo.upc"},
                   {"uplcc", "demo.upc"},
                   {"upc", "demo.upc"},
                   {"UplC", "demo.upc"},
                   {"turbouplc", "demo.upc"},
                   {"TurboUplC", "demo.upc"},
                   {"cardaql", "demo.upql"},
                   {"CARDAQL", "demo.upql"},
                   {"CardaQL", "demo.upql"},
                   {"upql", "demo.upql"},
                   {"turbocardaql", "demo.upql"},
                   {"TurboCardaQL", "demo.upql"},
                   {"spada", "demo.ada"},
                   {"SPADA", "demo.ada"},
                   {"Spada", "demo.ada"},
                   {"ada", "demo.ada"},
                   {"turbospada", "demo.ada"},
                   {"TurboSPADA", "demo.ada"},
                   {"forthano", "demo.4th"},
                   {"FORTHANO", "demo.4th"},
                   {"Forthano", "demo.4th"},
                   {"4th", "demo.4th"},
                   {"turboforthano", "demo.4th"},
                   {"TurboForthano", "demo.4th"},
                   {"lamada", "demo.lama"},
                   {"LAMADA", "demo.lama"},
                   {"LamAda", "demo.lama"},
                   {"lama", "demo.lama"},
                   {"turbolamada", "demo.lama"},
                   {"TurboLamAda", "demo.lama"},
                   {"linada", "demo.lina"},
                   {"LINADA", "demo.lina"},
                   {"LinAda", "demo.lina"},
                   {"lina", "demo.lina"},
                   {"turbolinada", "demo.lina"},
                   {"TurboLinAda", "demo.lina"},
                   {"adatalk", "demo.atalk"},
                   {"ADATALK", "demo.atalk"},
                   {"AdaTalk", "demo.atalk"},
                   {"atalk", "demo.atalk"},
                   {"turboadatalk", "demo.atalk"},
                   {"TurboAdaTalk", "demo.atalk"},
                   {"objuplc", "demo.m"},
                   {"OBJUPLC", "demo.m"},
                   {"Obj-uplC", "demo.m"},
                   {"obj-uplc", "demo.m"},
                   {"turboobjuplc", "demo.m"},
                   {"TurboObjUplC", "demo.m"}};
    size_t fi;
    for (fi = 0; fi < sizeof kFamily / sizeof kFamily[0]; ++fi) {
      const char *fargs[] = {"sample", "--lang", kFamily[fi].lang,
                             kFamily[fi].path};
      CHECK(borland_sample_parse_args(4, fargs, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, kFamily[fi].lang));
      CHECK(!strcmp(parsed.path, kFamily[fi].path));
    }
    {
      const char *eq_args[] = {"sample", "--lang=TurboKarda", "demo.karda"};
      const char *eq_uplc[] = {"sample", "--lang=TurboUplC", "demo.upc"};
      const char *eq_upql[] = {"sample", "--lang=TurboCardaQL", "demo.upql"};
      const char *eq_spada[] = {"sample", "--lang=TurboSPADA", "demo.ada"};
      const char *eq_forthano[] = {"sample", "--lang=TurboForthano",
                                   "demo.4th"};
      const char *eq_lamada[] = {"sample", "--lang=TurboLamAda", "demo.lama"};
      const char *eq_linada[] = {"sample", "--lang=TurboLinAda", "demo.lina"};
      const char *eq_adatalk[] = {"sample", "--lang=TurboAdaTalk",
                                  "demo.atalk"};
      const char *eq_objuplc[] = {"sample", "--lang=TurboObjUplC", "demo.m"};
      CHECK(borland_sample_parse_args(3, eq_args, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboKarda"));
      CHECK(borland_sample_parse_args(3, eq_uplc, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboUplC"));
      CHECK(borland_sample_parse_args(3, eq_upql, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboCardaQL"));
      CHECK(borland_sample_parse_args(3, eq_spada, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboSPADA"));
      CHECK(borland_sample_parse_args(3, eq_forthano, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboForthano"));
      CHECK(borland_sample_parse_args(3, eq_lamada, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboLamAda"));
      CHECK(borland_sample_parse_args(3, eq_linada, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboLinAda"));
      CHECK(borland_sample_parse_args(3, eq_adatalk, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboAdaTalk"));
      CHECK(borland_sample_parse_args(3, eq_objuplc, "untitled.c", &parsed) ==
            TURBO_C_OK);
      CHECK(parsed.lang && !strcmp(parsed.lang, "TurboObjUplC"));
    }
    saved = parsed;
    {
      const char *cobol_args[] = {"sample", "--lang", "cobol", "x.cabol"};
      const char *fortran_args[] = {"sample", "--lang=fortran", "x.cabol"};
      CHECK(borland_sample_parse_args(4, cobol_args, "untitled.c", &parsed) ==
            TURBO_C_INVALID_ARGUMENT);
      CHECK(!memcmp(&parsed, &saved, sizeof parsed));
      CHECK(borland_sample_parse_args(3, fortran_args, "untitled.c", &parsed) ==
            TURBO_C_INVALID_ARGUMENT);
      CHECK(!memcmp(&parsed, &saved, sizeof parsed));
    }
  }
  CHECK(borland_sample_printable(tool, sizeof tool - 1u, output,
                                 sizeof output) > 0);
  CHECK(!strcmp(output, "compiler^[]52;c;bad^G\n ^M^??? caf\303\251"));
  CHECK(!strchr(output, '\033') && !strchr(output, '\a'));
  CHECK(borland_sample_printable("\303\251\303\251", 4, small, 4) == 2);
  CHECK(!memcmp(small, "\303\251\0!", 4));
  CHECK(borland_sample_printable(NULL, 1, small, sizeof small) == 0 &&
        small[3] == '!');
  CHECK(!memcmp(small, "\303\251\0!", 4));
  CHECK(borland_sample_printable(NULL, 0, output, sizeof output) == 0 &&
        !output[0]);
  {
    static const char ed_raw[] =
        "> build cc\r\n\n\033[31;1mErr:\033[0m "
        "\033]52;c;bad\acaf\303\251\302\200\377 ok  \n";
    char out[128];
    char small_ed[4];
    CHECK(borland_sample_ed_clean(ed_raw, sizeof ed_raw - 1u, out,
                                  sizeof out) == strlen("Err: café  ok") &&
          strcmp(out, "Err: café  ok") == 0);
    CHECK(borland_sample_ed_clean("\303\251\303\251", 4, small_ed, 4) == 2 &&
          strcmp(small_ed, "\303\251") == 0);
  }
  puts("sample policy: argv/printable controls/UTF8 budget PASS");
  return 0;
}
