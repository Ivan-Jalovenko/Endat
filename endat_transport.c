#include "simulation.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* The public transfer API uses one active session in the master process. */
static endat_shared_t *shared;
static pid_t encoder_pid;
static endat_sim_options_t settings;
static unsigned int clock_count;
static unsigned int recovery_clock_count;
static volatile sig_atomic_t interrupted;
static bool session_failed;
static endat_ai_config_t active_ai;
static uint16_t selected_range;
static bool last_busy;
static bool busy_observed;
static bool busy_current;
static endat_pending_parameter_t pending_parameter = {.status = ENDAT_ERR_INCOMPLETE_CMD};

#define ENDAT_ACK_REPLY_LIMIT  16U
#define ENDAT_BUSY_POLL_LIMIT  4U

static endat_status_e transfer_once(endat_transport_t *transport, bool allow_busy_recovery);

static void reset_session_state(void)
{
    active_ai = (endat_ai_config_t){0};
    selected_range = 0U;
    last_busy = false;
    busy_observed = false;
    busy_current = false;
    pending_parameter = (endat_pending_parameter_t){.status = ENDAT_ERR_INCOMPLETE_CMD};
}

pid_t endat_sim_start(endat_sim_options_t options)
{
    if (shared != NULL) {
        errno = EBUSY;
        return -1;
    }

    char name[64];
    (void)snprintf(name, sizeof(name), "/endat-sim-%ld", (long)getpid());
    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd == -1) {
        return -1;
    }
    /* The open descriptor keeps the object alive. Removing its name now
       avoids persistent objects if either process exits unexpectedly. */
    if (shm_unlink(name) == -1 || ftruncate(fd, (off_t)sizeof(*shared)) == -1) {
        int saved_errno = errno;
        (void)close(fd);
        errno = saved_errno;
        return -1;
    }
    void *mapping = mmap(NULL, sizeof(*shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    int saved_errno = errno;
    (void)close(fd);
    if (mapping == MAP_FAILED) {
        errno = saved_errno;
        return -1;
    }
    shared = mapping;
    shared->data = false;
    shared->master_transmitting = false;
    shared->reply_valid = false;
    shared->phase_error = false;
    shared->command_ready = true;
    shared->defer_selection_on_busy = false;
    shared->shutdown = false;
    if (sem_init(&shared->encoder_step, 1, 0) == -1) {
        goto unmap;
    }
    if (sem_init(&shared->step_complete, 1, 0) == -1) {
        goto destroy_encoder_step;
    }

    encoder_pid = fork();
    if (encoder_pid == 0) {
        _exit(endat_encoder_run(shared, options));
    }
    if (encoder_pid > 0) {
        settings = options;
        clock_count = 0U;
        recovery_clock_count = 0U;
        session_failed = false;
        reset_session_state();
        return encoder_pid;
    }

    saved_errno = errno;
    (void)sem_destroy(&shared->step_complete);
    errno = saved_errno;
destroy_encoder_step:
    saved_errno = errno;
    (void)sem_destroy(&shared->encoder_step);
    errno = saved_errno;
unmap:
    saved_errno = errno;
    (void)munmap(shared, sizeof(*shared));
    shared = NULL;
    errno = saved_errno;
    return -1;
}

int endat_sim_stop(void)
{
    if (shared == NULL) {
        return 0;
    }

    int result = 0;
    if (!session_failed) {
        shared->shutdown = true;
        if (sem_post(&shared->encoder_step) == -1) {
            session_failed = true;
        }
    }
    if (session_failed) {
        /* A failed handshake may have left the child in an unknown phase. */
        (void)kill(encoder_pid, SIGKILL);
        result = -1;
    }

    int status = 0;
    pid_t waited;
    /* A stopped or stalled child cannot hold up an interactive shutdown. */
    const struct timespec pause = {.tv_nsec = 10000000L};
    for (unsigned int attempt = 0U; !session_failed && attempt < 100U; ++attempt) {
        waited = waitpid(encoder_pid, &status, WNOHANG);
        if (waited > 0) {
            goto reaped;
        }
        if (waited < 0 && errno != EINTR) {
            goto reaped;
        }
        (void)nanosleep(&pause, NULL);
    }
    if (!session_failed) {
        (void)kill(encoder_pid, SIGKILL);
        result = -1;
    }
    do {
        waited = waitpid(encoder_pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
reaped:
    if (waited == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        result = -1;
    }

    if (sem_destroy(&shared->encoder_step) == -1) {
        result = -1;
    }
    if (sem_destroy(&shared->step_complete) == -1) {
        result = -1;
    }
    if (munmap(shared, sizeof(*shared)) == -1) {
        result = -1;
    }
    shared = NULL;
    reset_session_state();
    return result;
}

unsigned int endat_sim_clock_count(void)
{
    return clock_count;
}

unsigned int endat_sim_recovery_clock_count(void)
{
    return recovery_clock_count;
}

endat_sim_state_t endat_sim_state(void)
{
    return (endat_sim_state_t){
        .active = shared != NULL && !session_failed, .needs_restart = shared != NULL && session_failed,
        .trace = !settings.quiet, .manual_step = settings.manual_step, .range = selected_range,
        .busy_observed = busy_observed, .busy = last_busy,
        .busy_current = busy_current && (active_ai.add_info1_enabled || active_ai.add_info2_enabled)
    };
}

void endat_sim_set_trace(bool enabled) { settings.quiet = !enabled; }
void endat_sim_set_step(bool enabled) { settings.manual_step = enabled; }
void endat_sim_interrupt(void) { interrupted = 1; }

endat_ai_config_t endat_sim_ai_config(void)
{
    return active_ai;
}

endat_pending_parameter_t endat_sim_parameter_result(void)
{
    return pending_parameter;
}

static int step_encoder(void)
{
    if (interrupted || settings.interrupt_at_clock == clock_count + 1U) {
        errno = ECANCELED;
        return -1;
    }
    if (settings.manual_step) {
        for (;;) {
            fputs("Press Enter for the next clock. ", stdout);
            fflush(stdout);
            int input = getchar();
            if (input == '\r') input = getchar();
            if (input == '\n' && !interrupted) break;
            while (input != '\n' && input != EOF && !interrupted) input = getchar();
            if (input == EOF || interrupted) {
                errno = ECANCELED;
                return -1;
            }
        }
    }

    /* This deadline protects the host process. It is not a simulated clock. */
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline) == -1) {
        return -1;
    }
    deadline.tv_sec += 1;
    if (sem_post(&shared->encoder_step) == -1) {
        return -1;
    }
    int result;
    do {
        result = sem_timedwait(&shared->step_complete, &deadline);
    } while (result == -1 && errno == EINTR && !interrupted);
    if (result == 0) {
        ++clock_count;
    }
    return result;
}

static endat_status_e validate_lengths(const endat_transport_t *transport)
{
    unsigned int tx_bits;
    unsigned int rx_bits;
    switch (transport->command) {
    case ENDAT_CMD_TX_POSITION:
        tx_bits = ENDAT_COMMAND_BITS;
        rx_bits = ENDAT_POSITION_REPLY_BITS;
        break;
    case ENDAT_CMD_TX_POSITION_WITH_INFO:
    case ENDAT_CMD_TX_POSITION_SELECT_MEMORY:
    case ENDAT_CMD_TX_POSITION_RX_PARAMETERS:
    case ENDAT_CMD_TX_POSITION_TX_PARAMETERS:
        tx_bits = ENDAT_COMMAND_BITS;
        rx_bits = ENDAT_POSITION_22_REPLY_BITS;
        break;
    case ENDAT_CMD_SELECT_MEMORY:
    case ENDAT_CMD_RX_PARAMETERS:
    case ENDAT_CMD_TX_PARAMETERS:
        tx_bits = ENDAT_COMMAND_BITS + ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS;
        rx_bits = ENDAT_PARAMETER_REPLY_BITS;
        break;
    default:
        return ENDAT_ERR_UNSUPPORTED_CMD;
    }
    if (transport->tx_command_nbits != tx_bits || transport->rx_expected_nbits != rx_bits) {
        return ENDAT_ERR_INVALID_LENGTH;
    }
    if (transport->tx_command >> (tx_bits - ENDAT_COMMAND_BITS) !=
        (uint32_t)transport->command || transport->intended_request.command != transport->command) {
        return ENDAT_ERR_INVALID_ARGUMENT;
    }
    uint16_t supplement_bits = endat_supplement_nbits(transport->command);
    uint32_t expected_supplement = 0U;
    endat_device_frame_t intended = transport->intended_request;
    if (supplement_bits != 0U) {
        if (intended.mrs_or_adr >= (1U << ENDAT_ADDRESS_BITS)) {
            return ENDAT_ERR_INVALID_SUPPLEMENT;
        }
        expected_supplement = intended.mrs_or_adr;
        if (intended.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS) {
            expected_supplement = (expected_supplement << ENDAT_PARAMETER_BITS) | intended.param;
        }
        expected_supplement |= UINT32_C(1) << (supplement_bits - 1U);
    } else if (tx_bits > ENDAT_COMMAND_BITS) {
        uint32_t payload_mask = (UINT32_C(1) << (ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS)) - 1U;
        uint32_t expected_payload = (uint32_t)intended.mrs_or_adr << ENDAT_PARAMETER_BITS;
        if (intended.command == ENDAT_CMD_RX_PARAMETERS) {
            expected_payload |= intended.param;
        }
        if ((transport->tx_command & payload_mask) != expected_payload) {
            return ENDAT_ERR_INVALID_ARGUMENT;
        }
    }
    if (transport->tx_supplement_nbits != supplement_bits ||
        transport->tx_supplement != expected_supplement) {
        return ENDAT_ERR_INVALID_SUPPLEMENT;
    }
    return ENDAT_OK;
}

static void log_bit(const char *transmitter, const char *phase)
{
    if (!settings.quiet) {
        printf("%5u   %-11s %-12s %u\n", clock_count, transmitter, phase,
               (unsigned int)shared->data);
    }
}

static endat_status_e transmit_bits(uint32_t field, uint16_t width, const char *phase)
{
    shared->master_transmitting = true;
    for (unsigned int i = width; i > 0U; --i) {
        shared->data = ((field >> (i - 1U)) & 1U) != 0U;
        if (step_encoder() == -1) {
            return ENDAT_ERR_TRANSPORT;
        }
        log_bit("MASTER", phase);
        if (shared->phase_error) {
            return ENDAT_ERR_PHASE;
        }
    }
    return ENDAT_OK;
}

static endat_status_e receive_bits(uint64_t *field, uint16_t *captured, uint16_t width,
                                   const char *phase, endat_status_e length_error)
{
    shared->master_transmitting = false;
    for (unsigned int i = 0U; i < width; ++i) {
        if (step_encoder() == -1) {
            return ENDAT_ERR_TRANSPORT;
        }
        if (shared->phase_error) {
            return ENDAT_ERR_PHASE;
        }
        if (!shared->reply_valid) {
            return length_error;
        }
        *field = (*field << 1U) | (shared->data ? 1U : 0U);
        ++*captured;
        log_bit("ENCODER", phase);
    }
    return ENDAT_OK;
}

static endat_status_e receive_ai(uint32_t *field, uint16_t *captured, bool *present,
                                 const char *phase)
{
    uint64_t bits = 0U;
    endat_status_e status = receive_bits(&bits, captured, ENDAT_AI_BLOCK_BITS,
                                         phase, ENDAT_ERR_AI_LENGTH);
    *field = (uint32_t)bits; /* At most 30 bits were captured. */
    *present = status == ENDAT_OK;
    return status;
}

static endat_status_e spend_ack_reply(void)
{
    if (pending_parameter.status == ENDAT_ERR_ACK_PENDING &&
        --pending_parameter.replies_left == 0U) {
        pending_parameter.status = ENDAT_ERR_ACK_MISSING;
        return ENDAT_ERR_ACK_MISSING;
    }
    return ENDAT_OK;
}

static endat_status_e observe_parameter_ack(const endat_packet_t *reply, bool busy)
{
    endat_pending_parameter_t *pending = &pending_parameter;
    if (pending->status != ENDAT_ERR_ACK_PENDING) {
        return ENDAT_OK;
    }

    const endat_add_info_t *ai = &reply->add_info1;
    if (!busy && reply->add_info1_present && (ai->info == 5U || ai->info == 6U)) {
        bool msb = ai->info == 6U;
        unsigned int shift = msb ? 8U : 0U;
        bool previously_received = msb ? pending->msb_received : pending->lsb_received;
        uint16_t expected = pending->command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS ?
                            pending->expected_value : pending->received_value;
        bool compare_value = pending->command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS ||
                             previously_received;
        if (selected_range != pending->range || ai->adr_or_data != pending->address ||
            (compare_value && ai->data != ((expected >> shift) & 0xFFU))) {
            pending->status = ENDAT_ERR_ACK_MISMATCH;
            return pending->status;
        }
        pending->received_value |= (uint16_t)(ai->data << shift);
        if (msb) {
            pending->msb_received = true;
        } else {
            pending->lsb_received = true;
        }
        if (pending->lsb_received && pending->msb_received) {
            pending->status = ENDAT_OK;
            return ENDAT_OK;
        }
    }

    return spend_ack_reply();
}

static endat_status_e busy_probe(endat_cmd_e command, uint16_t mrs, unsigned int *clocks)
{
    endat_packet_t packet = {.cmd = {command, mrs, 0U}};
    endat_transport_t request;
    endat_status_e status = endat_pack(&packet, &request);
    if (status == ENDAT_OK) {
        status = transfer_once(&request, false);
        *clocks += clock_count;
    }
    return status;
}

static endat_status_e recover_busy_observation(void)
{
    unsigned int clocks = 0U;
    endat_status_e status = busy_probe(ENDAT_CMD_TX_POSITION_SELECT_MEMORY, ENDAT_MRS_AI1_NOP, &clocks);
    if (status == ENDAT_OK) {
        for (unsigned int i = 0U; i < ENDAT_BUSY_POLL_LIMIT && last_busy; ++i) {
            status = busy_probe(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, &clocks);
            if (status != ENDAT_OK) {
                break;
            }
        }
        if (status == ENDAT_OK && last_busy) {
            status = ENDAT_ERR_BUSY;
        }
    }
    if (!session_failed && active_ai.add_info1_enabled) {
        endat_status_e restored = busy_probe(ENDAT_CMD_TX_POSITION_SELECT_MEMORY,
                                            ENDAT_MRS_AI1_NO_MORE, &clocks);
        if (restored != ENDAT_OK) {
            status = restored;
        }
    }
    recovery_clock_count = clocks;
    clock_count = 0U;
    return status;
}

endat_status_e endat_transfer(endat_transport_t *transport)
{
    recovery_clock_count = 0U;
    return transfer_once(transport, true);
}

static endat_status_e transfer_once(endat_transport_t *transport, bool allow_busy_recovery)
{
    if (transport == NULL) {
        return ENDAT_ERR_NULL_PTR;
    }
    transport->transfer_attempted = true;
    transport->transaction_complete = false;
    transport->rx_response = 0U;
    transport->rx_response_nbits = 0U;
    transport->rx_add_info1 = 0U;
    transport->rx_add_info2 = 0U;
    transport->rx_add_info1_nbits = 0U;
    transport->rx_add_info2_nbits = 0U;
    transport->add_info1_present = false;
    transport->add_info2_present = false;
    transport->add_info1_expected = false;
    transport->add_info2_expected = false;
    clock_count = 0U;
    endat_status_e status = validate_lengths(transport);
    if (status != ENDAT_OK) {
        return status;
    }
    if (shared == NULL || session_failed) {
        return ENDAT_ERR_TRANSPORT;
    }

    endat_ai_config_t next_ai = active_ai;
    bool select_range = transport->command == ENDAT_CMD_SELECT_MEMORY;
    bool parameter22 = endat_is_parameter_22(transport->command);
    bool parameter21 = transport->command == ENDAT_CMD_RX_PARAMETERS ||
                       transport->command == ENDAT_CMD_TX_PARAMETERS;
    if (transport->command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY) {
        uint16_t mrs = (uint16_t)(transport->tx_supplement & 0xFFU);
        int channel = endat_mrs_channel(mrs);
        if (channel < 0) {
            return ENDAT_ERR_UNSUPPORTED_MRS;
        }
        select_range = channel == 0;
        endat_apply_ai_selection(&next_ai, mrs, channel);
    }
    if (pending_parameter.status == ENDAT_ERR_ACK_PENDING &&
        (parameter21 || parameter22 || select_range)) {
        return ENDAT_ERR_ACK_PENDING;
    }
    if (last_busy && (parameter21 || parameter22 || select_range)) {
        if (!allow_busy_recovery || active_ai.add_info1_enabled || active_ai.add_info2_enabled) {
            return ENDAT_ERR_BUSY;
        }
        status = recover_busy_observation();
        if (status != ENDAT_OK || last_busy) {
            return status != ENDAT_OK ? status : ENDAT_ERR_BUSY;
        }
        next_ai = active_ai;
    }
    busy_current = false;
    shared->defer_selection_on_busy = select_range &&
                                      transport->command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY;
    bool version22 = endat_is_position_22(transport->command);
    transport->add_info1_expected = version22 && active_ai.add_info1_enabled;
    transport->add_info2_expected = version22 && active_ai.add_info2_enabled;
    if (!settings.quiet) {
        puts("CLOCK   TRANSMITTER PHASE        DATA");
    }
    status = transmit_bits(transport->tx_command, transport->tx_command_nbits, "COMMAND");
    if (status != ENDAT_OK) {
        goto failed;
    }
    /* The next logical clock belongs to the encoder and carries the start bit. */
    const char *main_phase = version22 || transport->command == ENDAT_CMD_TX_POSITION ?
                             "POSITION" : "PARAMETER";
    status = receive_bits(&transport->rx_response, &transport->rx_response_nbits,
                          transport->rx_expected_nbits, main_phase, ENDAT_ERR_INVALID_LENGTH);
    if (status != ENDAT_OK) {
        goto failed;
    }
    if (transport->add_info2_expected) {
        status = receive_ai(&transport->rx_add_info2, &transport->rx_add_info2_nbits,
                            &transport->add_info2_present, "AI2");
        if (status != ENDAT_OK) {
            goto failed;
        }
    }
    if (transport->add_info1_expected) {
        status = receive_ai(&transport->rx_add_info1, &transport->rx_add_info1_nbits,
                            &transport->add_info1_present, "AI1");
        if (status != ENDAT_OK) {
            goto failed;
        }
    }
    /* Validate the captured response before marking the entire exchange complete. */
    endat_transport_t captured = *transport;
    captured.transfer_attempted = false;
    endat_packet_t reply = {.cmd = transport->intended_request};
    status = endat_unpack(&reply, &captured);
    if (status != ENDAT_OK) {
        bool position_only = transport->command == ENDAT_CMD_TX_POSITION ||
                             transport->command == ENDAT_CMD_TX_POSITION_WITH_INFO;
        if (position_only && shared->command_ready &&
            (status == ENDAT_ERR_CRC_MISMATCH || status == ENDAT_ERR_AI1_CRC_MISMATCH ||
             status == ENDAT_ERR_AI2_CRC_MISMATCH)) {
            if (version22) {
                (void)spend_ack_reply();
            }
            return status;
        }
        goto failed;
    }
    bool memory_ack_selected = active_ai.add_info1_mrs == ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB ||
                               active_ai.add_info1_mrs == ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB;
    bool unavailable_ack = memory_ack_selected && reply.add_info1.info == 0U &&
                           reply.add_info1.adr_or_data == 0U && reply.add_info1.data == 0U;
    if ((reply.add_info1_present && reply.add_info1.info != (active_ai.add_info1_mrs & 0x1FU) &&
         !unavailable_ack) ||
        (reply.add_info2_present && reply.add_info2.info != (active_ai.add_info2_mrs & 0x1FU))) {
        status = ENDAT_ERR_PHASE;
        goto failed;
    }

    bool reported_busy = (reply.add_info1_present && reply.add_info1.busy) ||
                         (reply.add_info2_present && reply.add_info2.busy);
    if (reply.add_info1_present || reply.add_info2_present) {
        last_busy = reported_busy;
        busy_observed = true;
        busy_current = true;
    }
    if ((parameter22 || select_range) && reported_busy) {
        if (shared->command_ready) {
            return ENDAT_ERR_BUSY;
        }
        status = ENDAT_ERR_PHASE;
        goto failed;
    }
    endat_status_e ack_status = version22 ? observe_parameter_ack(&reply, reported_busy) : ENDAT_OK;
    if (transport->tx_supplement_nbits != 0U) {
        if (shared->command_ready) {
            status = ENDAT_ERR_PHASE;
            goto failed;
        }
        status = transmit_bits(transport->tx_supplement, transport->tx_supplement_nbits, "SUPPLEMENT");
        if (status != ENDAT_OK) {
            goto failed;
        }
    }
    if (!shared->command_ready) {
        status = ENDAT_ERR_PHASE;
        goto failed;
    }
    if (select_range) {
        selected_range = transport->intended_request.mrs_or_adr;
    }
    active_ai = next_ai;
    transport->transaction_complete = true;
    if (parameter22) {
        pending_parameter = (endat_pending_parameter_t){
            .status = ENDAT_ERR_ACK_PENDING, .command = transport->command,
            .range = selected_range, .address = transport->intended_request.mrs_or_adr,
            .expected_value = transport->intended_request.param,
            .replies_left = ENDAT_ACK_REPLY_LIMIT
        };
    }
    return ack_status;

failed:
    /* A partial exchange can leave the encoder in a different phase. Restart
       the session before trusting the master-side configuration again. */
    session_failed = true;
    if (pending_parameter.status == ENDAT_ERR_ACK_PENDING) {
        pending_parameter.status = ENDAT_ERR_INCOMPLETE_CMD;
    }
    return status;
}
