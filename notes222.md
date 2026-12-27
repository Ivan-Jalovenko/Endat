1. Project context
I am developing a bachelor's thesis project implementing the EnDat communication protocol for the TMS320F28379D microcontroller.

Before implementing communication on physical hardware, I want to develop a Linux-based simulation using POSIX shared memory and semaphores.

The packing and unpacking layer has already been implemented and tested. Your task is to implement the transportation layer and simulated encoder, integrating them with the existing implementation.

The main development priorities are:
- Simplicity.
- Readability.
- Deterministic execution.
- Ease of debugging.
- Preparation for future hardware implementation.
- Understanding the implementation from an educational perspective.
Avoid unnecessary abstractions and premature optimization.
2. Existing implementation
Inspect the existing project files before making changes.
File	Responsibility
endat_pack.c	Packing, unpacking and CRC calculation
endat_pack.h	Protocol constants, structures and enumerations
endat_transport.h	Transportation data structure
test_endat.c	Existing regression tests
Preserve the existing packing and unpacking implementation wherever possible.

The following functions already exist:
endat_status_e endat_pack(
    const endat_packet_t *packet,
    endat_transport_t *request);

endat_status_e endat_unpack(
    endat_packet_t *packet,
    const endat_transport_t *response);

endat_crc_status_e endat_calculate_crc(
    uint64_t payload,
    uint16_t nbits,
    uint16_t *crc);

Reuse these functions.

If missing, introduce the following member into endat_transport_t:
uint16_t rx_expected_nbits;

Populate it inside endat_pack() according to the expected response length.

Maintain the distinction between:
- rx_expected_nbits — expected number of received bits.
- rx_response_nbits — actual number of received bits.
3. Supported commands
Implement transportation and encoder simulation for the following EnDat 2.1 commands.
Command	Hex	TX bits	RX bits
ENDAT_CMD_TX_POSITION	0x07	6	42
ENDAT_CMD_SELECT_MEMORY	0x0E	30	30
ENDAT_CMD_RX_PARAMETERS	0x1C	30	30
ENDAT_CMD_TX_PARAMETERS	0x23	30	30
The existing encoder configuration uses:
#define ENDAT_SINGLE_TURN_BITS 19U
#define ENDAT_MULTI_TURN_BITS  16U
#define ENDAT_POSITION_BITS    35U
#define ENDAT_CRC_BITS          5U

Reuse existing constants instead of duplicating them.

EnDat 2.2 functionality will be implemented in a later development stage.
4. Simulation architecture
Implement two independent Linux processes.
Master process
Responsible for:
- Creating shared memory.
- Initializing semaphores.
- Creating the encoder process using fork().
- Preparing commands using the existing packing function.
- Controlling communication progression.
- Transmitting individual bits.
- Receiving individual bits.
- Printing communication information.
- Calling the existing unpacking function.
- Terminating the encoder process.
- Cleaning up Linux IPC resources.
Encoder process
Responsible for:
- Waiting for authorization from the master.
- Receiving individual command bits.
- Decoding received commands.
- Generating simulated encoder data.
- Calculating CRC.
- Transmitting individual response bits.
- Maintaining simulated encoder memory.
- Terminating cleanly when requested.
Use one executable that creates both processes.

The encoder must independently decode the command from received bits. It must not access the master's packet or transport structure to determine which command was transmitted.
5. Communication architecture
Use POSIX mechanisms:
- shm_open()
- ftruncate()
- mmap()
- fork()
- sem_init()
- sem_wait()
- sem_post()
- sem_destroy()
- waitpid()
- munmap()
- shm_unlink()
Use two unnamed, process-shared POSIX semaphores initialized inside shared memory.

The expected architecture is:
#chatgpt-mermaid-_r_uo_{font-family:-apple-system-body,ui-sans-serif,-apple-system,system-ui,Segoe UI,Helvetica,Apple Color Emoji,Arial,sans-serif,Segoe UI Emoji,Segoe UI Symbol;font-size:16px;fill:rgb(237, 237, 237);}@keyframes edge-animation-frame{from{stroke-dashoffset:0;}}@keyframes dash{to{stroke-dashoffset:0;}}#chatgpt-mermaid-_r_uo_ .edge-animation-slow{stroke-dasharray:9,5!important;stroke-dashoffset:900;animation:dash 50s linear infinite;stroke-linecap:round;}#chatgpt-mermaid-_r_uo_ .edge-animation-fast{stroke-dasharray:9,5!important;stroke-dashoffset:900;animation:dash 20s linear infinite;stroke-linecap:round;}#chatgpt-mermaid-_r_uo_ .error-icon{fill:rgb(48, 48, 48);}#chatgpt-mermaid-_r_uo_ .error-text{fill:rgb(237, 237, 237);stroke:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ .edge-thickness-normal{stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .edge-thickness-thick{stroke-width:3.5px;}#chatgpt-mermaid-_r_uo_ .edge-pattern-solid{stroke-dasharray:0;}#chatgpt-mermaid-_r_uo_ .edge-thickness-invisible{stroke-width:0;fill:none;}#chatgpt-mermaid-_r_uo_ .edge-pattern-dashed{stroke-dasharray:3;}#chatgpt-mermaid-_r_uo_ .edge-pattern-dotted{stroke-dasharray:2;}#chatgpt-mermaid-_r_uo_ .marker{fill:rgb(175, 175, 175);stroke:rgb(175, 175, 175);}#chatgpt-mermaid-_r_uo_ .marker.cross{stroke:rgb(175, 175, 175);}#chatgpt-mermaid-_r_uo_ svg{font-family:-apple-system-body,ui-sans-serif,-apple-system,system-ui,Segoe UI,Helvetica,Apple Color Emoji,Arial,sans-serif,Segoe UI Emoji,Segoe UI Symbol;font-size:16px;}#chatgpt-mermaid-_r_uo_ p{margin:0;}#chatgpt-mermaid-_r_uo_ .label{font-family:-apple-system-body,ui-sans-serif,-apple-system,system-ui,Segoe UI,Helvetica,Apple Color Emoji,Arial,sans-serif,Segoe UI Emoji,Segoe UI Symbol;color:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ .cluster-label text{fill:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ .cluster-label span{color:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ .cluster-label span p{background-color:transparent;}#chatgpt-mermaid-_r_uo_ .label text,#chatgpt-mermaid-_r_uo_ span{fill:rgb(237, 237, 237);color:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ .node rect,#chatgpt-mermaid-_r_uo_ .node circle,#chatgpt-mermaid-_r_uo_ .node ellipse,#chatgpt-mermaid-_r_uo_ .node polygon,#chatgpt-mermaid-_r_uo_ .node path{fill:rgb(9, 23, 44);stroke:rgb(31, 78, 148);stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .rough-node .label text,#chatgpt-mermaid-_r_uo_ .node .label text,#chatgpt-mermaid-_r_uo_ .image-shape .label,#chatgpt-mermaid-_r_uo_ .icon-shape .label{text-anchor:middle;}#chatgpt-mermaid-_r_uo_ .node .katex path{fill:#000;stroke:#000;stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .rough-node .label,#chatgpt-mermaid-_r_uo_ .node .label,#chatgpt-mermaid-_r_uo_ .image-shape .label,#chatgpt-mermaid-_r_uo_ .icon-shape .label{text-align:center;}#chatgpt-mermaid-_r_uo_ .node.clickable{cursor:pointer;}#chatgpt-mermaid-_r_uo_ .root .anchor path{fill:rgb(175, 175, 175)!important;stroke-width:0;stroke:rgb(175, 175, 175);}#chatgpt-mermaid-_r_uo_ .arrowheadPath{fill:rgb(175, 175, 175);}#chatgpt-mermaid-_r_uo_ .edgePath .path{stroke:rgb(175, 175, 175);stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .flowchart-link{stroke:rgb(175, 175, 175);fill:none;}#chatgpt-mermaid-_r_uo_ .edgeLabel{background-color:rgb(0, 0, 0);text-align:center;}#chatgpt-mermaid-_r_uo_ .edgeLabel p{background-color:rgb(0, 0, 0);}#chatgpt-mermaid-_r_uo_ .edgeLabel rect{opacity:0.5;background-color:rgb(0, 0, 0);fill:rgb(0, 0, 0);}#chatgpt-mermaid-_r_uo_ .labelBkg{background-color:rgba(0, 0, 0, 0.5);}#chatgpt-mermaid-_r_uo_ .cluster rect{fill:rgb(48, 48, 48);stroke:rgba(255, 255, 255, 0.15);stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .cluster text{fill:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ .cluster span{color:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ div.mermaidTooltip{position:absolute;text-align:center;max-width:200px;padding:2px;font-family:-apple-system-body,ui-sans-serif,-apple-system,system-ui,Segoe UI,Helvetica,Apple Color Emoji,Arial,sans-serif,Segoe UI Emoji,Segoe UI Symbol;font-size:12px;background:rgb(48, 48, 48);border:1px solid rgba(255, 255, 255, 0.15);border-radius:2px;pointer-events:none;z-index:100;}#chatgpt-mermaid-_r_uo_ .flowchartTitleText{text-anchor:middle;font-size:18px;fill:rgb(237, 237, 237);}#chatgpt-mermaid-_r_uo_ rect.text{fill:none;stroke-width:0;}#chatgpt-mermaid-_r_uo_ .icon-shape,#chatgpt-mermaid-_r_uo_ .image-shape{background-color:rgb(0, 0, 0);text-align:center;}#chatgpt-mermaid-_r_uo_ .icon-shape p,#chatgpt-mermaid-_r_uo_ .image-shape p{background-color:rgb(0, 0, 0);padding:2px;}#chatgpt-mermaid-_r_uo_ .icon-shape .label rect,#chatgpt-mermaid-_r_uo_ .image-shape .label rect{opacity:0.5;background-color:rgb(0, 0, 0);fill:rgb(0, 0, 0);}#chatgpt-mermaid-_r_uo_ .label-icon{display:inline-block;height:1em;overflow:visible;vertical-align:-0.125em;}#chatgpt-mermaid-_r_uo_ .node .label-icon path{fill:currentColor;stroke:revert;stroke-width:revert;}#chatgpt-mermaid-_r_uo_ .node .neo-node{stroke:rgb(31, 78, 148);}#chatgpt-mermaid-_r_uo_ [data-look="neo"].node rect,#chatgpt-mermaid-_r_uo_ [data-look="neo"].cluster rect,#chatgpt-mermaid-_r_uo_ [data-look="neo"].node polygon{stroke:url(#chatgpt-mermaid-_r_uo_-gradient);filter:drop-shadow( 1px 2px 2px rgba(185,185,185,1));}#chatgpt-mermaid-_r_uo_ [data-look="neo"].swimlane.cluster rect{filter:none;}#chatgpt-mermaid-_r_uo_ [data-look="neo"].node path{stroke:url(#chatgpt-mermaid-_r_uo_-gradient);stroke-width:1px;}#chatgpt-mermaid-_r_uo_ [data-look="neo"].node .outer-path{filter:drop-shadow( 1px 2px 2px rgba(185,185,185,1));}#chatgpt-mermaid-_r_uo_ [data-look="neo"].node .neo-line path{stroke:rgb(31, 78, 148);filter:none;}#chatgpt-mermaid-_r_uo_ [data-look="neo"].node circle{stroke:url(#chatgpt-mermaid-_r_uo_-gradient);filter:drop-shadow( 1px 2px 2px rgba(185,185,185,1));}#chatgpt-mermaid-_r_uo_ [data-look="neo"].node circle .state-start{fill:#000000;}#chatgpt-mermaid-_r_uo_ [data-look="neo"].icon-shape .icon{fill:url(#chatgpt-mermaid-_r_uo_-gradient);filter:drop-shadow( 1px 2px 2px rgba(185,185,185,1));}#chatgpt-mermaid-_r_uo_ [data-look="neo"].icon-shape .icon-neo path{stroke:url(#chatgpt-mermaid-_r_uo_-gradient);filter:drop-shadow( 1px 2px 2px rgba(185,185,185,1));}#chatgpt-mermaid-_r_uo_ .node text{font-size:14px;font-weight:600;letter-spacing:normal;fill:rgb(153, 206, 255);}#chatgpt-mermaid-_r_uo_ .edgeLabels text{font-size:13px;font-weight:600;letter-spacing:-0.08px;fill:rgb(153, 206, 255);}#chatgpt-mermaid-_r_uo_ .node tspan[font-weight="normal"],#chatgpt-mermaid-_r_uo_ .edgeLabels tspan[font-weight="normal"]{font-weight:600;}#chatgpt-mermaid-_r_uo_ .edgeLabel .label rect{opacity:1;rx:13px;ry:13px;fill:rgb(0, 14, 26);stroke:rgb(26, 62, 95);stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .node rect,#chatgpt-mermaid-_r_uo_ .node circle,#chatgpt-mermaid-_r_uo_ .node ellipse,#chatgpt-mermaid-_r_uo_ .node polygon,#chatgpt-mermaid-_r_uo_ .node path{fill:rgb(0, 40, 77);stroke:rgba(255, 255, 255, 0.1);stroke-width:1px;}#chatgpt-mermaid-_r_uo_ .node rect{rx:16px;ry:16px;}#chatgpt-mermaid-_r_uo_ .mermaid-decision .label-container{fill:rgb(0, 14, 26);stroke:rgb(26, 62, 95);stroke-dasharray:2px,2px;}#chatgpt-mermaid-_r_uo_ .edgePaths .flowchart-link{stroke:rgb(175, 175, 175);stroke-width:1px;stroke-linecap:round;stroke-linejoin:round;}#chatgpt-mermaid-_r_uo_ .marker{fill:rgb(175, 175, 175);stroke:rgb(175, 175, 175);}#chatgpt-mermaid-_r_uo_ :root{--mermaid-font-family:-apple-system-body,ui-sans-serif,-apple-system,system-ui,Segoe UI,Helvetica,Apple Color Emoji,Arial,sans-serif,Segoe UI Emoji,Segoe UI Symbol;}Master processEncoder processPOSIX shared memoryConsole loggingRead and write DATARead and write DATAencoder_stepstep_complete




6. Shared memory structure
Use a structure similar to the following:
typedef struct {
    /* Simulated physical DATA line */
    bool data;

    /* Communication direction */
    bool master_transmitting;

    /* Process synchronization */
    sem_t encoder_step;
    sem_t step_complete;

    /* Simulation termination */
    bool shutdown;

} endat_shared_t;

Minor changes are permitted when technically necessary. Explain any changes.

Shared memory should contain communication-line information and synchronization resources.

Do not place complete endat_packet_t or endat_transport_t instances inside shared memory.

Each process should maintain its own private variables, counters and transmission buffers.
7. Clock and deterministic execution
There is no physical clock generator during this development stage.

The master controls a logical clock through semaphore synchronization.

One completed synchronization cycle represents one simulated clock period.
sem_post(&shared->encoder_step);
sem_wait(&shared->step_complete);

clock_count++;

The encoder executes exactly one communication operation per synchronization cycle.

The master must wait until the encoder completes its operation before advancing to the next bit.

Do not introduce:
- A separate PWM process.
- Python scripts.
- Pipes.
- Physical clock frequencies.
- Artificial timing delays.
- SPI peripherals.
- GPIO operations.
- Additional threads.
The simulation should run as quickly as synchronization permits.

Provide an optional manual stepping mode in which pressing Enter advances the simulation by one logical clock period.
8. Master transmission implementation
Implement a public transportation function:
endat_status_e endat_transfer(
    endat_transport_t *transport);

Use the existing transportation structure.

All meaningful fields are right-aligned.

During transmission, the master sends the highest meaningful bit first.

For example:
transport->tx_command = 0x07;
transport->tx_command_nbits = 6;

The transmitted sequence must be:
000111

The basic transmission logic should be equivalent to:
shared->master_transmitting = true;

for (uint16_t i = transport->tx_command_nbits;
     i > 0;
     i--)
{
    shared->data =
        (transport->tx_command >> (i - 1U)) & 1U;

    sem_post(&shared->encoder_step);
    sem_wait(&shared->step_complete);

    clock_count++;

    /* Log current transmission */
}

Implement appropriate error handling around the Linux synchronization operations.

Keep the transmission loop simple and understandable.
9. Master reception implementation
After transmitting all meaningful request bits, the master changes communication direction.
shared->master_transmitting = false;

transport->rx_response = 0;
transport->rx_response_nbits = 0;

The master then authorizes the encoder to transmit one response bit per logical clock period.

The basic reception logic should be equivalent to:
for (uint16_t i = 0;
     i < transport->rx_expected_nbits;
     i++)
{
    sem_post(&shared->encoder_step);
    sem_wait(&shared->step_complete);

    transport->rx_response =
        (transport->rx_response << 1U)
        | shared->data;

    transport->rx_response_nbits++;

    clock_count++;

    /* Log current reception */
}

Validate field lengths before transmission and reception to prevent invalid shifts and storage overflow.

After successful reception, pass the completed transportation structure to endat_unpack().
10. Encoder implementation
The encoder should operate approximately as follows:
while (true)
{
    sem_wait(&shared->encoder_step);

    if (shared->shutdown)
        break;

    if (shared->master_transmitting)
    {
        encoder_receive_bit(shared->data);
    }
    else
    {
        shared->data = encoder_transmit_bit();
    }

    sem_post(&shared->step_complete);
}

The encoder should maintain private information such as:
uint32_t received_command;
uint16_t received_bits;

uint64_t response;
uint16_t response_nbits;
uint16_t transmitted_bits;

The encoder must:
1. Collect the first six command bits.
2. Determine which command was received.
3. Determine whether another 24 request bits are expected.
4. Collect any remaining address and parameter bits.
5. Prepare the appropriate response.
6. Transmit the response one bit at a time.
7. Reset its transaction state after completing transmission.
Persistent encoder memory must remain available between transactions.

Avoid implementing a complicated generic state machine. Simple counters, conditional statements and small functions are sufficient.
11. Encoder response generation
11.1. Transmit position
Generate random position information within the following ranges.
Field	Minimum	Maximum
Single-turn	0	524287
Multiturn	0	65535
Use a configurable or fixed random seed to allow reproducible testing.

Construct the response in transmission order.
Field	Width	Transmission order
Start bit	1	Logical 1
F1	1	Initially 0
Single-turn position	19	LSB first
Multiturn position	16	LSB first
CRC	5	MSB first
Total response length is 42 bits.

Use the existing CRC calculation function.

The CRC calculation must include F1 and all 35 position bits in their wire order. Exclude the start bit and CRC itself.
11.2. Select memory
Decode the received MRS code and store the selected simulated memory range.

Generate a response containing:
- Start bit.
- Eight-bit MRS acknowledgement.
- Sixteen-bit filler.
- Five-bit CRC.
Total response length is 30 bits.
11.3. Receive parameters
Decode the address and parameter transmitted by the master.

Store the parameter in simulated encoder memory.

Generate an acknowledgement containing the received address and parameter value, including the correct CRC.
11.4. Transmit parameters
Decode the requested address.

Read the corresponding value from simulated encoder memory.

Generate a response containing:
- Start bit.
- Eight-bit address.
- Sixteen-bit parameter value.
- Five-bit CRC.
Use a simple simulated memory representation. Document any assumptions regarding supported memory ranges and initial values.

The goal is to verify communication behavior with the existing implementation. Complete manufacturer-specific memory emulation is outside the current scope.
12. Simplifications for this development stage
The following protocol features are intentionally postponed:
- Initial opening clock periods.
- Turnaround clock periods.
- Blank or spacer bits.
- Encoder calculation delays.
- Waiting for a delayed start bit.
- Electrical transmitter-enable behavior.
- Rising and falling clock-edge simulation.
- Propagation-delay compensation.
- Recovery times.
- EnDat 2.2 additional information.
- Command supplements.
The encoder should provide its start bit immediately on the first receive clock.

The expected number of logical clock periods is therefore:
Command	TX	RX	Total
Transmit position	6	42	48
Select memory	30	30	60
Receive parameters	30	30	60
Transmit parameters	30	30	60
13. Console monitoring
All normal console output should be handled by the master process.

Provide a readable communication trace similar to:
=================================================
             EnDat Linux Simulation
=================================================

Command      : ENDAT_CMD_TX_POSITION
TX length    : 6
RX expected  : 42

CLOCK   TRANSMITTER   DATA   TX_COUNT   RX_COUNT
-------------------------------------------------
1       MASTER         0        1          0
2       MASTER         0        2          0
3       MASTER         0        3          0
4       MASTER         1        4          0
5       MASTER         1        5          0
6       MASTER         1        6          0
-------------------------------------------------
7       ENCODER        1        6          1
8       ENCODER        0        6          2
9       ENCODER        1        6          3
...
48      ENCODER        0        6         42
-------------------------------------------------

TX field       : ...
RX field       : ...
Received bits  : 42

Single-turn    : ...
Multiturn      : ...
Error flag     : ...
CRC            : ...
Status         : ENDAT_OK

Print each bit after the corresponding synchronization cycle has completed.

Support disabling per-bit logging for automated tests and repeated communication.
14. Project organization
Use the following suggested project structure.
project/
├── main.c
├── endat_pack.c
├── endat_pack.h
├── endat_transport.c
├── endat_transport.h
├── encoder.c
├── simulation.h
├── test_endat.c
├── test_transport.c
└── Makefile

File	Responsibility
main.c	Application, process creation and cleanup
endat_pack.c	Existing packing, unpacking and CRC
endat_pack.h	Existing protocol definitions
endat_transport.c	Master bit transmission and reception
endat_transport.h	Transportation structure and API
encoder.c	Simulated encoder implementation
simulation.h	Linux IPC definitions and simulation declarations
test_endat.c	Existing regression tests
test_transport.c	New communication integration tests
Makefile	Compilation and execution
Keep Linux-specific dependencies out of the packing implementation.
15. Error handling
Implement basic error handling for:
- Null pointers.
- Unsupported commands.
- Invalid transmission lengths.
- Invalid reception lengths.
- Shared memory initialization failures.
- Semaphore initialization failures.
- Failed process creation.
- Interrupted semaphore operations.
- Unexpected encoder termination.
- Failed communication synchronization.
Prevent indefinite blocking if the encoder terminates unexpectedly.

Use POSIX semaphore timeouts for detecting stalled communication where appropriate. These are software safeguards and should remain independent of simulated EnDat timing.

Support clean termination and release all allocated IPC resources.

Ensure repeated execution does not leave stale shared memory objects or zombie processes.
16. Testing requirements
Preserve and run existing regression tests.

Create additional integration tests covering:
Test	Expected behavior
Position request	Exactly 48 logical clocks
Memory selection	Exactly 60 logical clocks
Parameter write	Exactly 60 logical clocks
Parameter read	Exactly 60 logical clocks
Write followed by read	Same parameter value returned
Random position	Correct decoded position
Minimum position	Correct decoding of zero
Maximum position	Correct decoding of both maximum values
CRC verification	Successful validation of generated replies
Repeated transactions	No stale transmission information
Invalid length	Appropriate error status
Unexpected encoder termination	No indefinite blocking
Normal shutdown	IPC resources successfully released
For position tests, use reproducible expected values that the test can verify independently of the received frame.

Run at least 1,000 consecutive successful position requests without per-bit console output.
17. Compilation requirements
Use C11 and GCC on Linux.

Provide a Makefile supporting:
make
make run
make test
make clean

Support execution modes equivalent to:
./endat_sim

Normal execution with communication logging.
./endat_sim --step

Manual execution with one logical clock per Enter press.
./endat_sim --quiet

Execution without individual bit logging.

Compile using appropriate warning flags, including:
-std=c11 -Wall -Wextra -Werror -pthread

18. Coding style and educational requirements
This project is part of my bachelor's thesis. I must understand what every important part of the implementation does.

Follow these requirements:
- Prefer ordinary C functions, loops and conditional statements.
- Use descriptive variable and function names.
- Avoid function pointers unless genuinely necessary.
- Avoid unnecessary generic frameworks.
- Avoid unnecessary dynamic memory allocation.
- Avoid excessive helper functions.
- Avoid premature performance optimization.
- Avoid complicated state machines where simple loops are sufficient.
- Explain the purpose of each semaphore.
- Document which process owns and modifies each shared variable.
- Document communication direction changes.
- Explain how individual bits are inserted and extracted.
- Clearly document all simulation simplifications.
- Preserve existing tested functionality.
19. Expected final explanation
After implementing and testing the project, provide:
1. A summary of all created and modified files.
2. An explanation of process creation and shared memory initialization.
3. An explanation of why two semaphores are required.
4. A walkthrough of the first six transmitted command bits.
5. A walkthrough of encoder response generation.
6. An explanation of how reception and unpacking work.
7. An explanation of how both processes terminate.
8. Compilation and execution instructions.
9. Actual test results.
10. Known limitations and implementation assumptions.
Include a small sequence diagram showing how one master transmission bit and one encoder response bit are exchanged.

Implement the project completely within the described scope and verify that it compiles and executes successfully.