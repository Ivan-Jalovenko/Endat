#ifndef ENDAT_SIMULATION_H
#define ENDAT_SIMULATION_H

#include "endat_transport.h"

#include <semaphore.h>
#include <sys/types.h>

typedef struct {
    bool master_data;
    bool master_transmitting;
    bool master_bit_valid;
    bool encoder_data;
    bool encoder_transmitting;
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
    ENDAT_SIM_POSITION_BAD_CRC,
    ENDAT_SIM_RESPONSE_TRUNCATED
} endat_sim_fault_e;

typedef struct {
    bool quiet;
    bool manual_step;
    uint32_t seed;
    endat_sim_position_e position;
    unsigned int initial_busy_replies; /* Optional BUSY fixtures once AI is enabled. */
    endat_sim_fault_e fault;
    uint16_t response_delay_clocks;
    bool suppress_start;
    unsigned int interrupt_at_clock; /* Test-only failure before this transaction clock. */
} endat_sim_options_t;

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
endat_ai_config_t endat_sim_ai_config(void);
endat_sim_state_t endat_sim_state(void);
void endat_sim_set_trace(bool enabled);
void endat_sim_set_step(bool enabled);
void endat_sim_interrupt(void); /* Only sets a signal-safe flag. */

int endat_encoder_run(endat_shared_t *shared, endat_sim_options_t options);

#endif
