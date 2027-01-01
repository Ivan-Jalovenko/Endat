#ifndef ENDAT_TRANSPORT_H
#define ENDAT_TRANSPORT_H

#include "endat_pack.h"

typedef enum {
    ENDAT_AI_DISABLE   = -1,
    ENDAT_AI_NO_CHANGE =  0,
    ENDAT_AI_ENABLE    =  1
} endat_ai_control_e;

typedef struct {
    bool add_info1_enabled;
    bool add_info2_enabled;
    uint16_t add_info1_mrs;
    uint16_t add_info2_mrs;
} endat_ai_config_t;

struct endat_transport {
    endat_cmd_e command;
    endat_device_frame_t intended_request; /* Original command and operands from pack. */

    uint32_t tx_command;
    uint32_t tx_supplement;

    uint64_t rx_response;
    uint32_t rx_add_info1;
    uint32_t rx_add_info2;

    uint16_t tx_command_nbits;
    uint16_t tx_supplement_nbits;
    uint16_t rx_response_nbits;
    uint16_t rx_expected_nbits; /* Planned response length, including the start bit. */
    uint16_t rx_add_info1_nbits;
    uint16_t rx_add_info2_nbits;

    endat_ai_control_e add_info1_control;
    endat_ai_control_e add_info2_control;

    bool add_info1_present;
    bool add_info2_present;
    bool add_info1_expected;
    bool add_info2_expected;
    bool transfer_attempted; /* Standalone codec fixtures do not use the transport. */
    bool transaction_complete; /* All required wire phases finished and were validated. */
};

/* Protocol layout shared by the independent master and encoder. */
bool endat_is_position_22(endat_cmd_e command);
bool endat_is_parameter_22(endat_cmd_e command);
uint16_t endat_supplement_nbits(endat_cmd_e command);
/* Returns 0 for parameter memory, 1/2 for AI channels, and -1 for unsupported AI MRS. */
int endat_mrs_channel(uint16_t mrs);
void endat_apply_ai_selection(endat_ai_config_t *config, uint16_t mrs, int channel);

/* Exchange one packed request using the initialized Linux simulation. */
endat_status_e endat_transfer(endat_transport_t *transport);

#endif
