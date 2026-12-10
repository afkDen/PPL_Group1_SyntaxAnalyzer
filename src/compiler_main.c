#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "ternfold/source_manager.h"
#include "ternfold/diagnostics.h"
#include "ternfold/token_dump.h"
#include "ternfold/symbol_table.h"
#include "ternfold/parser.h"
#include "ternfold/ast_dump.h"
#include "ternfold/visual_trace.h"
#include "ternfold/resolve.h"
#include "ternfold/check.h"
#include "typed_signatures.h"
#include "ternfold/plan_dump.h"
#include "ternfold/core_dump.h"
#include "ternfold/core_lower.h"
#include "execution/driver_run.h"
#include "backend/driver_native.h"
#include "repl.h"
#include "ternfold/trace_artifact.h"
#include "ternfold/format.h"
#include "ternfold/editor.h"

#include <signal.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

static int driver_error(const char *message, int code) {
    if (fprintf(stderr,"ternfold: %s\n",message) < 0 || fflush(stderr) != 0) return 2;
    return code;
}
static bool extension(const char *path) {
    size_t length = strlen(path);
    return length >= 4 && strcmp(path+length-4,".tfd") == 0;
}

static int format_source(const char *path,bool check) {
    TfSourceManager *manager=NULL; const TfManagedSource *entry=NULL;
    TfFormatResult formatted={0}; TfLexResult lex={0}; TfParseResult *parse=NULL;
    TfDiagnosticBag *bag=NULL;
    const char *failure=NULL;
    int status=2;
    if (!extension(path)) return driver_error("source file extension must be exactly .tfd",1);
    if (tf_source_manager_create(&manager,NULL)!=TF_OK) { failure="cannot allocate formatter source manager"; goto done; }
    const TfStatus loaded=tf_source_manager_load(manager,path,&entry);
    if (loaded==TF_HOST_ERROR) { failure="cannot load formatter source"; goto done; }
    if (loaded==TF_SOURCE_ERROR) {
        if (tf_diagnostic_bag_create(&bag,100,NULL)!=TF_OK ||
            tf_diagnostic_bag_source(bag,entry->source)!=TF_OK ||
            tf_diagnostic_bag_write(stderr,bag,TF_DIAG_TEXT,TF_DIAG_COLOR_NEVER)!=TF_OK) {
            failure="cannot write source diagnostic"; goto done;
        }
        status=1; goto done;
    }
    const TfStatus result=tf_format(&formatted,entry->source,NULL,NULL);
    if (result==TF_SOURCE_ERROR) {
        if (tf_lex(&lex,entry->source,100,NULL)!=TF_OK || tf_parse(&parse,&lex,NULL,NULL)!=TF_OK ||
            tf_diagnostic_bag_write(stderr,tf_parse_diagnostics(parse),TF_DIAG_TEXT,TF_DIAG_COLOR_NEVER)!=TF_OK) {
            failure="cannot render formatting diagnostic"; goto done;
        }
        status=1;
    } else if (result!=TF_OK) failure="cannot format source (allocation or parser resource limit)";
    else if (check) {
        status=formatted.length==entry->source->length &&
               memcmp(formatted.bytes,entry->source->bytes,formatted.length)==0 ? 0 : 1;
        if (status && fputs("ternfold: source differs from canonical formatting\n",stderr)==EOF)
            failure="cannot write formatting check result";
    } else if (fwrite(formatted.bytes,1,formatted.length,stdout)!=formatted.length || fflush(stdout)!=0)
        failure="cannot write formatted source";
    else status=0;
done:
    tf_format_destroy(&formatted); tf_parse_destroy(parse); tf_lex_destroy(&lex);
    tf_diagnostic_bag_destroy(bag); tf_source_manager_destroy(manager);
    if (fflush(stderr)!=0) failure="cannot flush formatting diagnostics";
    return failure ? driver_error(failure,2) : status;
}
typedef enum { INSPECT_CHECK, INSPECT_PLAN, INSPECT_CORE, EXECUTE_RUN, EMIT_C, BUILD_NATIVE } DriverMode;

static int check_source(const char *path, const char *root, TfDiagnosticFormat format,
                        DriverMode mode, bool json, const char *input,
                        const TfDriverNativeOptions *native, const char *trace_path) {
    TfSourceManager *manager = NULL;
    TfResolution *resolution = NULL;
    TfTypedSignatures *signatures = NULL;
    TfTypedProgram *typed = NULL;
    TfMachineProgram *machines = NULL;
    TfCoreProgram *core = NULL;
    TfVerifiedCore *verified = NULL;
    TfResolveOptions options = {root, 100};
    const TfDiagnosticBag *shown;
    const char *failure = NULL;
    int code = 2;
    const bool native_mode=mode==EMIT_C || mode==BUILD_NATIVE;
    if (tf_source_manager_create(&manager,NULL) != TF_OK ||
        tf_resolve(&resolution,manager,path,&options,NULL) != TF_OK) {
        failure = "cannot resolve source (read/path capability, resource limit or allocation failure)";
        goto done;
    }
    shown = tf_resolution_diagnostics(resolution);
    if (!tf_diagnostic_bag_has_errors(shown)) {
        if (tf_signatures_build(&signatures,resolution,100,NULL) != TF_OK) {
            failure = "cannot build type signatures (resource limit or allocation failure)";
            goto done;
        }
        shown = tf_signatures_diagnostics(signatures);
        if (!tf_diagnostic_bag_has_errors(shown)) {
            if (tf_check(&typed,resolution,signatures,100,NULL) != TF_OK ||
                tf_diagnostic_phase_kind(tf_typed_program_phase(typed)) == TF_DIAG_PHASE_INVALID) {
                failure = "cannot check types (host arithmetic capability, resource limit or allocation failure)";
                goto done;
            }
            shown = tf_typed_program_diagnostics(typed);
            if (!tf_diagnostic_bag_has_errors(shown)) {
                if (tf_machine_program_build(&machines,typed,100,NULL) != TF_OK) {
                    failure = "cannot analyze machines (resource limit or allocation failure)";
                    goto done;
                }
                shown = tf_machine_program_diagnostics(machines);
            }
        }
    }
    code = tf_diagnostic_bag_has_errors(shown) ? 1 : 0;
    if (((mode!=EXECUTE_RUN && !native_mode) || code!=0) &&
        (tf_diagnostic_bag_write(stderr,shown,format,TF_DIAG_COLOR_NEVER) != TF_OK || fflush(stderr) != 0))
        failure = "cannot write diagnostics";
    else if (code == 0) {
        if (mode == INSPECT_PLAN) {
            if (tf_plan_dump_write(stdout,machines,json) != TF_OK) failure = "cannot write machine plan";
        } else if (mode == INSPECT_CORE || mode == EXECUTE_RUN || native_mode) {
            TfCoreLowerIssue lowering = {0};
            TfCoreVerifyIssue verification = {0};
            if (tf_core_lower(&core,machines,NULL,&lowering) != TF_OK) {
                failure = lowering.code == TF_CORE_LOWER_UNSUPPORTED_FORM ?
                    "source form is not yet supported by Core lowering" :
                    "cannot lower to Core (resource limit or compiler invariant failure)";
            } else if (tf_core_verify(&verified,core,NULL,&verification) != TF_OK) {
                failure = "cannot verify lowered Core (resource limit or compiler invariant failure)";
            } else if (mode==EXECUTE_RUN) {
                code=tf_run_verified_traced(verified,shown,input,format,&failure,trace_path);
            } else if (native_mode) {
                const TfCoreProgramData *data=tf_verified_core_data(verified);
                if (tf_core_function(data,data->entry)==NULL)
                    code=tf_driver_missing_entry(shown,format,mode==EMIT_C ?
                        "emit-c requires a root pub fn main() -> List[Text]" :
                        "build requires a root pub fn main() -> List[Text]",&failure);
                else if (tf_diagnostic_bag_write(stderr,shown,format,TF_DIAG_COLOR_NEVER)!=TF_OK ||
                         fflush(stderr)!=0)
                    failure="cannot write diagnostics";
                else failure=tf_driver_native(verified,resolution,native,mode==BUILD_NATIVE);
            } else if (tf_core_dump_write(stdout,verified) != TF_OK) {
                failure = "cannot write Core";
            }
        } else if (fputs("Frontend checks succeeded.\n",stdout) == EOF)
            failure = "cannot write check result";
        if (mode!=EXECUTE_RUN && fflush(stdout) != 0 && failure == NULL) failure = "cannot write inspection result";
    }
done:
    tf_verified_core_destroy(verified);
    tf_core_program_destroy(core);
    tf_machine_program_destroy(machines);
    tf_typed_program_destroy(typed);
    tf_signatures_destroy(signatures);
    tf_resolution_destroy(resolution);
    tf_source_manager_destroy(manager);
    return failure != NULL ? driver_error(failure,2) : code;
}
typedef enum { AST_OUT_TEXT, AST_OUT_JSON, AST_OUT_TREE } AstOutputMode;

static int parse_symbol_table_mode(const char *table_path, AstOutputMode out_mode,
                                   TfDiagnosticFormat diagnostic_format, bool trace_tokens) {
    TfSource source = {0};
    TfLexResult lex = {0};
    TfParseResult *parsed = NULL;
    TfDiagnosticBag *bag = NULL;
    const TfDiagnosticBag *shown = NULL;
    char errbuf[256] = {0};
    const char *failure = NULL;
    TfStatus status;
    int code = 2;

    if (tf_diagnostic_bag_create(&bag, 100, NULL) != TF_OK) {
        return driver_error("cannot allocate diagnostic session", 2);
    }
    status = tf_symbol_table_load(table_path, &source, &lex, NULL,
                                  trace_tokens ? stderr : NULL, errbuf, sizeof(errbuf));
    if (trace_tokens && fflush(stderr) != 0) {
        failure = "cannot flush token stream trace";
        goto done;
    }
    if (status == TF_SOURCE_ERROR && !source.valid && source.bytes != NULL) {
        if (tf_diagnostic_bag_source(bag, &source) != TF_OK) {
            failure = "cannot build source diagnostics";
            goto done;
        }
        code = 1;
        if (out_mode == AST_OUT_JSON) {
            status = fputs("{\"schema_version\":1,\"root\":null,\"has_errors\":true,\"nodes\":[]}\n", stdout) == EOF ? TF_HOST_ERROR : TF_OK;
        } else if (out_mode == AST_OUT_TREE) {
            status = fputs("AST Visual Tree (root=null, has_errors=true, nodes=0)\n", stdout) == EOF ? TF_HOST_ERROR : TF_OK;
        } else {
            status = fputs("AST root=null has_errors=true nodes=0\n", stdout) == EOF ? TF_HOST_ERROR : TF_OK;
        }
        if (status != TF_OK || fflush(stdout) != 0) {
            failure = "cannot write AST output";
            goto done;
        }
        if (tf_diagnostic_bag_write(stderr, bag, diagnostic_format, TF_DIAG_COLOR_NEVER) != TF_OK ||
            fflush(stderr) != 0) {
            failure = "cannot write diagnostics";
        }
        goto done;
    }
    if (status == TF_SOURCE_ERROR) {
        tf_diagnostic_bag_destroy(bag);
        tf_lex_destroy(&lex);
        tf_source_destroy(&source);
        (void)fprintf(stderr, "ternfold: invalid symbol table (%s)\n",
                      errbuf[0] != '\0' ? errbuf : "validation failed");
        (void)fflush(stderr);
        return 2;
    }
    if (status != TF_OK) {
        failure = errbuf[0] != '\0' ? errbuf : "cannot load symbol table file";
        goto done;
    }
    if (tf_parse(&parsed, &lex, NULL, NULL) != TF_OK) {
        failure = "cannot build syntax result (allocation/nesting budget failure)";
        goto done;
    }
    shown = tf_parse_diagnostics(parsed);
    code = tf_diagnostic_bag_has_errors(shown) ? 1 : 0;
    if (out_mode == AST_OUT_TREE) {
        status = tf_visual_ast_tree_write(stdout, tf_parse_ast(parsed), code == 1);
    } else {
        status = tf_ast_dump_write(stdout, tf_parse_ast(parsed), code == 1, out_mode == AST_OUT_JSON);
    }
    if (status != TF_OK || fflush(stdout) != 0) {
        failure = "cannot write AST output";
        goto done;
    }
    if (tf_diagnostic_bag_write(stderr, shown, diagnostic_format, TF_DIAG_COLOR_NEVER) != TF_OK ||
        fflush(stderr) != 0) {
        failure = "cannot write diagnostics";
    }
done:
    tf_parse_destroy(parsed);
    tf_lex_destroy(&lex);
    tf_source_destroy(&source);
    tf_diagnostic_bag_destroy(bag);
    return failure != NULL ? driver_error(failure, 2) : code;
}

int main(int argc, char **argv) {
    TfSourceManager *manager = NULL;
    TfDiagnosticBag *bag = NULL;
    const TfManagedSource *entry = NULL;
    TfLexResult lex = {0};
    TfParseResult *parsed = NULL;
    const TfDiagnosticBag *shown;
    bool ast_mode, check_mode, plan_mode, core_mode, run_mode, emit_mode, build_mode, native_mode;
    TfDriverNativeOptions native={0};
    bool optimization_seen=false, trace_tokens=false, trace_dfa=false, tree_mode=false;
    TfTokenDumpFormat dump_format = TF_TOKEN_DUMP_TEXT;
    TfDiagnosticFormat diagnostic_format = TF_DIAG_TEXT;
    const char *directory = NULL, *classroom_dir = NULL, *parser_input = NULL;
    const char *root = NULL, *input = NULL, *failure = NULL, *trace_path = NULL;
    TfStatus status;
    int i, code = 2;
#ifdef _WIN32
    (void)SetErrorMode(GetErrorMode()|SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    if (_setmode(_fileno(stdout),_O_BINARY) == -1 || _setmode(_fileno(stderr),_O_BINARY) == -1) return 2;
#else
    if (signal(SIGPIPE,SIG_IGN) == SIG_ERR) return 2;
#endif
    if (argc == 2 && strcmp(argv[1],"--help") == 0) {
        if (fputs("Usage: ternfold tokens source.tfd [--json] [--diagnostics-json] [--symbol-table DIR]\n"
                  "                                 [--classroom-table DIR] [--parser-input FILE] [--trace-dfa]\n"
                  "       ternfold tokens --dfa-summary\n"
                  "Options follow source, in any order, once each. DIR must already exist.\n"
                  "       ternfold parse-table FILE [--json | --tree] [--diagnostics-json] [--trace-tokens]\n"
                  "       ternfold ast --from-symbol-table FILE [--json | --tree] [--diagnostics-json] [--trace-tokens]\n"
                  "       ternfold ast source.tfd [--json | --tree] [--diagnostics-json]\n"
                  "       ternfold check source.tfd [--root DIR] [--diagnostics-json]\n"
                  "       ternfold plan source.tfd [--root DIR] [--json] [--diagnostics-json]\n"
                  "       ternfold core source.tfd [--root DIR] [--diagnostics-json]\n"
                  "       ternfold run source.tfd [--root DIR] [--stdin-file FILE] [--diagnostics-json]\n"
                  "       ternfold emit-c source.tfd [-o FILE] [--opt 0|1] [--root DIR] [--diagnostics-json]\n"
                  "       ternfold build source.tfd -o EXE [--cc PATH] [--runtime-root DIR] [--sanitize]\n"
                  "                                     [--opt 0|1] [--root DIR] [--diagnostics-json]\n"
                  "       ternfold repl [--root DIR]\n"
                  "       ternfold run source.tfd [--trace NEW_FILE] (also writes NEW_FILE.origins)\n"
                  "       ternfold replay TRACE_FILE\n"
                  "       ternfold fmt source.tfd [--check] (formatted source on stdout)\n"
                  "       ternfold lsp [--root DIR]\n"
                  "Check validates the frontend, including machine scheduling.\n"
                  "Core prints verified, structured intermediate code without executing it.\n"
                  "Emit C17 to stdout or -o FILE. Build uses --cc or TF_CC and runtime root DIR (default .).\n"
                  "--json: tokens, AST or plan schema v1 on stdout; --diagnostics-json: diagnostic schema v2 on stderr.\n"
                  "Invalid source: empty tokens, source_valid=false; diagnostics carry raw byte ranges.\n"
                  "No Symbol Table.txt is written without --symbol-table. Driver errors remain text.\n"
                  "Paths follow native SourceManager capabilities (Windows ANSI, queryable insensitive ancestors).\n"
                  "AST JSON schema v1 uses stable node IDs; recovery trees are inspection only.\n"
                  "Invalid source: AST root=null, has_errors=true, empty nodes (no invented syntax).\n"
                  "Exit: 0 success, 1 diagnosed source error, 2 usage/host/output failure, 3 runtime fault.\n",stdout) == EOF ||
            fflush(stdout) != 0) return 2;
        return fflush(stderr) == 0 ? 0 : 2;
    }
    if (argc == 3 && strcmp(argv[1], "tokens") == 0 && strcmp(argv[2], "--dfa-summary") == 0) {
        if (tf_visual_dfa_summary_write(stdout) != TF_OK || fflush(stdout) != 0) {
            return driver_error("cannot write DFA summary", 2);
        }
        return 0;
    }
    if ((argc >= 2 && strcmp(argv[1], "parse-table") == 0) ||
        (argc >= 3 && strcmp(argv[1], "ast") == 0 && strcmp(argv[2], "--from-symbol-table") == 0)) {
        const char *table_path = NULL;
        int opt_start = strcmp(argv[1], "parse-table") == 0 ? 3 : 4;
        if (strcmp(argv[1], "parse-table") == 0) {
            if (argc < 3 || argv[2][0] == '\0' || argv[2][0] == '-') {
                return driver_error("expected parse-table FILE [--json | --tree] [--diagnostics-json] [--trace-tokens]; use --help", 2);
            }
            table_path = argv[2];
        } else {
            if (argc < 4 || argv[3][0] == '\0' || argv[3][0] == '-') {
                return driver_error("expected ast --from-symbol-table FILE [--json | --tree] [--diagnostics-json] [--trace-tokens]; use --help", 2);
            }
            table_path = argv[3];
        }
        for (i = opt_start; i < argc; ++i) {
            if (strcmp(argv[i], "--json") == 0 && dump_format == TF_TOKEN_DUMP_TEXT && !tree_mode) dump_format = TF_TOKEN_DUMP_JSON;
            else if (strcmp(argv[i], "--tree") == 0 && !tree_mode && dump_format == TF_TOKEN_DUMP_TEXT) tree_mode = true;
            else if (strcmp(argv[i], "--diagnostics-json") == 0 && diagnostic_format == TF_DIAG_TEXT) diagnostic_format = TF_DIAG_JSON;
            else if (strcmp(argv[i], "--trace-tokens") == 0 && !trace_tokens) trace_tokens = true;
            else return driver_error("unknown, duplicate or incomplete option; use --help", 2);
        }
        return parse_symbol_table_mode(table_path,
                                       tree_mode ? AST_OUT_TREE :
                                       dump_format == TF_TOKEN_DUMP_JSON ? AST_OUT_JSON : AST_OUT_TEXT,
                                       diagnostic_format, trace_tokens);
    }
    if (argc>=2 && strcmp(argv[1],"fmt")==0) {
        if ((argc!=3 && argc!=4) || (argc==4 && strcmp(argv[3],"--check")!=0))
            return driver_error("expected fmt source.tfd [--check]",2);
        return format_source(argv[2],argc==4);
    }
    if (argc>=2 && strcmp(argv[1],"lsp")==0) {
        if (argc==4 && strcmp(argv[2],"--root")==0 && argv[3][0]!='\0') root=argv[3];
        else if (argc!=2) return driver_error("expected lsp [--root DIR]",2);
#ifdef _WIN32
        if (_setmode(_fileno(stdin),_O_BINARY)==-1) return driver_error("cannot configure editor input",2);
#endif
        return tf_editor_serve(stdin,stdout,root,NULL)==TF_OK && fflush(stdout)==0 ? 0 :
               driver_error("editor protocol or compiler host failure",2);
    }
    if (argc>=2 && strcmp(argv[1],"replay")==0) {
        if (argc!=3 || argv[2][0]=='\0') return driver_error("expected replay TRACE_FILE",2);
        return tf_trace_artifact_replay(stdout,argv[2])==TF_TRACE_IO_OK ? 0 :
               driver_error("cannot inspect trace (read, syntax, order or size failure)",2);
    }
    if (argc>=2 && strcmp(argv[1],"repl")==0) {
        if (argc==4 && strcmp(argv[2],"--root")==0 && argv[3][0]!='\0' && argv[3][0]!='-') root=argv[3];
        else if (argc!=2) return driver_error("expected repl [--root DIR]",2);
#ifdef _WIN32
        DWORD console_mode;
        const bool console_input=GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&console_mode)!=0;
        const bool prompt=console_input && GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE),&console_mode)!=0;
        if (!console_input && _setmode(_fileno(stdin),_O_BINARY)==-1) return driver_error("cannot configure REPL input",2);
#else
        const bool prompt=isatty(fileno(stdin))!=0 && isatty(fileno(stdout))!=0;
#endif
        return tf_repl(stdin,stdout,stderr,root,prompt);
    }
    if (argc < 3 || (strcmp(argv[1],"tokens") != 0 && strcmp(argv[1],"ast") != 0 &&
                     strcmp(argv[1],"check") != 0 && strcmp(argv[1],"plan") != 0 &&
                     strcmp(argv[1],"core") != 0 && strcmp(argv[1],"run") != 0 &&
                     strcmp(argv[1],"emit-c") != 0 && strcmp(argv[1],"build") != 0) || argv[2][0] == '\0' || argv[2][0] == '-')
        return driver_error("expected tokens/ast/check/plan/core/run/emit-c/build source.tfd; use --help",2);
    ast_mode = strcmp(argv[1],"ast") == 0;
    check_mode = strcmp(argv[1],"check") == 0;
    plan_mode = strcmp(argv[1],"plan") == 0;
    core_mode = strcmp(argv[1],"core") == 0;
    run_mode = strcmp(argv[1],"run") == 0;
    emit_mode=strcmp(argv[1],"emit-c")==0;
    build_mode=strcmp(argv[1],"build")==0;
    native_mode=emit_mode || build_mode;
    for (i = 3; i < argc; ++i) {
        const bool has_value=i+1<argc && argv[i+1][0]!='\0' && argv[i+1][0]!='-';
        if (!check_mode && !core_mode && !run_mode && !native_mode && strcmp(argv[i],"--json") == 0 && dump_format == TF_TOKEN_DUMP_TEXT && !tree_mode) dump_format = TF_TOKEN_DUMP_JSON;
        else if (ast_mode && strcmp(argv[i],"--tree") == 0 && !tree_mode && dump_format == TF_TOKEN_DUMP_TEXT) tree_mode = true;
        else if (strcmp(argv[i],"--diagnostics-json") == 0 && diagnostic_format == TF_DIAG_TEXT) diagnostic_format = TF_DIAG_JSON;
        else if (!ast_mode && !check_mode && !plan_mode && !core_mode && !run_mode && !native_mode &&
                 strcmp(argv[i],"--trace-dfa")==0 && !trace_dfa) trace_dfa=true;
        else if (!ast_mode && !check_mode && !plan_mode && !core_mode && !run_mode && !native_mode &&
                 strcmp(argv[i],"--symbol-table")==0 && directory==NULL && has_value) directory=argv[++i];
        else if (!ast_mode && !check_mode && !plan_mode && !core_mode && !run_mode && !native_mode &&
                 strcmp(argv[i],"--classroom-table")==0 && classroom_dir==NULL && has_value) classroom_dir=argv[++i];
        else if (!ast_mode && !check_mode && !plan_mode && !core_mode && !run_mode && !native_mode &&
                 strcmp(argv[i],"--parser-input")==0 && parser_input==NULL && has_value) parser_input=argv[++i];
        else if ((check_mode || plan_mode || core_mode || run_mode || native_mode) &&
                 strcmp(argv[i],"--root")==0 && root==NULL && has_value) root=argv[++i];
        else if (run_mode && strcmp(argv[i],"--stdin-file")==0 && input==NULL && has_value) input=argv[++i];
        else if (run_mode && strcmp(argv[i],"--trace")==0 && trace_path==NULL && has_value) trace_path=argv[++i];
        else if (native_mode && strcmp(argv[i],"-o")==0 && native.output==NULL && has_value) native.output=argv[++i];
        else if (build_mode && strcmp(argv[i],"--cc")==0 && native.compiler==NULL && has_value) native.compiler=argv[++i];
        else if (build_mode && strcmp(argv[i],"--runtime-root")==0 && native.runtime==NULL && has_value) native.runtime=argv[++i];
        else if (build_mode && strcmp(argv[i],"--sanitize")==0 && !native.sanitize) native.sanitize=true;
        else if (native_mode && strcmp(argv[i],"--opt")==0 && !optimization_seen && has_value &&
                 (strcmp(argv[i+1],"0")==0 || strcmp(argv[i+1],"1")==0)) {
            native.optimization=strcmp(argv[++i],"1")==0 ? TF_CORE_OPT_LEVEL_1 : TF_CORE_OPT_LEVEL_0;
            optimization_seen=true;
        }
        else return driver_error("unknown, duplicate or incomplete option; use --help",2);
    }
    if (!extension(argv[2])) return driver_error("source file extension must be exactly .tfd",1);
    if (build_mode && native.output==NULL) return driver_error("build requires -o EXE",2);
    if (check_mode || plan_mode || core_mode || run_mode || native_mode)
        return check_source(argv[2],root,diagnostic_format,build_mode ? BUILD_NATIVE : emit_mode ? EMIT_C :
                            run_mode ? EXECUTE_RUN : core_mode ? INSPECT_CORE :
                            plan_mode ? INSPECT_PLAN : INSPECT_CHECK,dump_format == TF_TOKEN_DUMP_JSON,input,&native,trace_path);
    if (tf_source_manager_create(&manager,NULL) != TF_OK || tf_diagnostic_bag_create(&bag,100,NULL) != TF_OK) {
        failure = "cannot allocate compiler session"; goto cleanup;
    }
    status = tf_source_manager_load(manager,argv[2],&entry);
    if (status == TF_HOST_ERROR) { failure = "cannot load source (read/path capability/allocation failure)"; goto cleanup; }
    if (status == TF_SOURCE_ERROR) {
        if (tf_diagnostic_bag_source(bag,entry->source) != TF_OK) { failure = "cannot build source diagnostics"; goto cleanup; }
        code = 1;
    } else {
        status = tf_lex_trace(&lex,entry->source,100,NULL,trace_dfa ? stderr : NULL);
        if (trace_dfa && fflush(stderr) != 0) {
            failure = "cannot flush DFA trace"; goto cleanup;
        }
        if (status == TF_HOST_ERROR || (!ast_mode && tf_diagnostic_bag_lexer(bag,&lex) != TF_OK)) {
            failure = "cannot build lexical result or diagnostics"; goto cleanup;
        }
        code = status == TF_LEX_ERROR ? 1 : 0;
        if (ast_mode) {
            if (tf_parse(&parsed,&lex,NULL,NULL) != TF_OK) {
                failure = "cannot build syntax result (allocation/nesting budget failure)"; goto cleanup;
            }
            code = tf_diagnostic_bag_has_errors(tf_parse_diagnostics(parsed)) ? 1 : 0;
        }
    }
    if (directory != NULL && tf_report_publish(entry->source->valid ? &lex : NULL,entry->source,directory) != TF_OK) {
        code = 2; failure = "cannot publish Symbol Table.txt";
    }
    if (classroom_dir != NULL && tf_report_publish_classroom(entry->source->valid ? &lex : NULL,entry->source,classroom_dir) != TF_OK) {
        code = 2; failure = "cannot publish classroom Symbol Table.txt";
    }
    if (parser_input != NULL && tf_symbol_table_publish(entry->source,entry->source->valid ? &lex : NULL,100,parser_input) != TF_OK) {
        code = 2; failure = "cannot publish lossless parser symbol table";
    }
    if (ast_mode) {
        if (parsed != NULL) {
            status = tree_mode
                ? tf_visual_ast_tree_write(stdout, tf_parse_ast(parsed), code == 1)
                : tf_ast_dump_write(stdout, tf_parse_ast(parsed), code == 1, dump_format == TF_TOKEN_DUMP_JSON);
        } else {
            const char *empty_msg = tree_mode
                ? "AST Visual Tree (root=null, has_errors=true, nodes=0)\n"
                : (dump_format == TF_TOKEN_DUMP_JSON
                    ? "{\"schema_version\":1,\"root\":null,\"has_errors\":true,\"nodes\":[]}\n"
                    : "AST root=null has_errors=true nodes=0\n");
            status = fputs(empty_msg, stdout) == EOF ? TF_HOST_ERROR : TF_OK;
        }
    } else status = tf_token_dump_write(stdout,entry->source,entry->source->valid ? &lex : NULL,dump_format);
    if (status != TF_OK ||
        fflush(stdout) != 0) { code = 2; failure = ast_mode ? "cannot write AST output" : "cannot write token output"; }
    shown = parsed != NULL ? tf_parse_diagnostics(parsed) : bag;
    if (tf_diagnostic_bag_write(stderr,shown,diagnostic_format,TF_DIAG_COLOR_NEVER) != TF_OK ||
        fflush(stderr) != 0) { code = 2; failure = "cannot write diagnostics"; }
cleanup:
    tf_parse_destroy(parsed); tf_lex_destroy(&lex); tf_diagnostic_bag_destroy(bag); tf_source_manager_destroy(manager);
    if (failure != NULL) return driver_error(failure,2);
    return code;
}
