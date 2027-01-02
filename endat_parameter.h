#ifndef ENDAT_PARAMETER_H
#define ENDAT_PARAMETER_H

#include "endat_transport.h"

/* Snapshot of the most recently accepted EnDat 2.2 parameter operation. */
typedef struct {
    endat_status_e status;
    endat_cmd_e command;
    uint16_t range;
    uint16_t address;
    uint16_t expected_value;
    uint16_t received_value;
    bool lsb_received;
    bool msb_received;
    unsigned int replies_left;
} endat_pending_parameter_t;

/* Application entry point. Tracks acknowledgements across calls, but still
 * executes at most one requested exchange each time.
 */
endat_status_e endat_parameter_transfer(endat_transport_t *transport);
endat_pending_parameter_t endat_parameter_result(void);
void endat_parameter_reset(void);

#endif
