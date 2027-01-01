1. Project context
I am developing a bachelor's thesis involving the implementation of EnDat communication on the TMS320F28379D microcontroller.

The current development stage uses a deterministic Linux simulation consisting of:
- One master process.
- One simulated encoder process.
- POSIX shared memory.
- Two process-shared semaphores.
- Individual bit transmission.
- One logical clock period per completed synchronization cycle.
The existing project implements EnDat 2.1 and selected EnDat 2.2 commands, including packing, unpacking, CRC calculations, additional information, parameter acknowledgements and persistent encoder memory.

The existing implementation has passed its regression tests.

The objective of this iteration is to transform the current demonstration application into an interactive command-line EnDat master and resolve two remaining BUSY-related edge cases.

Performance optimization and configurable communication frequency are reserved for the next iteration.
2. Inspect the existing implementation
Review all existing project files before making changes.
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

Execute the existing regression suite before implementation.
make clean
make
make test

Preserve existing functionality and regression coverage.
3. Interactive application requirements
Currently, main.c executes a predefined sequence of commands and terminates.

Replace this behavior with an interactive command interpreter.

After launching:
./endat_sim

The application should:
1. Initialize shared memory.
2. Initialize semaphores.
3. Create the encoder process.
4. Initialize the master configuration.
5. Display the startup information.
6. Wait for user commands.
7. Execute commands individually.
8. Return to the command prompt after each operation.
9. Preserve simulation state throughout the session.
10. Cleanly terminate both processes when requested.
The encoder process must remain alive between commands.

Do not restart the encoder after each transaction.
4. Expected terminal interface
Example startup output:
==================================================
              EnDat Master Simulator
==================================================

Protocol support : EnDat 2.1 / EnDat 2.2
Synchronization  : POSIX semaphores
Position bits    : 35
Single-turn bits : 19
Multiturn bits   : 16

Encoder process  : READY
AI1              : DISABLED
AI2              : DISABLED
Trace            : OFF
Manual stepping  : OFF

Type 'help' to display available commands.

endat>

Use standard terminal input and output.

Avoid external command-line libraries unless already available in the project.
5. Supported command syntax
EnDat 2.1 commands
Terminal command	Protocol command	Description
position	0x07	Request position
select <mrs>	0x0E	Select memory range
write <address> <value>	0x1C	Write parameter
read <address>	0x23	Read parameter
EnDat 2.2 commands
Terminal command	Protocol command	Description
position22	0x38	Request position with configured additional information
select22 <mrs>	0x09	Request position and select memory or additional information
write22 <address> <value>	0x1B	Request position and write parameter
read22 <address>	0x24	Request position and read parameter
Application commands
Command	Description
help	Display available commands and syntax
status	Display current master configuration
mrs	Display supported MRS selections
trace on	Enable bit-by-bit transmission logging
trace off	Disable bit-by-bit transmission logging
step on	Enable manual clock stepping
step off	Disable manual clock stepping
pending	Display pending parameter operation
exit	Terminate simulation
quit	Alias for exit
Keep command syntax simple and consistent.
6. Example execution
Position request
endat> position

Command          : TX_POSITION
Command code     : 0x07

TX field         : 0x07
TX bits          : 6
RX bits          : 42
Logical clocks   : 48

Single-turn      : 123970
Multiturn        : 24200
F1               : 0
CRC              : VALID

Status           : ENDAT_OK

endat>

Memory selection
endat> select 0xA1

Command          : SELECT_MEMORY
Selected MRS     : 0xA1
Logical clocks   : 60
CRC              : VALID

Status           : ENDAT_OK

Parameter write and read
endat> write 0x96 0xABCD

Address          : 0x96
Written value    : 0xABCD
Acknowledgement  : CONFIRMED

Status           : ENDAT_OK

endat> read 0x96

Address          : 0x96
Received value   : 0xABCD
Decimal value    : 43981
CRC              : VALID

Status           : ENDAT_OK

EnDat 2.2 additional information
endat> select22 0x41

Additional information 1: DIAGNOSIS
Additional information 2: DISABLED

Status: ENDAT_OK

endat> select22 0x52

Additional information 1: DIAGNOSIS
Additional information 2: ACCELERATION

Status: ENDAT_OK

endat> position22

Command          : TX_POSITION_WITH_INFO
Command code     : 0x38

TX bits          : 6
Position bits    : 43
AI2 bits         : 30
AI1 bits         : 30
Logical clocks   : 109

Single-turn      : 264368
Multiturn        : 46195

F1 error         : 0
F2 error         : 0
Position CRC     : VALID

Additional information 2
  MRS            : 0x52
  Type           : ACCELERATION
  WRN            : 0
  RM             : 1
  BUSY           : 0
  Data           : 0x0078
  CRC            : VALID

Additional information 1
  MRS            : 0x41
  Type           : DIAGNOSIS
  WRN            : 0
  RM             : 1
  BUSY           : 0
  Data           : 0x125A
  CRC            : VALID

Status           : ENDAT_OK

These are illustrative outputs. Display actual values returned by the simulation.
7. Persistent simulation state
The following information must persist between interactive commands:
- Selected parameter memory range.
- Written parameter values.
- Additional information 1 configuration.
- Additional information 2 configuration.
- Encoder random generator state.
- Pending parameter operations.
- Last observed BUSY condition.
- Trace configuration.
- Manual stepping configuration.
Reuse existing state management functions where possible.

Avoid duplicating protocol state inside the command interpreter.

For example, use the existing:
endat_sim_ai_config();
endat_sim_parameter_result();
endat_sim_clock_count();

Introduce simple accessor functions for additional state if necessary.
8. Command parser
Implement a straightforward parser using standard C functions.

Recommended functions:
fgets();
strtok_r();
strtoul();
strcmp();

Support hexadecimal and decimal numerical arguments.

Examples:
select 0xA1
select 161

write 0x96 0xABCD
write 150 43981

Both representations must produce equivalent protocol requests.

Treat decimal input as base 10, including values containing leading zeros.
Input validation
Argument	Valid range
MRS	0–255
Address	0–255
Parameter	0–65535
Reject:
- Negative values.
- Numerical overflow.
- Invalid hexadecimal input.
- Trailing non-numeric characters.
- Missing arguments.
- Excess arguments.
- Unsupported commands.
- Excessively long input lines.
Reject unsupported MRS selections according to existing protocol validation.

Ignore empty input lines.

Invalid commands should return an understandable error and leave the simulation operational.

Example:
endat> write 0x100 0xABCD

Error: Address must be between 0x00 and 0xFF.

Usage: write <address> <value>

endat>

Validate arguments before converting them to smaller integer types.
9. Execution architecture
Preserve the existing communication sequence.
endat_pack();
endat_transfer();
endat_unpack();

The command interpreter prepares an endat_packet_t and delegates protocol execution to the existing functions.

Conceptually:
while (running) {

    read_command();

    parse_command();

    validate_arguments();

    execute_command();

    print_result();
}

The application should support repeated commands without recreating shared memory or restarting the encoder.

A failed command should return to the prompt whenever the communication session remains synchronized.

If the session enters an unrecoverable state, report that explicitly and allow a controlled session restart or clean exit.

Avoid silently restarting the encoder because doing so would lose simulated memory and configuration.
10. EnDat 2.2 parameter operations
Preserve the existing pending parameter operation mechanism.

The commands:
write22 <address> <value>
read22 <address>

Should provide an understandable user-level operation.

The application should manage the required parameter acknowledgement sequence automatically, including selecting appropriate AI1 acknowledgement information and collecting the necessary bytes.

Use the existing simulated acknowledgement model.

Requirements:
- Preserve the original AI configuration before starting the operation.
- Configure required acknowledgement selections.
- Execute the requested parameter operation.
- Collect and verify the corresponding acknowledgement bytes.
- Respect BUSY conditions.
- Use bounded acknowledgement polling.
- Validate the acknowledged address and value where applicable.
- Restore the previous AI configuration after successful completion.
- Restore configuration after recoverable failures where safe.
- Report uncertain configuration or operation completion explicitly.
- Avoid automatically repeating parameter writes.
When a parameter operation cannot complete immediately, provide its actual state to the user.

Example:
endat> write22 0x96 0x4321

Parameter write initiated.

Address          : 0x96
Requested value  : 0x4321

LSB received     : 0x21
MSB received     : 0x43

Acknowledgement  : CONFIRMED
Operation status : ENDAT_OK

The user should also be able to inspect the pending operation using:
endat> pending

Distinguish individual protocol transaction clocks from the total logical clocks consumed by a complete parameter operation involving multiple transactions.
11. Status command
Implement:
endat> status

Example output:
==================================================
                 Simulation status
==================================================

Encoder session       : ACTIVE
Synchronization       : SEMAPHORE

Selected memory range : 0xA1

AI1 enabled           : YES
AI1 MRS               : 0x41
AI1 type              : DIAGNOSIS

AI2 enabled           : YES
AI2 MRS               : 0x52
AI2 type              : ACCELERATION

Last BUSY observation : LOW
Pending operation     : NONE

Trace                 : OFF
Manual stepping       : OFF

Last transaction      : TX_POSITION_WITH_INFO
Last clock count      : 109
Last status           : ENDAT_OK

Report actual runtime state.

Distinguish unobserved, stale and current BUSY information where relevant.
12. MRS command
Implement:
endat> mrs

Display supported additional information selections using the existing MRS enumerations.

At minimum:
MRS	Description
0x40	AI1 NOP
0x41	AI1 diagnosis
0x45	AI1 memory acknowledgement LSB
0x46	AI1 memory acknowledgement MSB
0x47	AI1 MRS acknowledgement
0x4C	AI1 temperature
0x4F	Disable AI1
0x50	AI2 NOP
0x51	AI2 commutation
0x52	AI2 acceleration
0x5F	Disable AI2
Clearly distinguish simulated supported selections from reserved or unsupported selections.
13. Trace and manual stepping
Preserve the existing bit-by-bit logging implementation.

Allow changing logging and stepping behavior while the simulation is running.
endat> trace on
endat> position

Example output:
CLOCK    TRANSMITTER    PHASE       DATA
----------------------------------------
1        MASTER         COMMAND      0
2        MASTER         COMMAND      0
3        MASTER         COMMAND      0
4        MASTER         COMMAND      1
5        MASTER         COMMAND      1
6        MASTER         COMMAND      1
7        ENCODER        POSITION     1
...

Support:
endat> trace off
endat> step on
endat> step off

When stepping is enabled, one Enter press should authorize exactly one logical communication clock.

Ensure command-line input and manual stepping consume their respective input correctly.

The command interpreter and transport must handle EOF cleanly.
14. Fix BUSY issue 1 — Memory-range selection during BUSY
The existing transportation implementation checks the previously observed BUSY condition before transmitting parameter commands or selecting a memory range.

However, if BUSY becomes asserted during an EnDat 2.2 memory-range selection response, the master currently proceeds with the MRS supplement.

The following sequence previously reproduced the problem:
1. Start a simulation with one initial BUSY response.
2. Enable AI1 using MRS 0x40.
3. Request an ordinary memory-range selection using MRS 0xA1.
4. Receive BUSY during the position response.
5. Observe that the memory-range supplement is transmitted.
Review whether the ordinary memory selection should be deferred under the documented protocol and the existing simulation model.

Implement a consistent BUSY policy for memory operations.

Requirements:
- Respect BUSY for applicable parameter memory operations.
- Distinguish ordinary memory selection from AI configuration.
- Preserve the ability to configure additional information required for observing BUSY.
- Maintain synchronization between the master and simulated encoder.
- Avoid leaving the encoder waiting indefinitely for a missing supplement.
- Preserve the previously selected memory range when an operation is rejected.
- Allow subsequent retry after BUSY clears.
Modify the encoder minimally if required to model the agreed BUSY behavior.

Add a regression test for this exact sequence.
15. Fix BUSY issue 2 — Permanently latched BUSY condition
The current implementation maintains:
static bool last_busy;

The value is updated only when additional information is received.

The following sequence previously reproduced an issue:
1. Enable AI1.
2. Receive BUSY while disabling AI1.
3. Both AI channels become disabled.
4. Execute subsequent position commands without additional information.
5. Attempt a parameter operation.
6. The master continues returning ENDAT_ERR_BUSY.
The master has lost its ability to observe whether BUSY has cleared.

Implement a deterministic recovery mechanism.

Recommended approach:
- Detect when BUSY was previously asserted and no active channel can provide an updated observation.
- Temporarily enable a suitable supported additional information channel.
- Poll position information to obtain an updated BUSY observation.
- Use a bounded number of polling attempts.
- Restore the previous AI configuration when safe.
- Return an appropriate BUSY or timeout status if readiness cannot be established.
Preserve synchronization throughout the recovery procedure.

Do not silently treat an unavailable BUSY observation as confirmation that the encoder is ready.

Add regression tests covering:
- BUSY asserted while disabling AI1.
- BUSY asserted while disabling AI2.
- BUSY asserted while disabling the last active channel.
- Successful recovery when BUSY clears.
- Persistent BUSY conditions.
- Parameter access after successful recovery.
16. Error reporting and continuation
Implement readable status strings for existing error codes.

For example:
const char *endat_status_string(endat_status_e status);

Example output:
endat> write22 0x96 0x1234

Status: ENDAT_ERR_BUSY
Encoder memory is currently busy.

Handle:
- Invalid command syntax.
- Invalid arguments.
- Unsupported MRS codes.
- Pending operations.
- BUSY conditions.
- CRC errors.
- Acknowledgement mismatches.
- Communication timeouts.
- Unexpected encoder termination.
- Incomplete transactions.
Ensure recoverable errors allow the interactive session to continue.
17. Clean termination
Support:
exit
quit
Ctrl+D
Ctrl+C

Terminate the encoder process and release Linux IPC resources.

Ensure:
- No zombie processes.
- No persistent shared memory objects.
- No indefinite blocking during shutdown.
- No unsafe cleanup operations inside asynchronous signal handlers.
Use bounded shutdown waiting when necessary.
18. Suggested project organization
Preserve the current project organization and introduce a dedicated CLI module if appropriate.
project/
├── Makefile
├── main.c
├── cli.c
├── cli.h
├── simulation.h
├── encoder.c
├── endat_pack.c
├── endat_pack.h
├── endat_transport.c
├── endat_transport.h
└── tests/
    ├── test_endat.c
    ├── test_transport.c
    └── test_cli.c

Recommended responsibilities:
File	Responsibility
main.c	Startup, interactive loop and shutdown
cli.c	Input parsing, command execution and output formatting
cli.h	CLI declarations
endat_pack.c	Existing packing and unpacking
endat_transport.c	Existing communication and BUSY corrections
encoder.c	Existing simulation and necessary BUSY model corrections
simulation.h	IPC definitions and runtime configuration accessors
Avoid placing terminal parsing logic inside protocol encoding functions.

Keep the implementation understandable and avoid excessive abstraction.
19. Testing requirements
Preserve existing regression tests and add targeted tests for the new functionality.
Command parser tests
- All eight supported EnDat commands.
- Decimal and hexadecimal arguments.
- Minimum and maximum valid values.
- Negative values.
- Invalid hexadecimal values.
- Excessively large numbers.
- Missing arguments.
- Extra arguments.
- Empty input.
- Unknown commands.
- Excessively long input lines.
Interactive integration tests
Verify an actual command sequence through redirected standard input.

For example:
./endat_sim <<EOF
select 0xA1
write 0x96 0xABCD
read 0x96
select22 0x41
select22 0x52
position22
status
exit
EOF

Verify that:
- Written and received values match.
- Both AI configurations persist.
- The encoder session persists between commands.
- Invalid commands do not terminate the application.
- Trace can be enabled and disabled.
- Manual stepping works.
- Shutdown completes correctly.
EnDat 2.2 integration tests
- Interactive parameter read.
- Interactive parameter write.
- Complete LSB and MSB acknowledgement.
- Incorrect acknowledgement.
- Missing acknowledgement.
- BUSY recovery.
- Restoration of previous additional information configuration.
- Switching between EnDat 2.1 and 2.2.
- Repeated commands throughout one session.
Update the Makefile to support:
make
make run
make test
make clean

Ensure make test executes automatically without waiting for interactive keyboard input.

Compile using existing strict compiler flags.

Execute all regression tests and report actual results.
20. Explicit scope restrictions
The following features are reserved for future iterations:
- Atomic synchronization.
- Busy-waiting synchronization.
- CPU affinity.
- Configurable communication frequency.
- Performance benchmarking.
- Timing optimization.
- CRC optimization.
- Real-time scheduling.
- SPI implementation.
- GPIO implementation.
- CLB implementation.
- Additional physical clock periods.
- Additional protocol command implementation.
Preserve the existing deterministic semaphore-based execution model.
21. Coding style
This project is part of my bachelor's thesis, and I must understand and explain its implementation.

Follow these requirements:
- Use standard C11 and POSIX functions.
- Preserve existing naming conventions.
- Prefer readable loops and conditional statements.
- Avoid unnecessary function pointers.
- Avoid complex command-dispatch frameworks.
- Avoid unnecessary dynamic memory allocation.
- Keep CLI-specific functionality separate from protocol functionality.
- Document state changes and BUSY recovery procedures.
- Reuse existing functions and structures.
- Avoid unrelated refactoring.
- Explain any architectural modifications.
22. Expected final deliverables
After completing the implementation, provide:
1. A list of created and modified files.
2. An explanation of the interactive command parser.
3. An explanation of how user commands become EnDat transactions.
4. An explanation of persistent session state.
5. An explanation of both BUSY corrections.
6. An explanation of automatic parameter acknowledgement handling.
7. Compilation and execution instructions.
8. A complete list of available terminal commands.
9. Actual regression and integration test results.
10. Remaining limitations and simulation assumptions.
Complete the implementation and verify the application through execution.