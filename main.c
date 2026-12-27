#include "simulation.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool exchange(const char *name, endat_device_frame_t command)
{
    endat_packet_t packet = {.cmd = command};
    endat_transport_t transport;
    endat_status_e status = endat_pack(&packet, &transport);
    if (status != ENDAT_OK) {
        fprintf(stderr, "%s pack failed (%d)\n", name, status);
        return false;
    }

    printf("\n%s  TX %u bits  RX expected %u bits\n", name,
           (unsigned int)transport.tx_command_nbits, (unsigned int)transport.rx_expected_nbits);
    status = endat_transfer(&transport);
    if (status != ENDAT_OK) {
        fprintf(stderr, "%s transfer failed (%d)\n", name, status);
        return false;
    }
    status = endat_unpack(&packet, &transport);
    printf("TX 0x%" PRIX32 "  RX 0x%" PRIX64 "  captured %u bits  clocks %u\n",
           transport.tx_command, transport.rx_response,
           (unsigned int)transport.rx_response_nbits, endat_sim_clock_count());
    if (status != ENDAT_OK) {
        fprintf(stderr, "%s unpack failed (%d)\n", name, status);
        return false;
    }
    if (packet.pos_present) {
        printf("Single-turn %" PRIu32 "  Multiturn %u  F1 %u  CRC 0x%02X\n",
               packet.pos.pos_one_revol, (unsigned int)packet.pos.rev_counter,
               (unsigned int)packet.pos.err_flag1, (unsigned int)packet.pos.crc);
    }
    if (packet.parameter_present) {
        printf("Address 0x%02X  Value 0x%04X  CRC 0x%02X\n",
               (unsigned int)packet.parameter.address, (unsigned int)packet.parameter.value,
               (unsigned int)packet.parameter.crc);
    }
    puts("Status ENDAT_OK");
    return true;
}

int main(int argc, char **argv)
{
    endat_sim_options_t options = {.seed = 1U, .position = ENDAT_POSITION_RANDOM};
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--quiet") == 0) {
            options.quiet = true;
        } else if (strcmp(argv[i], "--step") == 0) {
            options.manual_step = true;
        } else {
            fprintf(stderr, "Usage: %s [--quiet] [--step]\n", argv[0]);
            return EXIT_FAILURE;
        }
    }
    if (endat_sim_start(options) == -1) {
        perror("endat_sim_start");
        return EXIT_FAILURE;
    }
    puts("EnDat Linux Simulation");
    bool ok = exchange("ENDAT_CMD_TX_POSITION",
                       (endat_device_frame_t){ENDAT_CMD_TX_POSITION, 0U, 0U}) &&
              exchange("ENDAT_CMD_SELECT_MEMORY",
                       (endat_device_frame_t){ENDAT_CMD_SELECT_MEMORY, 0xA1U, 0U}) &&
              exchange("ENDAT_CMD_RX_PARAMETERS",
                       (endat_device_frame_t){ENDAT_CMD_RX_PARAMETERS, 0x96U, 0xABCDU}) &&
              exchange("ENDAT_CMD_TX_PARAMETERS",
                       (endat_device_frame_t){ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U});

    if (endat_sim_stop() == -1) {
        fputs("Encoder shutdown reported a failure.\n", stderr);
        return EXIT_FAILURE;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
