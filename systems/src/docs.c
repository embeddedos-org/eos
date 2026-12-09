// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/system.h"
#include "eos/log.h"
#include "eos/shell_cmd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(d) _mkdir(d)
#define PATH_SEP "\\"
#else
#include <sys/types.h>
#define MKDIR(d) mkdir(d, 0755)
#define PATH_SEP "/"
#endif

static void resolve_output_dir(char *out, size_t sz,
                               const EosDocsConfig *docs_cfg,
                               const EosConfig *cfg) {
    if (docs_cfg->output_dir[0]) {
        strncpy(out, docs_cfg->output_dir, sz - 1);
        out[sz - 1] = '\0';   /* out is uninitialised; a 511-char dir has no NUL */
    } else {
        snprintf(out, sz, "%s%sdocs", cfg->workspace.build_dir, PATH_SEP);
    }
}

/*
 * A value written between double quotes in a Doxyfile. A quote would end
 * the value early and a line break would start a new directive -- and a
 * Doxyfile can name programs to run (INPUT_FILTER, FILTER_PATTERNS), so a
 * configured title must not be able to add one.
 */
static int doxy_value_is_safe(const char *v) {
    for (const unsigned char *p = (const unsigned char *)v; *p; p++) {
        if (*p < 0x20 || *p == 0x7f || *p == '"' || *p == '\\') return 0;
    }
    return 1;
}

/*
 * Run (or, in a dry run, describe) a command built with EosShellCmd.
 * Paths here come from the project configuration, so they go through
 * eos_shell_cmd_arg() rather than being interpolated into a system()
 * string: a site_config such as  x"; touch /tmp/p; echo "  previously ran
 * the touch. A refused command is an error even in a dry run, so the
 * problem is reported before a real build is attempted. A tool that ran
 * and failed stays a warning, as before -- the docs are optional output.
 */
static EosResult run_docs_cmd(EosShellCmd *cmd, const char *what, int dry_run) {
    if (cmd->fault) {
        EOS_ERROR("  %s: refused -- a configured path contains shell "
                  "metacharacters or the command is too long", what);
        return EOS_ERR_INVALID;
    }
    if (dry_run) {
        EOS_INFO("  (dry-run) Would run: %s", cmd->buf);
        return EOS_OK;
    }
    EOS_INFO("  Running: %s", cmd->buf);
    EosResult rc = eos_shell_cmd_run(cmd, what);
    if (rc == EOS_ERR_INVALID) return rc;
    if (rc != EOS_OK) {
        EOS_WARN("  %s failed (is the tool installed?)", what);
        return EOS_ERR_BUILD;
    }
    return EOS_OK;
}

static EosResult build_api_docs(const EosDocsConfig *docs_cfg,
                                const EosConfig *cfg,
                                const char *output_dir, int dry_run) {
    char api_dir[EOS_MAX_PATH];
    int n = snprintf(api_dir, sizeof(api_dir), "%s%sapi", output_dir, PATH_SEP);
    if (n < 0 || (size_t)n >= sizeof(api_dir)) {
        EOS_ERROR("  API docs: output path too long");
        return EOS_ERR_INVALID;
    }

    EOS_INFO("  API docs: tool=%s", docs_cfg->api_tool);

    if (strcmp(docs_cfg->api_tool, "doxygen") == 0) {
        EosShellCmd cmd;
        eos_shell_cmd_init(&cmd);
        eos_shell_cmd_text(&cmd, "doxygen ");

        if (docs_cfg->api_config[0]) {
            eos_shell_cmd_arg(&cmd, docs_cfg->api_config);
        } else {
            /*
             * Generate a minimal Doxyfile on-the-fly, writing output to the
             * product build directory so docs ship with the image.
             */
            char doxyfile[EOS_MAX_PATH];
            n = snprintf(doxyfile, sizeof(doxyfile), "%s%sDoxyfile.auto",
                         cfg->workspace.build_dir, PATH_SEP);
            if (n < 0 || (size_t)n >= sizeof(doxyfile)) {
                EOS_ERROR("  API docs: build_dir too long for Doxyfile path");
                return EOS_ERR_INVALID;
            }

            const char *title = docs_cfg->title[0] ? docs_cfg->title
                                                   : cfg->project.name;
            if (!doxy_value_is_safe(title) ||
                !doxy_value_is_safe(cfg->project.version) ||
                !doxy_value_is_safe(api_dir)) {
                EOS_ERROR("  API docs: refused -- title, version or output "
                          "path contains a quote, backslash or control "
                          "character");
                return EOS_ERR_INVALID;
            }

            if (!dry_run) {
                MKDIR(cfg->workspace.build_dir);
                FILE *fp = fopen(doxyfile, "w");
                if (!fp) {
                    EOS_WARN("  Could not write %s; skipping API docs", doxyfile);
                    return EOS_OK;
                }
                fprintf(fp, "PROJECT_NAME = \"%s\"\n", title);
                fprintf(fp, "PROJECT_NUMBER = \"%s\"\n", cfg->project.version);
                fprintf(fp, "OUTPUT_DIRECTORY = \"%s\"\n", api_dir);
                fprintf(fp, "INPUT = core/include backends/include "
                            "pkg/include systems/include toolchains/include\n");
                fprintf(fp, "FILE_PATTERNS = *.h\n");
                fprintf(fp, "RECURSIVE = YES\n");
                fprintf(fp, "EXTRACT_ALL = YES\n");
                fprintf(fp, "GENERATE_HTML = YES\n");
                fprintf(fp, "GENERATE_LATEX = NO\n");
                fprintf(fp, "GENERATE_XML = YES\n");
                fprintf(fp, "OPTIMIZE_OUTPUT_FOR_C = YES\n");
                fprintf(fp, "QUIET = YES\n");
                fclose(fp);
                EOS_DEBUG("  Generated auto-Doxyfile: %s", doxyfile);
            }

            eos_shell_cmd_arg(&cmd, doxyfile);
        }

        if (!dry_run && !cmd.fault) MKDIR(api_dir);
        EosResult rc = run_docs_cmd(&cmd, "Doxygen", dry_run);
        if (rc == EOS_ERR_INVALID) return rc;
        if (rc == EOS_OK && !dry_run)
            EOS_INFO("  API docs generated: %s", api_dir);
    } else {
        EOS_WARN("  Unknown API doc tool: %s (supported: doxygen)", docs_cfg->api_tool);
    }

    return EOS_OK;
}

static EosResult build_user_docs(const EosDocsConfig *docs_cfg,
                                 const EosConfig *cfg,
                                 const char *output_dir, int dry_run) {
    /* cfg is part of the shared builder signature but this variant reads
     * everything it needs from docs_cfg. */
    (void)cfg;

    char site_dir[EOS_MAX_PATH];
    int n = snprintf(site_dir, sizeof(site_dir), "%s%ssite", output_dir, PATH_SEP);
    if (n < 0 || (size_t)n >= sizeof(site_dir)) {
        EOS_ERROR("  User docs: output path too long");
        return EOS_ERR_INVALID;
    }

    EOS_INFO("  User docs: tool=%s", docs_cfg->site_tool);

    EosShellCmd cmd;
    const char *what = NULL;
    eos_shell_cmd_init(&cmd);

    if (strcmp(docs_cfg->site_tool, "mkdocs") == 0) {
        what = "MkDocs";
        eos_shell_cmd_text(&cmd, "mkdocs build ");
        if (docs_cfg->site_config[0]) {
            eos_shell_cmd_text(&cmd, "-f ");
            eos_shell_cmd_arg(&cmd, docs_cfg->site_config);
            eos_shell_cmd_text(&cmd, " ");
        }
        eos_shell_cmd_text(&cmd, "-d ");
        eos_shell_cmd_arg(&cmd, site_dir);
        eos_shell_cmd_text(&cmd, " --quiet");
    } else if (strcmp(docs_cfg->site_tool, "docusaurus") == 0) {
        what = "Docusaurus";
        eos_shell_cmd_text(&cmd, "npx docusaurus build --out-dir ");
        eos_shell_cmd_arg(&cmd, site_dir);
    } else {
        EOS_WARN("  Unknown site tool: %s (supported: mkdocs, docusaurus)",
                 docs_cfg->site_tool);
        return EOS_OK;
    }

    EosResult rc = run_docs_cmd(&cmd, what, dry_run);
    if (rc == EOS_ERR_INVALID) return rc;
    if (rc == EOS_OK && !dry_run)
        EOS_INFO("  User docs generated: %s", site_dir);

    return EOS_OK;
}

EosResult eos_docs_build(const EosDocsConfig *docs_cfg, const EosConfig *cfg,
                         int dry_run) {
    if (!docs_cfg->enabled) {
        EOS_DEBUG("  Docs disabled, skipping");
        return EOS_OK;
    }

    char output_dir[EOS_MAX_PATH];
    resolve_output_dir(output_dir, sizeof(output_dir), docs_cfg, cfg);

    EOS_INFO("--- Documentation Build ---");
    EOS_INFO("  Project: %s v%s", cfg->project.name, cfg->project.version);
    EOS_INFO("  Output:  %s", output_dir);

    if (!dry_run) {
        MKDIR(output_dir);
    }

    if (docs_cfg->api_docs) {
        EOS_CHECK(build_api_docs(docs_cfg, cfg, output_dir, dry_run));
    }

    if (docs_cfg->user_docs) {
        EOS_CHECK(build_user_docs(docs_cfg, cfg, output_dir, dry_run));
    }

    EOS_INFO("--- Documentation Complete ---");
    return EOS_OK;
}

void eos_docs_dump(const EosDocsConfig *docs_cfg, const EosConfig *cfg) {
    char output_dir[EOS_MAX_PATH];
    resolve_output_dir(output_dir, sizeof(output_dir), docs_cfg, cfg);

    printf("Documentation:\n");
    printf("  enabled:    %s\n", docs_cfg->enabled ? "yes" : "no");
    if (docs_cfg->enabled) {
        printf("  api_docs:   %s (tool: %s)\n",
               docs_cfg->api_docs ? "yes" : "no", docs_cfg->api_tool);
        printf("  user_docs:  %s (tool: %s)\n",
               docs_cfg->user_docs ? "yes" : "no", docs_cfg->site_tool);
        printf("  output_dir: %s\n", output_dir);
        if (docs_cfg->api_config[0])
            printf("  api_config: %s\n", docs_cfg->api_config);
        if (docs_cfg->site_config[0])
            printf("  site_config:%s\n", docs_cfg->site_config);
    }
}
