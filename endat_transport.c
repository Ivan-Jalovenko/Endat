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
static bool session_failed;
static endat_ai_config_t active_ai;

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
        session_failed = false;
        active_ai = (endat_ai_config_t){0};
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

    int status;
    pid_t waited;
    do {
        waited = waitpid(encoder_pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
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
    return result;
}

unsigned int endat_sim_clock_count(void)
{
    return clock_count;
}

endat_ai_config_t endat_sim_ai_config(void)
{
    return active_ai;
}

static int step_encoder(void)
{
    if (settings.manual_step) {
        fputs("Press Enter for the next clock. ", stdout);
        fflush(stdout);
        int input;
        do {
            input = getchar();
        } while (input != '\n' && input != EOF);
        if (input == EOF) {
            errno = ECANCELED;
            return -1;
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
    } while (result == -1 && errno == EINTR);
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
        (uint32_t)transport->command) {
        return ENDAT_ERR_INVALID_ARGUMENT;
    }
    uint16_t supplement_bits = endat_supplement_nbits(transport->command);
    if (transport->tx_supplement_nbits != supplement_bits ||
        (supplement_bits != 0U && (transport->tx_supplement >> (supplement_bits - 1U)) != 1U)) {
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

endat_status_e endat_transfer(endat_transport_t *transport)
{
    if (transport == NULL) {
        return ENDAT_ERR_NULL_PTR;
    }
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
    if (transport->command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY) {
        uint16_t mrs = (uint16_t)(transport->tx_supplement & 0xFFU);
        int channel = endat_mrs_channel(mrs);
        if (channel < 0) {
            return ENDAT_ERR_UNSUPPORTED_MRS;
        }
        endat_apply_ai_selection(&next_ai, mrs, channel);
    }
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
    if (version22) {
        /* Verify framing, CRCs and the current selection before sending any supplement. */
        endat_packet_t reply = {.cmd.command = transport->command};
        status = endat_unpack(&reply, transport);
        if (status != ENDAT_OK) {
            goto failed;
        }
        if ((reply.add_info1_present && reply.add_info1.info != (active_ai.add_info1_mrs & 0x1FU)) ||
            (reply.add_info2_present && reply.add_info2.info != (active_ai.add_info2_mrs & 0x1FU))) {
            status = ENDAT_ERR_PHASE;
            goto failed;
        }
    }
    if (transport->tx_supplement_nbits != 0U) {
        status = transmit_bits(transport->tx_supplement, transport->tx_supplement_nbits, "SUPPLEMENT");
        if (status != ENDAT_OK) {
            goto failed;
        }
    }
    active_ai = next_ai;
    return ENDAT_OK;

failed:
    /* A partial exchange can leave the encoder in a different phase. Restart
       the session before trusting the master-side configuration again. */
    session_failed = true;
    return status;
}
