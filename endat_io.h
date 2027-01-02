#ifndef ENDAT_IO_H
#define ENDAT_IO_H

#include "endat_pack.h"

typedef enum {
    ENDAT_IO_INITIAL,
    ENDAT_IO_TURNAROUND,
    ENDAT_IO_START,
    ENDAT_IO_COMMAND,
    ENDAT_IO_POSITION,
    ENDAT_IO_PARAMETER,
    ENDAT_IO_AI2,
    ENDAT_IO_AI1,
    ENDAT_IO_SUPPLEMENT
} endat_io_phase_e;

typedef enum {
    ENDAT_IO_DATA_RELEASED,
    ENDAT_IO_DATA_LOW,
    ENDAT_IO_DATA_HIGH
} endat_io_sample_e;

/* The build links one implementation of these functions. */
bool endat_io_is_ready(void);
unsigned int endat_io_clock_count(void);
void endat_io_reset_exchange_clock(void);

/* Exchange boundaries do not clock DATA. The begin argument records the
 * master's choice to defer an ordinary memory-selection supplement on BUSY.
 * The phase labels allow diagnostics and direction checks at each boundary.
 */
void endat_io_begin_exchange(bool defer_selection_on_busy);
endat_status_e endat_io_finish_exchange(void);

endat_status_e endat_io_set_tx_enable(bool enable, endat_io_phase_e phase);
void endat_io_write_bit(bool bit);

/* Each call attempts exactly one cycle. Incomplete means no receive sample
 * was available on that cycle. The backend counts only completed cycles.
 */
endat_status_e endat_io_clock_pulse(void);
endat_status_e endat_io_clock_and_read_bit(bool *bit);
endat_status_e endat_io_clock_and_sample_line(endat_io_sample_e *sample);

#endif
