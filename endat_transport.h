#ifndef ENDAT_TRANSPORT_H
#define ENDAT_TRANSPORT_H

#include "endat_pack.h"

#ifndef ENDAT_MAX_START_CLOCKS
#define ENDAT_MAX_START_CLOCKS 100U
#endif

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

typedef struct {
    bool needs_restart;
    uint16_t range;
    bool busy_observed;
    bool busy;
    bool busy_current;
} endat_transport_state_t;

typedef struct {
    uint64_t response;
    uint32_t add_info1;
    uint32_t add_info2;
    uint16_t response_nbits;
    uint16_t add_info1_nbits;
    uint16_t add_info2_nbits;
    bool add_info1_present;
    bool add_info2_present;
    bool add_info1_expected;
    bool add_info2_expected;
    bool transfer_attempted; /* Standalone codec fixtures do not use the transport. */
    bool transaction_complete;
    unsigned int initial_clocks;
    unsigned int turnaround_clocks;
    unsigned int start_wait_clocks; /* Only polls before the captured start bit. */
    unsigned int command_bits_sent;
    unsigned int supplement_bits_sent;
    unsigned int other_clocks; /* Completed cycles rejected during capture. */
} endat_rx_t;

struct endat_transport {
    endat_cmd_e command;
    endat_device_frame_t intended_request; /* Original command and operands from pack. */

    uint32_t tx_command;
    uint32_t tx_supplement;

    uint16_t tx_command_nbits;
    uint16_t tx_supplement_nbits;
    uint16_t rx_expected_nbits; /* Planned response length, including the start bit. */

    endat_ai_control_e add_info1_control;
    endat_ai_control_e add_info2_control;

    endat_rx_t rx;
};

/* Protocol layout shared by the independent master and encoder. */
bool endat_is_position_22(endat_cmd_e command);
bool endat_is_parameter_22(endat_cmd_e command);
uint16_t endat_supplement_nbits(endat_cmd_e command);
endat_status_e endat_command_lengths(endat_cmd_e command, uint16_t *tx_bits, uint16_t *rx_bits);
/* Returns 0 for parameter memory, 1/2 for AI channels, and -1 for unsupported AI MRS. */
int endat_mrs_channel(uint16_t mrs);
void endat_apply_ai_selection(endat_ai_config_t *config, uint16_t mrs, int channel);

/* Exchange one packed request using the I/O backend selected at build time. */
endat_status_e endat_transfer(endat_transport_t *transport);
void endat_transport_reset(void);
endat_transport_state_t endat_transport_state(void);
endat_ai_config_t endat_transport_ai_config(void);

#endif
