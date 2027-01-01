#ifndef ENDAT_CLI_H
#define ENDAT_CLI_H

#include "endat_pack.h"
#include <signal.h>

#define ENDAT_CLI_LINE_MAX 128U

typedef enum {
    ENDAT_CLI_EMPTY, ENDAT_CLI_PROTOCOL, ENDAT_CLI_HELP, ENDAT_CLI_STATUS,
    ENDAT_CLI_MRS, ENDAT_CLI_TRACE, ENDAT_CLI_STEP, ENDAT_CLI_PENDING, ENDAT_CLI_EXIT,
    ENDAT_CLI_INVALID
} endat_cli_kind_e;

typedef struct {
    endat_cli_kind_e kind;
    endat_device_frame_t frame;
    bool enabled;
    const char *name;
    const char *usage;
    const char *error;
} endat_cli_command_t;

endat_cli_command_t endat_cli_parse(const char *line);
const char *endat_status_string(endat_status_e status);
void endat_cli_run(const volatile sig_atomic_t *stop);

#endif
