#include "cli.h"
#include "simulation.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile sig_atomic_t stop_requested;

static void stop_on_interrupt(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
    endat_sim_interrupt();
}

int main(int argc, char **argv)
{
    endat_sim_options_t options = {.quiet = true, .seed = 1U, .position = ENDAT_POSITION_RANDOM};
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--quiet") == 0) {
            options.quiet = true;
        } else if (strcmp(argv[i], "--trace") == 0) {
            options.quiet = false;
        } else if (strcmp(argv[i], "--step") == 0) {
            options.manual_step = true;
        } else if (strcmp(argv[i], "--no-start") == 0) {
            options.suppress_start = true;
        } else if (strcmp(argv[i], "--response-delay") == 0 && i + 1 < argc) {
            const char *value = argv[++i];
            char *end;
            errno = 0;
            unsigned long delay = strtoul(value, &end, 10);
            if (*value < '0' || *value > '9' || *end != '\0' ||
                errno == ERANGE || delay > UINT16_MAX) {
                fputs("Response delay must be an integer from 0 to 65535.\n", stderr);
                return EXIT_FAILURE;
            }
            options.response_delay_clocks = (uint16_t)delay;
        } else {
            fprintf(stderr, "Usage: %s [--quiet|--trace] [--step] [--response-delay N] [--no-start]\n", argv[0]);
            return EXIT_FAILURE;
        }
    }

    struct sigaction action = {0};
    action.sa_handler = stop_on_interrupt;
    if (sigemptyset(&action.sa_mask) == -1 || sigaction(SIGINT, &action, NULL) == -1) {
        perror("SIGINT setup");
        return EXIT_FAILURE;
    }
    if (endat_sim_start(options) == -1) {
        perror("endat_sim_start");
        return EXIT_FAILURE;
    }

    puts("EnDat Master Simulator");
    puts("Protocol support: EnDat 2.1 / EnDat 2.2\nSynchronization: POSIX semaphores");
    printf("Position bits: %u (%u single-turn, %u multiturn)\n",
           ENDAT_POSITION_BITS, ENDAT_SINGLE_TURN_BITS, ENDAT_MULTI_TURN_BITS);
    printf("Encoder process: READY\nAI1: DISABLED\nAI2: DISABLED\nTrace: %s\nManual stepping: %s\n",
           options.quiet ? "OFF" : "ON", options.manual_step ? "ON" : "OFF");
    puts("Type 'help' to display available commands.");
    endat_cli_run(&stop_requested);

    int stopped = endat_sim_stop();
    puts("");
    if (stopped != 0) {
        puts("Encoder shutdown required recovery or reported an error.");
    }
    return stop_requested ? 130 : stopped == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
