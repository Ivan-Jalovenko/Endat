# EnDat 2.2 simulation

The master and encoder still exchange one DATA bit per completed semaphore handshake. The codec and the simulation both use right-aligned integers. The master shifts down from the most significant meaningful bit when transmitting and shifts each captured bit into the bottom of its receive field.

## Transaction phases

The encoder collects the mode command in `RX_COMMAND` and determines its length after the first six bits. It enters `TX_MAIN` when the master changes direction. For an EnDat 2.2 command it then visits `TX_AI2` and `TX_AI1` when those channels are enabled. Each phase has a separate scalar buffer and bit counter. Commands 0x09, 0x1B and 0x24 end in `RX_SUPPLEMENT`, then return to `RX_COMMAND`. The encoder keeps its own persistent configuration and parameter memory. The shared memory still carries only line state and synchronization, including an encoder phase-error flag for the simulation.

As an example, with both channels active, 0x38 clocks out six command bits, 43 main reply bits, 30 AI2 bits and 30 AI1 bits. Each AI block begins with LOW. The main CRC covers the wire levels of F1 and F2 and all position bits. Each AI CRC covers its own 24-bit payload. Start/leading bits and the received CRC bits are outside their respective CRC payloads. Application error flags are logical errors. F1 is active-high and F2 is active-low on DATA.

An 0x09 transaction selecting AI2 NOP sends the six-bit command, captures the position and any previously enabled AI blocks, and finally sends the supplement `1 01010000`. The encoder applies the selection when it receives the last supplement bit. The master commits the corresponding selection after that bit completes. A later command receives AI2. A failed transfer after clocking begins makes the session unusable until restarted because the peers may be in different phases.

## Simulated values and acknowledgements

| Selection | Payload model |
|---|---|
| AI1 or AI2 NOP | Zero data bytes, with status and a channel-specific identifier |
| Diagnosis | Raw word `0x125A` |
| Temperature 1 | Raw word `0x0032` |
| Commutation | Raw word `0x3456` |
| Acceleration | Raw word `0x0078` |
| MRS acknowledgement | Last selected parameter memory range in the address/data byte, with zero filler |
| Memory acknowledgement LSB or MSB | Parameter address followed by the corresponding byte of the last completed EnDat 2.2 parameter operation |

The simulator uses WRN=0 and RM=1. The transmitted five-bit identifier uses the low five bits of the selected AI MRS code. Sensor words are fixtures without physical units. Parameter transfers use the existing zero-initialized memory banks. The general MRS selection acknowledges the selected memory bank separately from the configuration of AI channels.

## Parameter integrity and completion

The packer saves the intended command, address or MRS, and write value separately from the encoded fields. The master validates the prepared bits against those operands before the first clock.

When AI reports BUSY, keep polling with the position-only command until an AI block reports BUSY clear. A parameter mode command can reveal BUSY in its reply before sending its supplement. In that case this simulation ends the exchange at the last response bit. The encoder expects a new command and the master verifies that boundary before returning `ENDAT_ERR_BUSY`. An idle encoder with no acknowledgement sends an AI1 NOP with BUSY clear. This fallback and the exact behavior when BUSY first appears inside a parameter exchange are simulation conventions. The public documentation establishes the rule to wait until BUSY is clear before accessing memory. [HEIDENHAIN protocol overview, parameter transmission sequence](https://www.heidenhain.us/addl-materials/enews/stories_1012/EnDat.pdf#page=13)

A complete parameter exchange puts the operation in `ENDAT_ERR_ACK_PENDING`. Read the result with `endat_sim_parameter_result()`. Request AI1 LSB (0x45) and MSB (0x46) in later exchanges and inspect the resulting status. The master checks the address and saved memory range, validates write bytes against the original value, and assembles read bytes in either order. The position reply that precedes a new supplement cannot acknowledge that operation. The encoder replaces the previous acknowledgement when it receives the new supplement. The wire format in this model has no transaction ID or range in its acknowledgement bytes, so it relies on one outstanding operation, stable bank selection, and this replacement rule. There is no modeled EEPROM latency in ordinary operation.

After 16 subsequent EnDat 2.2 replies without both bytes, the result becomes `ENDAT_ERR_ACK_MISSING`. A timeout reporting missing acknowledgement does not determine whether a write happened. The simulator never retries a write. In-flight parameter operations and AI configuration reset on session restart.

A position-only CRC error is recoverable if the encoder has returned to the next-command boundary. Synchronization loss or an interrupted supplement requires restarting the session. `transaction_complete` describes successful framing of the current exchange, and the parameter result describes a separate acknowledgement outcome. Standalone codec fixtures can still decode captured replies directly.

## Interactive master

On Linux, use `make` and `./endat_sim` (or `make run`). Trace and manual stepping start off. The switches `--trace`, `--quiet`, and `--step` set the initial modes. Run `make test` for the noninteractive regression suite.

| Commands | Purpose |
|---|---|
| `position`, `position22` | Read position in EnDat 2.1 or 2.2 |
| `select <mrs>`, `select22 <mrs>` | Select a memory range or, with `select22`, configure AI |
| `write <address> <value>`, `write22 <address> <value>` | Write and confirm a parameter |
| `read <address>`, `read22 <address>` | Read and confirm a parameter |
| `help`, `status`, `mrs`, `pending` | Show commands, runtime state, supported selections, or the latest acknowledgement |
| `trace on`, `trace off`, `step on`, `step off` | Change logging and manual stepping during the session |
| `exit`, `quit` | Stop the session and reap the encoder. EOF and Ctrl+C also initiate shutdown. |

Use a command name or its six-bit alias. For example, `000111` requests position and `001110 0b10100001` selects memory range `0xA1`. Entering `001110` alone shows the required MRS argument. `help` lists all eight binary aliases.

The CLI validates exact argument counts and ranges before packing. It accepts decimal (including leading zeros), hexadecimal with a `0x` prefix, and binary operands with a `0b` prefix. A command line is limited to 128 characters. The transaction summary lists the command, reply, AI2, AI1, and supplement bits in wire order as applicable. `trace on` shows individual clocks, including the exchanges used internally for acknowledgement and BUSY recovery. An empty line during manual stepping advances one clock. The same encoder process keeps memory, position generation, BUSY state and AI configuration across commands. A desynchronized session can be exited and relaunched explicitly, which starts a new simulated memory session.

The CLI saves AI1, selects the LSB acknowledgement and obtains a fresh readiness observation when needed. It submits the operation once, switches to the MSB acknowledgement after collecting the LSB, and reports the confirmed value or the actual pending/error state. It restores the previous AI1 selection when the session remains synchronized. AI2 is independent. The operation total includes readiness polling, AI1 selection and restoration, the parameter transaction, and acknowledgement polling.

Ordinary `select22` memory operations now defer their supplement on a BUSY reply. AI configuration selections remain available so the master can establish or restore a status channel. The simulator signals in shared memory whether an 0x09 exchange permits BUSY cancellation, because the encoder cannot distinguish memory selection from AI configuration before it sees the MRS byte. This cancellation signal is specific to the simulator.

If BUSY was observed and both AI channels are disabled, the master temporarily enables AI1 NOP, polls up to four position replies, and restores AI1 to disabled. It submits the memory request only after a validated BUSY-clear observation. Recovery clocks are reported separately from the request clocks. When an AI channel is already enabled and BUSY was observed, ordinary memory commands return BUSY until a position poll updates the observation.

## Protocol references and verification limits

- HEIDENHAIN documents the additional-data fields, order, MRS selections, and later polling for parameter acknowledgements. [EnDat 2.2 Bidirectional Interface](https://www.heidenhain.us/addl-materials/enews/stories_1012/EnDat.pdf)
- TI distinguishes the supplement start bit from seven FIFO dummy bits and shows the position/AI receive order. [TI EnDat Protocol Design](https://software-dl.ti.com/mcu-plus-sdk/esd/AM64X/08_05_00_24/exports/docs/api_guide_am64x/ENDAT_DESIGN.html) · [TI C2000 reference design](https://www.ti.com/lit/ug/tidude3a/tidude3a.pdf)
- Renesas lists the operation fields and confirms the F1/F2 wire levels. [RZ/T2M EnDat application note](https://www.renesas.com/en/document/apn/rzt2m-group-endat-22-interface-endat)

The simulator models the unblocked supplements as HIGH start plus MSB-first bytes, with 9 bits for MRS selection or parameter read and 25 bits for parameter write. It omits the optional block address, FIFO padding, and physical timing periods. Confirm the full supplement framing and the exact device-specific acknowledgement/identifier byte encodings against the detailed HEIDENHAIN specification or a hardware capture before migrating them to an embedded driver.
