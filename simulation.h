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

typedef struct {
    bool quiet;
    bool manual_step;
    uint32_t seed;
    endat_sim_position_e position;
} endat_sim_options_t;

/* Start one session in the master process. Return the child PID, or -1 on error. */
pid_t endat_sim_start(endat_sim_options_t options);
int endat_sim_stop(void);
unsigned int endat_sim_clock_count(void);
endat_ai_config_t endat_sim_ai_config(void);

int endat_encoder_run(endat_shared_t *shared, endat_sim_options_t options);

#endif
