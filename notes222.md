PROJECT — Extend existing EnDat 2.1 Linux simulation with EnDat 2.2 functionality
1. Project context
I am developing a bachelor's thesis involving implementation of the EnDat communication protocol for the TMS320F28379D microcontroller.

The current development stage is a deterministic Linux-based simulation using two independent processes, POSIX shared memory and two process-shared semaphores.

The existing EnDat 2.1 simulation has been implemented and tested successfully.

Your task is to extend the existing project with selected EnDat 2.2 functionality while maintaining backward compatibility.

The main development priorities are:
- Correct protocol behavior.
- Simple and understandable C code.
- Deterministic execution.
- Preservation of existing functionality.
- Minimal architectural complexity.
- Independent master and encoder operation.
- Future migration to embedded hardware.
2. Existing project
Inspect all existing project files before modifying anything.
Makefile
main.c
simulation.h
encoder.c
endat_pack.c
endat_pack.h
endat_transport.c
endat_transport.h
tests/test_endat.c
tests/test_transport.c

The existing implementation provides:
- Packing and unpacking.
- CRC calculation.
- Bit-by-bit communication.
- Encoder simulation.
- Parameter memory simulation.
- POSIX shared memory.
- Deterministic semaphore synchronization.
- Manual stepping.
- Quiet execution.
- Automated regression tests.
Run the existing test suite before making changes and establish the baseline behavior.
3. Documentation
Consult the supplied HEIDENHAIN and Texas Instruments EnDat documentation.

Relevant documents include:
- HEIDENHAIN — The EnDat 2.2 Bidirectional Interface for Position Encoders.
- Texas Instruments — EnDat 2.2 Absolute Encoder Master Interface Reference Design for C2000 MCUs.
- Texas Instruments — EnDat Protocol Design.
Verify protocol-specific field lengths, ordering, CRC coverage, MRS behavior, acknowledgement sequences and command supplement formats before implementing them.

When the available documentation does not establish a particular behavior, document the uncertainty and distinguish simulation assumptions from verified protocol requirements.

Do not silently invent protocol details.
4. Supported commands
Preserve the following existing commands.
Command	Value
ENDAT_CMD_TX_POSITION	0x07
ENDAT_CMD_SELECT_MEMORY	0x0E
ENDAT_CMD_RX_PARAMETERS	0x1C
ENDAT_CMD_TX_PARAMETERS	0x23
Implement the following additional commands.
Command	Value
ENDAT_CMD_TX_POSITION_WITH_INFO	0x38
ENDAT_CMD_TX_POSITION_SELECT_MEMORY	0x09
ENDAT_CMD_TX_POSITION_RX_PARAMETERS	0x1B
ENDAT_CMD_TX_POSITION_TX_PARAMETERS	0x24
Reuse the existing command enumeration.

Other EnDat commands remain outside this development stage.
5. Preserve simulation architecture
Continue using:
- One master process.
- One encoder process.
- fork().
- POSIX shared memory.
- encoder_step semaphore.
- step_complete semaphore.
- Individual DATA bit transmission.
- One completed synchronization cycle per logical clock.
Preserve the existing master-controlled execution mechanism.

Keep the shared memory representation limited to communication-line information and synchronization resources.

The encoder must independently decode commands received through individual transmitted bits.

Avoid introducing additional processes, clock generators, threads or synchronization frameworks.
6. Transportation structure
Preserve the existing scalar representation of fields.
uint32_t tx_command;
uint32_t tx_supplement;

uint64_t rx_response;
uint32_t rx_add_info1;
uint32_t rx_add_info2;

Preserve:
uint16_t tx_command_nbits;
uint16_t tx_supplement_nbits;
uint16_t rx_response_nbits;
uint16_t rx_expected_nbits;

Introduce the following members if required:
bool add_info1_expected;
bool add_info2_expected;

Maintain the existing additional information presence indicators and control enumerations.

Use the following conventions:
- rx_expected_nbits represents the expected main response length.
- rx_response_nbits represents the actual captured main response length.
- Additional information blocks use independent 30-bit fields.
- Expected flags describe the planned reception.
- Present flags describe completely captured blocks.
- Decoded packet presence flags should indicate successfully validated information.
- All encoded scalar fields are right-aligned.
- Transmission begins with the highest meaningful stored bit.
Preserve meaningful field lengths independently from physical storage capacity.
7. Persistent additional information configuration
Introduce a simple persistent configuration structure similar to:
typedef struct {
    bool add_info1_enabled;
    bool add_info2_enabled;

    uint16_t add_info1_mrs;
    uint16_t add_info2_mrs;
} endat_ai_config_t;

Maintain separate configuration instances in the master and encoder processes.

The master determines the expected communication layout from its configuration.

The encoder independently determines which information to transmit from the MRS commands it has actually received.

Initialize both additional information channels as disabled.

Configuration must persist across successful transactions and be reset when starting a new simulation session.

Preserve the existing control enumeration:
typedef enum {
    ENDAT_AI_DISABLE   = -1,
    ENDAT_AI_NO_CHANGE =  0,
    ENDAT_AI_ENABLE    =  1
} endat_ai_control_e;

Keep configuration requests separate from active configuration.

Ensure that configuration changes are applied at the correct protocol-defined point.

A command supplement transmitted after a position response must not retroactively modify that response.

Handle failed transactions and uncertain configuration state explicitly.
8. Additional information selection
Use the existing MRS enumeration after verifying its definitions against the documentation.

Initially support the following representative functions.
MRS	Function
0x40	AI1 NOP
0x41	AI1 diagnosis
0x45	AI1 memory acknowledgement LSB
0x46	AI1 memory acknowledgement MSB
0x47	AI1 MRS acknowledgement
0x4C	AI1 temperature 1
0x4F	Disable AI1
0x50	AI2 NOP
0x51	AI2 commutation
0x52	AI2 acceleration
0x5F	Disable AI2
NOP selections must produce their documented additional information blocks.

Distinguish ordinary parameter memory selection from additional information configuration.

Support independent enabling and disabling of both channels.

An operation affecting one channel must preserve the other channel's configuration wherever required by the protocol.

Use deterministic simulated values for diagnostic and sensor data.

Document the simulated values and their encoding.
9. EnDat 2.2 position response
The current simulated encoder has:
#define ENDAT_SINGLE_TURN_BITS 19U
#define ENDAT_MULTI_TURN_BITS  16U

The EnDat 2.2 main position response contains:
Field	Width
Start	1
F1	1
F2	1
Single-turn	19
Multiturn	16
CRC	5
Total main response length is 43 bits.

Implement separate constants for EnDat 2.1 and EnDat 2.2 position response lengths.

Preserve the existing EnDat 2.1 response length of 42 bits.

Implement the correct F1 and F2 wire polarity according to the documentation.

Clearly document whether the decoded error fields represent raw wire levels or normalized logical error conditions.

Preserve LSB-first position transmission.

Reuse existing CRC calculation with the appropriate protected payload.
10. Additional information block format
Each additional information block occupies 30 bits.

Implement the documented field layout.
Field	Width
Leading LOW bit	1
WRN	1
RM	1
BUSY	1
Information identifier	5
Address or data	8
Data	8
CRC	5
Reuse the existing endat_add_info_t structure.

Each additional information block requires independent CRC calculation and verification.

The leading LOW bit and transmitted CRC are excluded from its protected payload.

Verify the documented bit ordering and identifier encoding.

Support the following communication layouts:
AI1	AI2	Reception order
Disabled	Disabled	Position
Enabled	Disabled	Position, AI1
Disabled	Enabled	Position, AI2
Enabled	Enabled	Position, AI2, AI1
The leading LOW bit of an additional information block must be captured as part of that block.
11. Transportation layer refactoring
Refactor the existing transmission and reception loops into reusable private functions where practical.

For example:
static endat_status_e transmit_bits(
    uint32_t field,
    uint16_t nbits);

static endat_status_e receive_bits(
    uint64_t *field,
    uint16_t nbits);

Use local variables and safe conversion when receiving 30-bit fields into uint32_t.

Preserve the public interface:
endat_status_e endat_transfer(
    endat_transport_t *transport);

The general transportation sequence should be equivalent to:
transmit_command();

receive_main_response();

if (add_info2_expected)
    receive_add_info2();

if (add_info1_expected)
    receive_add_info1();

if (tx_supplement_nbits > 0)
    transmit_supplement();

Apply this sequence according to the actual supported response layout of each command.

Preserve cumulative transaction clock counting across all phases.

Validate all lengths before performing shifts or accessing fields.

Validate that encoded command bits are consistent with command metadata before ordinary transmission.

Preserve explicit malformed-wire testing through a controlled test mechanism if necessary.
12. Encoder state machine
Extend the encoder implementation to support multiple communication phases.

Use a simple enumeration similar to:
typedef enum {
    ENDAT_ENCODER_RX_COMMAND,
    ENDAT_ENCODER_TX_POSITION,
    ENDAT_ENCODER_TX_PARAMETER,
    ENDAT_ENCODER_TX_AI2,
    ENDAT_ENCODER_TX_AI1,
    ENDAT_ENCODER_RX_SUPPLEMENT
} endat_encoder_state_e;

The encoder must independently maintain:
- Current communication state.
- Received command.
- Received command bit count.
- Expected command length.
- Main response.
- Additional information 1.
- Additional information 2.
- Command supplement.
- Current additional information configuration.
- Selected memory range.
- Persistent parameter memory.
- Pending parameter operations where required.
One semaphore authorization must process exactly one communication bit.

Avoid constructing a combined 103-bit integer.

Use the existing scalar field approach and transition between response blocks using counters and explicit states.

Reset transaction-specific state after completing each exchange.

Preserve persistent encoder configuration and parameter memory.
13. Command supplement handling
Implement command supplements for:
ENDAT_CMD_TX_POSITION_SELECT_MEMORY
ENDAT_CMD_TX_POSITION_RX_PARAMETERS
ENDAT_CMD_TX_POSITION_TX_PARAMETERS

Each transaction must begin with the appropriate six-bit mode command.

The encoder then transmits the protocol-defined position response and applicable additional information.

The master subsequently transmits the required command supplement.

Verify the exact supplement format for each command from the available documentation.

Include all meaningful supplement framing required by the protocol.

Exclude hardware-specific FIFO alignment and arbitrary padding from the logical bit count.

Document the distinction between meaningful supplement bits and omitted physical timing periods.

Implement parameter read/write acknowledgement using the documented additional information mechanism.

Do not assume that a parameter operation can acknowledge information before the corresponding supplement has been received.

Reuse existing parameter memory wherever possible.
14. Error handling
Preserve existing error handling.

Extend it where required to distinguish:
- Invalid EnDat 2.2 main response length.
- Invalid additional information length.
- Invalid additional information leading bit.
- Main position CRC mismatch.
- AI1 CRC mismatch.
- AI2 CRC mismatch.
- Invalid command supplement.
- Unsupported MRS selection.
- Unexpected communication phase.
- Failed synchronization.
- Inconsistent command metadata.
Ensure that failed transactions cannot expose stale information from previous successful transactions as valid.

Keep the error handling understandable and avoid unnecessary duplication.
15. Console output
Preserve normal, quiet and manual stepping modes.

Extend the communication trace to display the active communication phase.

Example:
CLOCK    TRANSMITTER    PHASE          DATA
------------------------------------------------
1        MASTER         COMMAND        1
2        MASTER         COMMAND        1
3        MASTER         COMMAND        1
4        MASTER         COMMAND        0
5        MASTER         COMMAND        0
6        MASTER         COMMAND        0
7        ENCODER        POSITION       1
8        ENCODER        POSITION       0
...
50       ENCODER        AI2            0
...
80       ENCODER        AI1            0
...

After each transaction, display:
- Command name.
- Raw transmitted fields.
- Raw received fields.
- Number of transmitted and received bits.
- Total logical clock count.
- Decoded position.
- F1 and F2.
- Additional information configuration.
- Decoded additional information.
- Individual CRC verification results.
- Final transaction status.
Keep all normal console printing inside the master process.
16. Required testing
Preserve existing EnDat 2.1 regression tests, adapting tests that explicitly assume only four supported commands.

Add EnDat 2.2 packing and unpacking tests.

Verify:
- Position response without additional information.
- AI1 only.
- AI2 only.
- AI1 and AI2 simultaneously.
- Correct reception order.
- Minimum and maximum positions.
- F1 and F2 interpretation.
- Additional information field extraction.
- Position CRC corruption.
- AI1 CRC corruption.
- AI2 CRC corruption.
- Invalid leading bits.
- Invalid lengths.
- Configuration persistence.
- Independent channel disabling.
- NOP selections.
- Command supplements.
- Parameter write followed by parameter read.
- Switching between EnDat 2.1 and 2.2 commands.
- Repeated communication without stale state.
- Clean process termination.
For ENDAT_CMD_TX_POSITION_WITH_INFO, verify the following logical clock counts.
Configuration	Expected clocks
No additional information	49
AI1 only	79
AI2 only	79
AI1 and AI2	109
These counts exclude physical timing and spacer periods.

For commands with supplements, calculate and test the expected logical clock counts using the verified supplement lengths.

Include at least 1,000 consecutive mixed successful transactions.

Use independent expected values and fixed reference vectors wherever practical.

Run the complete test suite using:
make clean
make
make test

Compile with strict warnings and run AddressSanitizer and UndefinedBehaviorSanitizer where supported.
17. Development milestones
Implement the project incrementally in the following order.

Milestone 1
- Refactor reusable transmission functions.
- Preserve EnDat 2.1 functionality.
- Implement 0x38 without additional information.
- Verify 43-bit response and 49 logical clocks.
Milestone 2
- Implement independent additional information blocks.
- Introduce persistent configuration.
- Verify all four AI combinations.
- Verify individual CRC behavior.
Milestone 3
- Implement 0x09.
- Introduce command supplement reception.
- Implement MRS configuration changes.
- Verify configuration transitions across transactions.
Milestone 4
- Implement 0x1B and 0x24.
- Implement parameter processing and acknowledgements.
- Verify simulated memory behavior.
- Run all regression tests.
Complete each milestone and its tests before progressing to the next.
18. Functionality excluded from this development stage
The following functionality will be developed separately:
- Physical opening clocks.
- Electrical direction switching delays.
- Encoder calculation timing.
- Recovery timing.
- Actual PWM generation.
- SPI peripherals.
- GPIO control.
- CLB implementation.
- DMA.
- Hardware-specific optimizations.
- Complete manufacturer-specific encoder memory emulation.
- Complete functional safety implementation.
19. Coding style
This is an educational bachelor's thesis project.
- Prioritize understandable C code.
- Preserve existing naming conventions.
- Prefer straightforward loops and switch statements.
- Keep functions reasonably small.
- Avoid unnecessary function pointers.
- Avoid generic protocol frameworks.
- Avoid dynamic allocation where fixed storage is sufficient.
- Avoid duplicating protocol constants.
- Document state transitions and their reasons.
- Explain bit ordering and CRC coverage.
- Keep Linux-specific dependencies out of the packing layer.
- Keep persistent configuration separate from transaction-specific information.
20. Final deliverables
After implementation, provide:
1. All modified and newly created files.
2. A summary of architectural changes.
3. An explanation of the encoder state machine.
4. An explanation of additional information configuration.
5. A walkthrough of one transaction containing both additional information blocks.
6. A walkthrough of one command supplement transaction.
7. Actual compilation and test results.
8. Confirmation of existing EnDat 2.1 regression behavior.
9. A list of simulation assumptions.
10. A list of protocol details requiring future verification.
11. References to the documentation used for protocol-specific decisions.
Explain the implementation in sufficient detail for me to understand and defend the design during my bachelor's thesis presentation.