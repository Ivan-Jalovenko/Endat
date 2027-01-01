#ifndef ENDAT_SIMULATION_H
#define ENDAT_SIMULATION_H

#include "endat_transport.h"

#include <semaphore.h>
#include <sys/types.h>

typedef struct {
    /* Master writes in TX direction. Encoder writes DATA and reply_valid in RX. */
    bool data;
    bool master_transmitting;
    bool reply_valid;
    bool phase_error; /* Encoder could not perform the requested line operation. */
    bool command_ready; /* Encoder is at a proven boundary between requests. */
    bool defer_selection_on_busy; /* Master permits aborting an ordinary 0x09 selection. */
    /* Master authorizes one operation; encoder acknowledges its completion. */
    sem_t encoder_step;
    sem_t step_complete;
    bool shutdown; /* Written by master before waking the encoder for shutdown. */
} endat_shared_t;

typedef enum {
    ENDAT_POSITION_RANDOM,
    ENDAT_POSITION_MINIMUM,
    ENDAT_POSITION_MAXIMUM
} endat_sim_position_e;

typedef enum {
    ENDAT_SIM_NO_FAULT,
    ENDAT_SIM_ACK_WRONG_ADDRESS,
    ENDAT_SIM_ACK_WRONG_VALUE,
    ENDAT_SIM_ACK_OMIT,
    ENDAT_SIM_POSITION_BAD_CRC
} endat_sim_fault_e;

typedef struct {
    bool quiet;
    bool manual_step;
    uint32_t seed;
    endat_sim_position_e position;
    unsigned int initial_busy_replies; /* Optional BUSY fixtures once AI is enabled. */
    endat_sim_fault_e fault;
    unsigned int interrupt_at_clock; /* Test-only failure before this transaction clock. */
} endat_sim_options_t;

/* Snapshot of the most recently accepted EnDat 2.2 parameter operation. */
typedef struct {
    endat_status_e status; /* Pending, confirmed (OK), or the terminal error. */
    endat_cmd_e command;
    uint16_t range;
    uint16_t address;
    uint16_t expected_value; /* Relevant to writes only. */
    uint16_t received_value; /* Reassembled from validated acknowledgement bytes. */
    bool lsb_received;
    bool msb_received;
    unsigned int replies_left; /* Bounded budget of subsequent EnDat 2.2 replies. */
} endat_pending_parameter_t;

typedef struct {
    bool active;
    bool needs_restart;
    bool trace;
    bool manual_step;
    uint16_t range;
    bool busy_observed;
    bool busy;
    bool busy_current;
} endat_sim_state_t;

/* Start one session in the master process. Return the child PID, or -1 on error. */
pid_t endat_sim_start(endat_sim_options_t options);
int endat_sim_stop(void);
unsigned int endat_sim_clock_count(void);
unsigned int endat_sim_recovery_clock_count(void);
endat_ai_config_t endat_sim_ai_config(void);
endat_pending_parameter_t endat_sim_parameter_result(void);
endat_sim_state_t endat_sim_state(void);
void endat_sim_set_trace(bool enabled);
void endat_sim_set_step(bool enabled);
void endat_sim_interrupt(void); /* Only sets a signal-safe flag. */

int endat_encoder_run(endat_shared_t *shared, endat_sim_options_t options);

#endif
