// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/system.h"
#include "eos/log.h"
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

/* Size of a generated tool command line. */
#define DOCS_CMD_MAX 2048

/* Doxyfile settings that do not depend on the configuration. */
static const char *const k_doxyfile_fixed_lines[] = {
    "INPUT = core/include backends/include "
    "pkg/include systems/include toolchains/include\n",
    "FILE_PATTERNS = *.h\n",
    "RECURSIVE = YES\n",
    "EXTRACT_ALL = YES\n",
    "GENERATE_HTML = YES\n",
    "GENERATE_LATEX = NO\n",
    "GENERATE_XML = YES\n",
    "OPTIMIZE_OUTPUT_FOR_C = YES\n",
    "QUIET = YES\n",
};

/* Run a documentation tool, or only log the command in a dry run.
 * A non-zero exit is a warning "<tool> returned <rc><hint>"; on
 * success, if done_what is not NULL, "<done_what> generated: <done_dir>"
 * is logged. */
static void run_doc_tool(const char *cmd, int dry_run, const char *tool,
                         const char *hint, const char *done_what,
                         const char *done_dir) {
    if (dry_run) {
        EOS_INFO("  (dry-run) Would run: %s", cmd);
        return;
    }
    EOS_INFO("  Running: %s", cmd);
    int rc = system(cmd);
    if (rc != 0) {
        EOS_WARN("  %s returned %d%s", tool, rc, hint);
    } else if (done_what) {
        EOS_INFO("  %s generated: %s", done_what, done_dir);
    }
}

/* Write a minimal Doxyfile that sends output to api_dir, so the docs
 * ship with the image. A file that cannot be opened is skipped. */
static void write_auto_doxyfile(const char *doxyfile,
                                const EosDocsConfig *docs_cfg,
                                const EosConfig *cfg, const char *api_dir) {
    MKDIR(cfg->workspace.build_dir);
    FILE *fp = fopen(doxyfile, "w");
    if (!fp) return;

    fprintf(fp, "PROJECT_NAME = \"%s\"\n",
            docs_cfg->title[0] ? docs_cfg->title : cfg->project.name);
    fprintf(fp, "PROJECT_NUMBER = \"%s\"\n", cfg->project.version);
    fprintf(fp, "OUTPUT_DIRECTORY = \"%s\"\n", api_dir);
    for (size_t i = 0;
         i < sizeof(k_doxyfile_fixed_lines) / sizeof(k_doxyfile_fixed_lines[0]);
         i++) {
        fputs(k_doxyfile_fixed_lines[i], fp);
    }
    fclose(fp);
    EOS_DEBUG("  Generated auto-Doxyfile: %s", doxyfile);
}

static EosResult build_api_docs(const EosDocsConfig *docs_cfg,
                                const EosConfig *cfg,
                                const char *output_dir, int dry_run) {
    char api_dir[EOS_MAX_PATH];
    snprintf(api_dir, sizeof(api_dir), "%s%sapi", output_dir, PATH_SEP);

    EOS_INFO("  API docs: tool=%s", docs_cfg->api_tool);

    if (strcmp(docs_cfg->api_tool, "doxygen") != 0) {
        EOS_WARN("  Unknown API doc tool: %s (supported: doxygen)", docs_cfg->api_tool);
        return EOS_OK;
    }

    char cmd[DOCS_CMD_MAX];
    if (docs_cfg->api_config[0]) {
        snprintf(cmd, sizeof(cmd), "doxygen \"%s\"", docs_cfg->api_config);
    } else {
        char doxyfile[EOS_MAX_PATH];
        snprintf(doxyfile, sizeof(doxyfile), "%s%sDoxyfile.auto",
                 cfg->workspace.build_dir, PATH_SEP);
        if (!dry_run) {
            write_auto_doxyfile(doxyfile, docs_cfg, cfg, api_dir);
        }
        snprintf(cmd, sizeof(cmd), "doxygen \"%s\"", doxyfile);
    }

    if (!dry_run) {
        MKDIR(api_dir);
    }
    run_doc_tool(cmd, dry_run, "Doxygen", " (is doxygen installed?)",
                 "API docs", api_dir);
    return EOS_OK;
}

static EosResult build_user_docs(const EosDocsConfig *docs_cfg,
                                 const EosConfig *cfg,
                                 const char *output_dir, int dry_run) {
    /* cfg is part of the shared builder signature but this variant reads
     * everything it needs from docs_cfg. */
    (void)cfg;

    char site_dir[EOS_MAX_PATH];
    snprintf(site_dir, sizeof(site_dir), "%s%ssite", output_dir, PATH_SEP);

    EOS_INFO("  User docs: tool=%s", docs_cfg->site_tool);

    char cmd[DOCS_CMD_MAX];
    if (strcmp(docs_cfg->site_tool, "mkdocs") == 0) {
        if (docs_cfg->site_config[0]) {
            snprintf(cmd, sizeof(cmd),
                     "mkdocs build -f \"%s\" -d \"%s\" --quiet",
                     docs_cfg->site_config, site_dir);
        } else {
            snprintf(cmd, sizeof(cmd),
                     "mkdocs build -d \"%s\" --quiet", site_dir);
        }
        run_doc_tool(cmd, dry_run, "MkDocs", " (is mkdocs installed?)",
                     "User docs", site_dir);
    } else if (strcmp(docs_cfg->site_tool, "docusaurus") == 0) {
        snprintf(cmd, sizeof(cmd), "npx docusaurus build --out-dir \"%s\"", site_dir);
        run_doc_tool(cmd, dry_run, "Docusaurus", "", NULL, NULL);
    } else {
        EOS_WARN("  Unknown site tool: %s (supported: mkdocs, docusaurus)",
                 docs_cfg->site_tool);
    }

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
