1. Objective
Extend the existing EnDat simulation to implement accurate logical clock sequencing, including direction switching, turnaround periods, variable encoder response delays and start-bit detection.

The final hardware target is TMS320F28379D. Linux currently provides a simulation environment through shared memory and semaphores.

The existing implementation already provides:
- Packing and unpacking.
- Deterministic transfer planning.
- Individual bit transmission and reception.
- EnDat 2.1 and EnDat 2.2 commands.
- Additional information handling.
- CRC validation.
- Linux-based encoder simulation.
- Interactive master application.
Preserve these features.

Do not redesign the existing architecture.
2. Protocol references
Use the following documentation to verify communication sequences:
- HEIDENHAIN — EnDat 2.2 Bidirectional Interface for Position Encoders.
- HEIDENHAIN official EnDat FAQ.
- TI EnDat 2.2 Library User's Guide.
Pay particular attention to:
- Direction switching.
- Initial clock periods.
- Mode command transmission.
- Encoder calculation time.
- Start-bit detection.
- Parameter transmission.
- Additional information framing.
- Command supplement transmission.
Verify command-specific timing diagrams before implementation. Do not assume every command uses identical turnaround sequences.

If documentation is unavailable or ambiguous, explicitly identify the affected assumptions rather than inventing protocol behaviour.
3. Introduce initial and turnaround clock periods
Currently, the implementation transmits meaningful command bits immediately and expects the response on the first receive clock.

Extend the simulation to represent the required direction-switching periods.

For a standard position request, HEIDENHAIN specifies the following sequence. Frequently Asked Questions
Clock period	Operation
1	Encoder disables its driver
2	Master enables its driver
3–8	Master transmits six-bit mode command
9	Master disables its driver
10	Encoder enables its driver
Following periods	Master clocks and detects the encoder response
Implement these operations explicitly in the transport sequence.

For commands containing additional master-transmitted payloads, apply direction switching according to their respective protocol diagrams.
Important requirements
- Do not insert artificial padding into packed command fields.
- Do not modify CRC calculations to include turnaround periods.
- Do not represent a released DATA line simply as a transmitted logical one or zero.
- Direction changes must not implicitly generate additional clocks.
- Every explicit clock operation must advance the simulated communication exactly once.
- The master must remain responsible for generating all clocks.
4. Preserve packing layer independence
The packing layer must continue generating meaningful protocol fields.

For example:
tx_command = 0x07;
tx_command_nbits = 6;

The transport layer must handle the surrounding clock periods.

Do not change this into a ten-bit packed command containing artificial spacer bits.

The unpacking layer should receive the same meaningful response representation it currently expects.

All additional framing operations belong to the transport and I/O layers.
5. Implement explicit direction control
Continue using the existing I/O interface:
endat_io_set_tx_enable();
endat_io_write_bit();
endat_io_clock_pulse();
endat_io_clock_and_read_bit();

Adjust these functions only where necessary.

The master should control only its own transmission driver.
endat_io_set_tx_enable(true, phase);

Enables master transmission.
endat_io_set_tx_enable(false, phase);

Releases the master DATA driver.

The simulated encoder must independently determine when its own driver becomes enabled or disabled.

The master must not directly instruct the simulated encoder to begin transmitting its response.

The encoder should react to the received command and subsequent logical clock cycles.

Detect simultaneous master and encoder transmission as a simulation error.
6. Implement variable encoder response delay
Extend the simulated encoder with a configurable response delay expressed in logical clock cycles.

For example:
uint16_t response_delay_clocks;

Allow deterministic configurations such as:
Configuration	Behaviour
0	Respond at the earliest permitted opportunity
1	Delay response by one additional clock
5	Delay response by five additional clocks
20	Delay response by twenty additional clocks
Provide a simulation option for an encoder that never produces a start bit.

The configuration should be straightforward, using existing configuration mechanisms or simple constants.

Do not build an elaborate configuration framework.

The simulated encoder must continue responding to logical clock operations during its calculation delay.

The master must not have direct access to the configured response delay.
7. Implement start-bit detection
Introduce a simple transport function conceptually equivalent to:
static endat_status_e wait_for_start_bit(
    uint16_t max_clocks);

This function should:
1. Generate a logical clock cycle.
2. Sample the DATA line.
3. Check for the valid encoder start condition.
4. Continue clocking until the start bit is detected.
5. Return a timeout if the maximum permitted number of polling cycles is exhausted.
Verify the correct DATA levels, sampling sequence and earliest valid detection point against the protocol documentation.

The master must continue generating clocks while waiting for the encoder's start bit. This behaviour is explicitly required by HEIDENHAIN. Frequently Asked Questions

Introduce a configurable simulation limit, for example:
#define ENDAT_MAX_START_CLOCKS 100U

This is a configurable simulation limit, not a universal EnDat specification value.

Return a dedicated error when the encoder does not respond:
ENDAT_ERR_START_TIMEOUT

Do not use:
- sleep()
- usleep()
- nanosleep()
- Wall-clock delays.
- CPU-dependent delay loops.
8. Preserve the detected start bit
The existing unpacking implementation expects the complete meaningful response, including its start bit.

When start-bit polling succeeds:
- Store the detected start bit in the response field.
- Set the captured bit counter appropriately.
- Receive only the remaining response bits.
For example, assuming the current receive_bits() implementation continues until the captured count reaches the specified total width:
rx->response = detected_start_bit;
rx->response_nbits = 1U;

status = receive_bits(
    &rx->response,
    &rx->response_nbits,
    plan.rx_bits,
    phase
);

Do not subtract one from plan.rx_bits if the reception function already accounts for the previously captured bit through its counter.

Avoid off-by-one errors and duplicated start bits.
9. Preserve deterministic transfer planning
Keep the existing transfer planning structure:
typedef struct {
    uint16_t tx_bits;
    uint16_t rx_bits;
    uint16_t supplement_bits;

    bool ai1_expected;
    bool ai2_expected;
} endat_transfer_plan_t;

Continue using it to represent meaningful protocol fields.

Keep variable waiting clocks and direction-switching periods separate from meaningful field lengths.

The transfer plan must remain independent of:
- Linux synchronization.
- Encoder simulation internals.
- Configured response delays.
- Real-time execution speed.
10. Expected transport sequence
The resulting implementation should conceptually resemble:
endat_status_e endat_transfer(endat_transport_t *transport)
{
    validate_request();

    determine_transfer_plan();

    begin_exchange();

    initial_clock_sequence();

    transmit_bits(command, plan.tx_bits);

    release_data_line();

    turnaround_clock_sequence();

    wait_for_start_bit();

    receive_remaining_response();

    if (plan.ai2_expected)
        receive_ai(...);

    if (plan.ai1_expected)
        receive_ai(...);

    validate_reply();

    if (plan.supplement_bits != 0U) {
        prepare_supplement_transmission();
        transmit_bits(supplement, plan.supplement_bits);
    }

    finish_exchange();

    update_configuration();

    return ENDAT_OK;
}

This pseudocode illustrates the desired readability.

Adapt individual sequences to the actual command-specific protocol requirements.

Preserve existing error handling, BUSY handling and configuration updates.

Avoid introducing unnecessary state machines or excessive wrapper functions.
11. Linux simulation requirements
Preserve the existing master and encoder process architecture.

Continue using:
- Shared memory.
- Existing semaphores.
- Master-generated logical clock cycles.
Each logical clock operation must advance both participants consistently.

The synchronization mechanism must support:
- Clocks without meaningful transmitted bits.
- Master transmission.
- Encoder transmission.
- Direction turnaround.
- Encoder calculation delay.
- Missing encoder response.
The simulation must not deadlock when the encoder fails to produce a start bit.

Preserve bounded operating-system synchronization timeouts separately from protocol-level start-bit timeouts.

Linux-specific functionality must remain outside endat_transport.c.
12. Clock monitoring and debugging
Extend existing simulation diagnostics to optionally display a clock-by-clock communication trace.

For example:
CLK    MASTER_TX    ENCODER_TX    DATA    PHASE
--------------------------------------------------
001       0             0          Z      INITIAL
002       1             0          -      TURNAROUND
003       1             0          0      COMMAND
004       1             0          0      COMMAND
005       1             0          0      COMMAND
006       1             0          1      COMMAND
007       1             0          1      COMMAND
008       1             0          1      COMMAND
009       0             0          Z      TURNAROUND
010       0             1          -      TURNAROUND

This is an illustrative debug format. Use protocol-correct DATA values in the actual implementation.

Where appropriate:
- Z represents a released line.
- - represents a value that is irrelevant to meaningful data decoding.
Provide a transaction summary containing:
Command bits:
Initial clocks:
Turnaround clocks:
Start waiting clocks:
Response bits:
Additional information 1 bits:
Additional information 2 bits:
Supplement bits:
Total logical clocks:
Transaction status:

Ensure each clock is counted exactly once.

Keep console output outside the portable transport layer.

Reuse existing diagnostics wherever possible. Trace output should be optional.
13. Testing requirements
Run existing tests before and after the implementation.

Add tests covering the following scenarios.
Initial and turnaround clocks
- Correct initial clock count.
- Correct master driver enable sequence.
- Correct master driver release sequence.
- No simultaneous master and encoder transmission.
- No meaningful command bits lost during turnaround.
Start-bit detection
- Immediate encoder response.
- One-clock delay.
- Five-clock delay.
- Twenty-clock delay.
- Response on the last permitted polling cycle.
- Response after the allowed polling limit.
- Missing start bit.
- No duplicated start bit.
- No lost first response data bit.
Supported commands
Test all eight currently supported commands:
ENDAT_CMD_TX_POSITION
ENDAT_CMD_SELECT_MEMORY
ENDAT_CMD_RX_PARAMETERS
ENDAT_CMD_TX_PARAMETERS
ENDAT_CMD_TX_POSITION_WITH_INFO
ENDAT_CMD_TX_POSITION_SELECT_MEMORY
ENDAT_CMD_TX_POSITION_RX_PARAMETERS
ENDAT_CMD_TX_POSITION_TX_PARAMETERS

Additional information
- Both channels disabled.
- AI1 enabled.
- AI2 enabled.
- Both channels enabled.
- Configuration changes between transactions.
- Correct AI2/AI1 ordering.
- Correct supplement transmission after reception.
Error handling
- Missing encoder response.
- Invalid CRC after a delayed response.
- Incomplete response.
- Unexpected direction conflict.
- Successful communication following appropriate recovery.
Clock count verification
For every supported transaction type, compare the observed logical clock count against an independently calculated expected count based on the relevant protocol timing diagram.

Verify that additional encoder calculation delay increases the total transaction clock count by exactly the configured number of additional waiting cycles.

Do not weaken existing tests merely to accommodate the new framing behaviour.
14. Explicitly excluded from this iteration
Do not implement:
- Configurable physical clock frequency.
- 200 kHz–1 MHz real-time execution.
- Separate clock processes.
- Additional PWM processes.
- GPIO hardware implementations.
- SPI hardware implementations.
- CLB functionality.
- Propagation delay compensation.
- Performance optimization.
- Additional EnDat commands.
- Major architectural refactoring.
- Generic HAL frameworks.
The simulation must remain independent of actual execution speed.
15. Coding style
This project is part of a bachelor's thesis.

The implementation must be understandable by an embedded systems student who needs to explain every operation.
- Prefer straightforward C.
- Use explicit loops and conditions.
- Keep existing naming conventions.
- Avoid excessive abstraction.
- Avoid unnecessary structures.
- Avoid excessive helper functions.
- Avoid duplicated protocol logic.
- Comment protocol-specific clock operations.
- Keep the main communication sequence readable.
16. Required final report
After implementation, provide:
1. A list of modified files and their responsibilities.
2. An explanation of the new clock sequence.
3. An explanation of start-bit detection.
4. A clock-by-clock example of an EnDat 2.1 position request.
5. A clock-by-clock example of an EnDat 2.2 position request with both additional information channels enabled.
6. A table of expected and observed clock counts for all eight commands.
7. Instructions for configuring encoder response delays.
8. Instructions for enabling communication traces.
9. Test results.
10. Any remaining assumptions or differences from actual EnDat hardware.
The success criterion is that the simulated communication reproduces the logical clock sequence of an EnDat transaction, including direction switching and variable response delays, while remaining independent of physical clock frequency.