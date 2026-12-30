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

The simulator uses WRN=0 and RM=1. The transmitted five-bit identifier uses the low five bits of the selected AI MRS code. Sensor words are fixtures without physical units. Parameter transfers use the existing zero-initialized memory banks. Parameter writes and read snapshots happen after the supplement, and AI1 can report the result on a later transaction. The simulator has no EEPROM delay, and an unavailable parameter acknowledgement is modeled with BUSY=1 and zero data bytes. The general MRS selection acknowledges the selected memory bank separately from the configuration of AI channels.

## Protocol references and verification limits

- HEIDENHAIN documents the additional-data fields, order, MRS selections, and later polling for parameter acknowledgements. [EnDat 2.2 Bidirectional Interface](https://www.heidenhain.us/addl-materials/enews/stories_1012/EnDat.pdf)
- TI distinguishes the supplement start bit from seven FIFO dummy bits and shows the position/AI receive order. [TI EnDat Protocol Design](https://software-dl.ti.com/mcu-plus-sdk/esd/AM64X/08_05_00_24/exports/docs/api_guide_am64x/ENDAT_DESIGN.html) · [TI C2000 reference design](https://www.ti.com/lit/ug/tidude3a/tidude3a.pdf)
- Renesas lists the operation fields and confirms the F1/F2 wire levels. [RZ/T2M EnDat application note](https://www.renesas.com/en/document/apn/rzt2m-group-endat-22-interface-endat)

The simulator models the unblocked supplements as HIGH start plus MSB-first bytes, with 9 bits for MRS selection or parameter read and 25 bits for parameter write. It omits the optional block address, FIFO padding, and physical timing periods. Confirm the full supplement framing and the exact device-specific acknowledgement/identifier byte encodings against the detailed HEIDENHAIN specification or a hardware capture before migrating them to an embedded driver.
