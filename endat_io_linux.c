#include "simulation.h"
#include "endat_io.h"
#include "endat_parameter.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* All Linux process, line and logical-clock state is private to this backend. */
static endat_shared_t *shared;
static pid_t encoder_pid;
static endat_sim_options_t settings;
static volatile sig_atomic_t interrupted;
static unsigned int clock_count;
static unsigned int exchange_start_clock;
static endat_io_phase_e phase;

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
    shared->master_data = false;
    shared->master_transmitting = false;
    shared->master_bit_valid = false;
    shared->encoder_data = false;
    shared->encoder_transmitting = false;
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
        exchange_start_clock = 0U;
        endat_transport_reset();
        endat_parameter_reset();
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

    bool session_failed = endat_transport_state().needs_restart;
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
    endat_transport_reset();
    endat_parameter_reset();
    return result;
}

unsigned int endat_sim_clock_count(void) { return endat_io_clock_count(); }

endat_sim_state_t endat_sim_state(void)
{
    endat_transport_state_t transport = endat_transport_state();
    return (endat_sim_state_t){
        .active = shared != NULL && !transport.needs_restart,
        .needs_restart = shared != NULL && transport.needs_restart,
        .trace = !settings.quiet, .manual_step = settings.manual_step, .range = transport.range,
        .busy_observed = transport.busy_observed, .busy = transport.busy,
        .busy_current = transport.busy_current
    };
}

void endat_sim_set_trace(bool enabled) { settings.quiet = !enabled; }
void endat_sim_set_step(bool enabled) { settings.manual_step = enabled; }
void endat_sim_interrupt(void) { interrupted = 1; }

endat_ai_config_t endat_sim_ai_config(void) { return endat_transport_ai_config(); }

/* Simulation clock adapter. Posting grants the encoder one bit operation.
 * The master advances the logical clock only after that operation completes.
 * This orders the two processes without imposing a physical clock frequency.
 */
static int step_encoder(void)
{
    if (interrupted || settings.interrupt_at_clock == clock_count - exchange_start_clock + 1U) {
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

bool endat_io_is_ready(void) { return shared != NULL; }

unsigned int endat_io_clock_count(void) { return clock_count - exchange_start_clock; }

void endat_io_reset_exchange_clock(void) { exchange_start_clock = clock_count; }

void endat_io_begin_exchange(bool defer_selection_on_busy)
{
    exchange_start_clock = clock_count;
    /* An ordinary 0x09 selection is indistinguishable from AI selection on
       DATA until its supplement. This hint preserves the simulated BUSY abort. */
    shared->defer_selection_on_busy = defer_selection_on_busy;
    if (!settings.quiet) {
        puts("CLK   MASTER_TX ENCODER_TX DATA PHASE");
    }
}

endat_status_e endat_io_finish_exchange(void)
{
    return shared->command_ready ? ENDAT_OK : ENDAT_ERR_PHASE;
}

endat_status_e endat_io_set_tx_enable(bool enable, endat_io_phase_e next_phase)
{
    if (next_phase == ENDAT_IO_SUPPLEMENT && shared->command_ready) {
        return ENDAT_ERR_PHASE;
    }
    phase = next_phase;
    shared->master_transmitting = enable;
    shared->master_bit_valid = false;
    return ENDAT_OK;
}

void endat_io_write_bit(bool bit)
{
    shared->master_data = bit;
    shared->master_bit_valid = true;
}

static void log_cycle(bool conflict)
{
    static const char *const phase_names[] = {
        [ENDAT_IO_INITIAL] = "INITIAL", [ENDAT_IO_TURNAROUND] = "TURNAROUND",
        [ENDAT_IO_START] = "START", [ENDAT_IO_COMMAND] = "COMMAND",
        [ENDAT_IO_POSITION] = "POSITION",
        [ENDAT_IO_PARAMETER] = "PARAMETER", [ENDAT_IO_AI2] = "AI2",
        [ENDAT_IO_AI1] = "AI1", [ENDAT_IO_SUPPLEMENT] = "SUPPLEMENT"
    };
    if (settings.quiet) return;

    char data = 'Z';
    if (conflict) {
        data = 'X';
    } else if (shared->master_transmitting) {
        data = shared->master_bit_valid ? (shared->master_data ? '1' : '0') : '-';
    } else if (shared->encoder_transmitting) {
        data = shared->reply_valid || phase == ENDAT_IO_START ?
               (shared->encoder_data ? '1' : '0') : '-';
    }
    printf("%03u   %9u %10u %4c %s\n", endat_io_clock_count(),
           (unsigned int)shared->master_transmitting,
           (unsigned int)shared->encoder_transmitting, data, phase_names[phase]);
}

endat_status_e endat_io_clock_pulse(void)
{
    if (step_encoder() == -1) {
        return ENDAT_ERR_TRANSPORT;
    }
    bool conflict = shared->master_transmitting && shared->encoder_transmitting;
    log_cycle(conflict);
    shared->master_bit_valid = false;
    return shared->phase_error || conflict ? ENDAT_ERR_PHASE : ENDAT_OK;
}

endat_status_e endat_io_clock_and_read_bit(bool *bit)
{
    endat_status_e status = endat_io_clock_pulse();
    if (status != ENDAT_OK) return status;
    if (!shared->encoder_transmitting || !shared->reply_valid) return ENDAT_ERR_INCOMPLETE_CMD;
    *bit = shared->encoder_data;
    return ENDAT_OK;
}

endat_status_e endat_io_clock_and_sample_line(endat_io_sample_e *sample)
{
    endat_status_e status = endat_io_clock_pulse();
    if (status != ENDAT_OK) return status;
    if (shared->encoder_transmitting) {
        *sample = shared->encoder_data ? ENDAT_IO_DATA_HIGH : ENDAT_IO_DATA_LOW;
    } else if (shared->master_transmitting) {
        *sample = shared->master_data ? ENDAT_IO_DATA_HIGH : ENDAT_IO_DATA_LOW;
    } else {
        *sample = ENDAT_IO_DATA_RELEASED;
    }
    return ENDAT_OK;
}
