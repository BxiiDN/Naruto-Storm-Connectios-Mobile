/* Driver uji: menjalankan EXE hasil rekompilasi lewat runtime (host x86-64 atau ARM64). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nscm_runtime.h"

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "pakai: %s game.exe folder_game folder_save [mod...]\n", argv[0]); return 2; }
    nscm_runtime_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.exe_path = argv[1];
    cfg.game_root = argv[2];
    cfg.save_dir = argv[3];
    cfg.mod_dirs = (const char* const*)(argv + 4);
    cfg.mod_count = argc - 4;
    nscm_runtime_result res;
    int r = nscm_runtime_run(&cfg, &res);
    fflush(stdout);
    if (r != 0 || !res.exited) { printf("[runtime error] %s\n", res.error); return 3; }
    printf("[exit %d]\n", res.exit_code);
    return 0;
}
