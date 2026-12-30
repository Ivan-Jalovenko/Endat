#include "simulation.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_ai(const char *channel, const endat_add_info_t *ai)
{
    printf("%s  WRN %u RM %u BUSY %u ID 0x%02X address/data 0x%02X data 0x%02X CRC 0x%02X OK\n",
           channel, (unsigned int)ai->wrn, (unsigned int)ai->rm, (unsigned int)ai->busy,
           (unsigned int)ai->info, (unsigned int)ai->adr_or_data, (unsigned int)ai->data,
           (unsigned int)ai->crc);
}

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
    if (status == ENDAT_OK) {
        status = endat_unpack(&packet, &transport);
    }
    printf("Command 0x%" PRIX32 " (%u bits)  Supplement 0x%" PRIX32 " (%u bits)\n",
           transport.tx_command, (unsigned int)transport.tx_command_nbits,
           transport.tx_supplement, (unsigned int)transport.tx_supplement_nbits);
    printf("Main 0x%" PRIX64 " (%u bits)  AI2 0x%" PRIX32 " (%u bits)  AI1 0x%" PRIX32
           " (%u bits)  clocks %u\n", transport.rx_response,
           (unsigned int)transport.rx_response_nbits, transport.rx_add_info2,
           (unsigned int)transport.rx_add_info2_nbits, transport.rx_add_info1,
           (unsigned int)transport.rx_add_info1_nbits, endat_sim_clock_count());
    if (status != ENDAT_OK) {
        fprintf(stderr, "%s failed (%d)\n", name, status);
        return false;
    }
    endat_ai_config_t ai = endat_sim_ai_config();
    printf("Next AI1 %s (MRS 0x%02X), AI2 %s (MRS 0x%02X)\n",
           ai.add_info1_enabled ? "on" : "off", (unsigned int)ai.add_info1_mrs,
           ai.add_info2_enabled ? "on" : "off", (unsigned int)ai.add_info2_mrs);
    if (packet.pos_present) {
        printf("Single-turn %" PRIu32 "  Multiturn %u  F1 error %u  F2 error %u  CRC 0x%02X OK\n",
               packet.pos.pos_one_revol, (unsigned int)packet.pos.rev_counter,
               (unsigned int)packet.pos.err_flag1, (unsigned int)packet.pos.err_flag2,
               (unsigned int)packet.pos.crc);
    }
    if (packet.parameter_present) {
        printf("Address 0x%02X  Value 0x%04X  CRC 0x%02X OK\n",
               (unsigned int)packet.parameter.address, (unsigned int)packet.parameter.value,
               (unsigned int)packet.parameter.crc);
    } else if (command.command == ENDAT_CMD_SELECT_MEMORY) {
        printf("MRS 0x%02X acknowledged, CRC OK\n", (unsigned int)command.mrs_or_adr);
    }
    if (packet.add_info2_present) {
        print_ai("AI2", &packet.add_info2);
    }
    if (packet.add_info1_present) {
        print_ai("AI1", &packet.add_info1);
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
                       (endat_device_frame_t){ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U}) &&
              exchange("ENDAT_CMD_TX_POSITION_SELECT_MEMORY / AI1 memory LSB",
                       (endat_device_frame_t){ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x45U, 0U}) &&
              exchange("ENDAT_CMD_TX_POSITION_SELECT_MEMORY / AI2 NOP",
                       (endat_device_frame_t){ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x50U, 0U}) &&
              exchange("ENDAT_CMD_TX_POSITION_RX_PARAMETERS",
                       (endat_device_frame_t){ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x96U, 0x4321U}) &&
              exchange("ENDAT_CMD_TX_POSITION_TX_PARAMETERS",
                       (endat_device_frame_t){ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 0x96U, 0U}) &&
              exchange("ENDAT_CMD_TX_POSITION_WITH_INFO",
                       (endat_device_frame_t){ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U});

    if (endat_sim_stop() == -1) {
        fputs("Encoder shutdown reported a failure.\n", stderr);
        return EXIT_FAILURE;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
