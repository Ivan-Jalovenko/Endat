#ifndef ENDAT_TRANSPORT_H
#define ENDAT_TRANSPORT_H

#include "endat_pack.h"

typedef enum {
    ENDAT_AI_DISABLE   = -1,
    ENDAT_AI_NO_CHANGE =  0,
    ENDAT_AI_ENABLE    =  1
} endat_ai_control_e;

struct endat_transport {
    endat_cmd_e command;

    uint32_t tx_command;
    uint32_t tx_supplement;

    uint64_t rx_response;
    uint32_t rx_add_info1;
    uint32_t rx_add_info2;

    uint16_t tx_command_nbits;
    uint16_t tx_supplement_nbits;
    uint16_t rx_response_nbits;
    uint16_t rx_expected_nbits; /* Planned response length, including the start bit. */

    endat_ai_control_e add_info1_control;
    endat_ai_control_e add_info2_control;

    bool add_info1_present;
    bool add_info2_present;
};

/* Exchange one packed request using the initialized Linux simulation. */
endat_status_e endat_transfer(endat_transport_t *transport);

#endif
