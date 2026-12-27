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
    return ENDAT_OK;
}

static void log_bit(const char *transmitter, unsigned int sent, unsigned int received)
{
    if (!settings.quiet) {
        printf("%5u   %-11s %4u %10u %10u\n", clock_count, transmitter,
               (unsigned int)shared->data, sent, received);
    }
}

endat_status_e endat_transfer(endat_transport_t *transport)
{
    if (transport == NULL) {
        return ENDAT_ERR_NULL_PTR;
    }
    transport->rx_response = 0U;
    transport->rx_response_nbits = 0U;
    clock_count = 0U;
    endat_status_e status = validate_lengths(transport);
    if (status != ENDAT_OK) {
        return status;
    }
    if (shared == NULL || session_failed) {
        return ENDAT_ERR_TRANSPORT;
    }

    unsigned int tx_bits = transport->tx_command_nbits;
    if (!settings.quiet) {
        puts("CLOCK   TRANSMITTER DATA   TX_COUNT   RX_COUNT");
    }
    shared->master_transmitting = true;
    for (unsigned int i = tx_bits; i > 0U; --i) {
        shared->data = ((transport->tx_command >> (i - 1U)) & 1U) != 0U;
        if (step_encoder() == -1) {
            goto synchronization_failed;
        }
        log_bit("MASTER", tx_bits - i + 1U, 0U);
    }

    /* The next logical clock belongs to the encoder and carries the start bit. */
    shared->master_transmitting = false;
    for (unsigned int i = 0U; i < transport->rx_expected_nbits; ++i) {
        if (step_encoder() == -1) {
            goto synchronization_failed;
        }
        if (!shared->reply_valid) {
            return ENDAT_ERR_INVALID_LENGTH;
        }
        transport->rx_response = (transport->rx_response << 1U) | (shared->data ? 1U : 0U);
        ++transport->rx_response_nbits;
        log_bit("ENCODER", tx_bits, transport->rx_response_nbits);
    }
    return ENDAT_OK;

synchronization_failed:
    session_failed = true;
    return ENDAT_ERR_TRANSPORT;
}
