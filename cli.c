#include "cli.h"
#include "endat_parameter.h"
#include "simulation.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *name;
    const char *usage;
    const char *description;
    endat_cli_kind_e kind;
    endat_cmd_e code;
    unsigned int arguments;
} commands[] = {
    {"position", "position", "Read EnDat 2.1 position", ENDAT_CLI_PROTOCOL, ENDAT_CMD_TX_POSITION, 0},
    {"select", "select <mrs>", "Select EnDat 2.1 memory", ENDAT_CLI_PROTOCOL, ENDAT_CMD_SELECT_MEMORY, 1},
    {"write", "write <address> <value>", "Write EnDat 2.1 parameter", ENDAT_CLI_PROTOCOL, ENDAT_CMD_RX_PARAMETERS, 2},
    {"read", "read <address>", "Read EnDat 2.1 parameter", ENDAT_CLI_PROTOCOL, ENDAT_CMD_TX_PARAMETERS, 1},
    {"position22", "position22", "Read position and active AI", ENDAT_CLI_PROTOCOL, ENDAT_CMD_TX_POSITION_WITH_INFO, 0},
    {"select22", "select22 <mrs>", "Select memory or AI", ENDAT_CLI_PROTOCOL, ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 1},
    {"write22", "write22 <address> <value>", "Write and confirm EnDat 2.2 parameter", ENDAT_CLI_PROTOCOL, ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 2},
    {"read22", "read22 <address>", "Read and confirm EnDat 2.2 parameter", ENDAT_CLI_PROTOCOL, ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 1},
    {"help", "help", "List commands", ENDAT_CLI_HELP, 0, 0},
    {"status", "status", "Show session configuration", ENDAT_CLI_STATUS, 0, 0},
    {"mrs", "mrs", "List supported AI selections", ENDAT_CLI_MRS, 0, 0},
    {"trace", "trace on|off", "Set per-bit trace", ENDAT_CLI_TRACE, 0, 1},
    {"step", "step on|off", "Set manual clock stepping", ENDAT_CLI_STEP, 0, 1},
    {"pending", "pending", "Show the latest parameter operation", ENDAT_CLI_PENDING, 0, 0},
    {"exit", "exit", "End the simulation", ENDAT_CLI_EXIT, 0, 0},
    {"quit", "quit", "End the simulation", ENDAT_CLI_EXIT, 0, 0}
};

static const struct {
    endat_mrs_e mrs;
    const char *name;
} ai_types[] = {
    {ENDAT_MRS_AI1_NOP, "AI1 NOP"}, {ENDAT_MRS_AI1_DIAGNOSIS, "DIAGNOSIS"},
    {ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, "MEMORY ACK LSB"},
    {ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, "MEMORY ACK MSB"},
    {ENDAT_MRS_AI1_ACK_MRS_CODE, "MRS ACK"}, {ENDAT_MRS_AI1_TEMPERATURE_1, "TEMPERATURE 1"},
    {ENDAT_MRS_AI1_NO_MORE, "DISABLE AI1"},
    {ENDAT_MRS_AI2_NOP, "AI2 NOP"}, {ENDAT_MRS_AI2_COMMUTATION, "COMMUTATION"},
    {ENDAT_MRS_AI2_ACCELERATION, "ACCELERATION"}, {ENDAT_MRS_AI2_NO_MORE, "DISABLE AI2"}
};

static const char *ai_type(uint16_t mrs)
{
    for (size_t i = 0U; i < sizeof ai_types / sizeof ai_types[0]; ++i) {
        if (ai_types[i].mrs == mrs) {
            return ai_types[i].name;
        }
    }
    return "UNKNOWN";
}

static bool parse_number(const char *token, unsigned long limit, uint16_t *value)
{
    if (token[0] < '0' || token[0] > '9') {
        return false;
    }
    int base = token[0] == '0' && (token[1] == 'x' || token[1] == 'X') ? 16 : 10;
    if (token[0] == '0' && (token[1] == 'b' || token[1] == 'B')) {
        base = 2;
        token += 2;
        if (*token != '0' && *token != '1') {
            return false;
        }
    }
    char *end;
    errno = 0;
    unsigned long number = strtoul(token, &end, base);
    if (errno == ERANGE || end == token || *end != '\0' || number > limit) {
        return false;
    }
    *value = (uint16_t)number;
    return true;
}

endat_cli_command_t endat_cli_parse(const char *line)
{
    static const char delimiters[] = " \t\r\n\v\f";
    endat_cli_command_t result = {.kind = ENDAT_CLI_INVALID};
    char copy[ENDAT_CLI_LINE_MAX + 1U];
    size_t length = strlen(line);
    if (length > ENDAT_CLI_LINE_MAX) {
        result.error = "Input line is too long.";
        return result;
    }
    memcpy(copy, line, length + 1U);
    char *name = strtok(copy, delimiters);
    if (name == NULL) {
        result.kind = ENDAT_CLI_EMPTY;
        return result;
    }
    size_t bit_count = strspn(name, "01");
    bool binary_command = name[bit_count] == '\0';
    unsigned int code = 0U;
    if (binary_command) {
        if (bit_count != ENDAT_COMMAND_BITS) {
            result.error = "A binary command must contain exactly six bits.";
            return result;
        }
        for (size_t bit = 0U; bit < bit_count; ++bit) {
            code = (code << 1U) | (unsigned int)(name[bit] - '0');
        }
    }
    size_t i;
    for (i = 0U; i < sizeof commands / sizeof commands[0]; ++i) {
        if (binary_command ? commands[i].kind == ENDAT_CLI_PROTOCOL && commands[i].code == code
                           : strcmp(name, commands[i].name) == 0) {
            break;
        }
    }
    if (i == sizeof commands / sizeof commands[0]) {
        result.error = binary_command ? "Unsupported binary command. Type help for the command list."
                                      : "Unknown command. Type help for the command list.";
        return result;
    }
    result.usage = commands[i].usage;
    result.name = commands[i].name;
    char *arguments[2];
    for (unsigned int j = 0U; j < commands[i].arguments; ++j) {
        arguments[j] = strtok(NULL, delimiters);
        if (arguments[j] == NULL) {
            result.error = "Missing argument.";
            return result;
        }
    }
    if (strtok(NULL, delimiters) != NULL) {
        result.error = "Too many arguments.";
        return result;
    }
    if (commands[i].kind == ENDAT_CLI_TRACE || commands[i].kind == ENDAT_CLI_STEP) {
        result.enabled = strcmp(arguments[0], "on") == 0;
        if (!result.enabled && strcmp(arguments[0], "off") != 0) {
            result.error = "Expected on or off.";
            return result;
        }
    }
    result.frame.command = commands[i].code;
    if (commands[i].kind == ENDAT_CLI_PROTOCOL) {
        if (commands[i].arguments >= 1U && !parse_number(arguments[0], UINT8_MAX, &result.frame.mrs_or_adr)) {
            result.error = "MRS or address must be between 0x00 and 0xFF.";
            return result;
        }
        if (commands[i].arguments == 2U && !parse_number(arguments[1], UINT16_MAX, &result.frame.param)) {
            result.error = "Parameter value must be between 0x0000 and 0xFFFF.";
            return result;
        }
    }
    result.kind = commands[i].kind;
    return result;
}

const char *endat_status_string(endat_status_e status)
{
#define STATUS(name) case name: return #name
    switch (status) {
    STATUS(ENDAT_OK);
    STATUS(ENDAT_ERR_INCOMPLETE_CMD);
    STATUS(ENDAT_ERR_UNSUPPORTED_CMD);
    STATUS(ENDAT_ERR_MISSING_PARAMS);
    STATUS(ENDAT_ERR_NULL_PTR);
    STATUS(ENDAT_ERR_GENERIC);
    STATUS(ENDAT_ERR_INVALID_ARGUMENT);
    STATUS(ENDAT_ERR_INVALID_LENGTH);
    STATUS(ENDAT_ERR_INVALID_START_BIT);
    STATUS(ENDAT_ERR_CRC_MISMATCH);
    STATUS(ENDAT_ERR_ACK_MISMATCH);
    STATUS(ENDAT_ERR_TRANSPORT);
    STATUS(ENDAT_ERR_AI_LENGTH);
    STATUS(ENDAT_ERR_AI_LEADING_BIT);
    STATUS(ENDAT_ERR_AI1_CRC_MISMATCH);
    STATUS(ENDAT_ERR_AI2_CRC_MISMATCH);
    STATUS(ENDAT_ERR_INVALID_SUPPLEMENT);
    STATUS(ENDAT_ERR_UNSUPPORTED_MRS);
    STATUS(ENDAT_ERR_PHASE);
    STATUS(ENDAT_ERR_BUSY);
    STATUS(ENDAT_ERR_ACK_PENDING);
    STATUS(ENDAT_ERR_ACK_MISSING);
    STATUS(ENDAT_ERR_START_TIMEOUT);
    default: return "Unknown EnDat status";
    }
#undef STATUS
}

typedef struct {
    const char *last_command;
    endat_status_e last_status;
    unsigned int last_clocks;
    unsigned int total_clocks;
} cli_state_t;

static void print_config(void)
{
    endat_ai_config_t ai = endat_sim_ai_config();
    printf("AI1: %s", ai.add_info1_enabled ? ai_type(ai.add_info1_mrs) : "DISABLED");
    if (ai.add_info1_enabled) printf(" (0x%02X)", (unsigned int)ai.add_info1_mrs);
    printf("\nAI2: %s", ai.add_info2_enabled ? ai_type(ai.add_info2_mrs) : "DISABLED");
    if (ai.add_info2_enabled) printf(" (0x%02X)", (unsigned int)ai.add_info2_mrs);
    putchar('\n');
}

static void print_pending(void)
{
    endat_pending_parameter_t pending = endat_parameter_result();
    if (pending.command == 0) {
        puts("Pending operation: NONE");
        return;
    }
    printf("Parameter %s, range 0x%02X, address 0x%02X\n",
           pending.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS ? "write" : "read",
           (unsigned int)pending.range, (unsigned int)pending.address);
    if (pending.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS) {
        printf("Requested value: 0x%04X\n", (unsigned int)pending.expected_value);
    }
    if (pending.lsb_received) printf("LSB received: 0x%02X\n", (unsigned int)(pending.received_value & 0xFFU));
    if (pending.msb_received) printf("MSB received: 0x%02X\n", (unsigned int)(pending.received_value >> 8U));
    if (pending.status == ENDAT_OK) {
        printf("Acknowledgement: CONFIRMED\nConfirmed value: 0x%04X (%u)\n",
               (unsigned int)pending.received_value, (unsigned int)pending.received_value);
    } else if (pending.status == ENDAT_ERR_ACK_PENDING) {
        printf("Replies remaining: %u\n", pending.replies_left);
    }
    printf("Operation status: %s\n", endat_status_string(pending.status));
}

static void print_ai(unsigned int channel, const endat_add_info_t *ai)
{
    uint16_t mrs = 0x40U | ai->info;
    printf("AI%u: 0x%02X %s, WRN %u RM %u BUSY %u, Data 0x%04X, CRC VALID\n",
           channel, (unsigned int)mrs, ai_type(mrs), (unsigned int)ai->wrn, (unsigned int)ai->rm,
           (unsigned int)ai->busy, ((unsigned int)ai->adr_or_data << 8U) | ai->data);
}

static void print_bits(uint64_t field, unsigned int width)
{
    for (unsigned int i = width; i > 0U; --i) {
        putchar(((field >> (i - 1U)) & 1U) != 0U ? '1' : '0');
    }
}

static void print_wire_field(const char *name, uint64_t field, unsigned int width)
{
    if (width != 0U) {
        printf("%s (%u bits): ", name, width);
        print_bits(field, width);
        putchar('\n');
    }
}

static void print_exchange_bits(const endat_transport_t *transport)
{
    const endat_rx_t *rx = &transport->rx;
    unsigned int sent = rx->command_bits_sent;
    print_wire_field("Master -> encoder command",
                     transport->tx_command >> (transport->tx_command_nbits - sent), sent);
    print_wire_field("Encoder -> master reply", rx->response, rx->response_nbits);
    print_wire_field("Encoder -> master AI2", rx->add_info2, rx->add_info2_nbits);
    print_wire_field("Encoder -> master AI1", rx->add_info1, rx->add_info1_nbits);
    sent = rx->supplement_bits_sent;
    print_wire_field("Master -> encoder supplement",
                     transport->tx_supplement >> (transport->tx_supplement_nbits - sent), sent);
}

static endat_status_e transact(cli_state_t *state, const char *name,
                               endat_device_frame_t frame, bool print)
{
    endat_packet_t packet = {.cmd = frame};
    endat_transport_t transport;
    endat_status_e status = endat_pack(&packet, &transport);
    state->last_command = name;
    state->last_clocks = 0U;
    if (status == ENDAT_OK) {
        status = endat_parameter_transfer(&transport);
        state->last_clocks = endat_sim_clock_count();
        state->total_clocks += state->last_clocks;
        if (status == ENDAT_OK) status = endat_unpack(&packet, &transport);
        if (print) {
            printf("Command: %s (0x%02X)\nTX field: 0x%02" PRIX32 ", TX bits: %u, RX bits: %u\n",
                   name, (unsigned int)frame.command, transport.tx_command,
                   (unsigned int)transport.tx_command_nbits, (unsigned int)transport.rx.response_nbits);
            const endat_rx_t *rx = &transport.rx;
            printf("Command bits: %u\nInitial clocks: %u\nTurnaround clocks: %u\n"
                   "Start waiting clocks: %u\nResponse bits: %u\n"
                   "Additional information 1 bits: %u\nAdditional information 2 bits: %u\n"
                   "Supplement bits: %u\n",
                   rx->command_bits_sent, rx->initial_clocks, rx->turnaround_clocks,
                   rx->start_wait_clocks, (unsigned int)rx->response_nbits,
                   (unsigned int)rx->add_info1_nbits, (unsigned int)rx->add_info2_nbits,
                   rx->supplement_bits_sent);
            if (rx->other_clocks != 0U) printf("Rejected receive clocks: %u\n", rx->other_clocks);
            printf("Total logical clocks: %u\nTransaction status: %s\n",
                   state->last_clocks, endat_status_string(status));
            print_exchange_bits(&transport);
        }
    }
    state->last_status = status;
    if (!print || status != ENDAT_OK) {
        return status;
    }
    if (packet.pos_present) {
        printf("Single-turn: %" PRIu32 "\nMultiturn: %u\nF1 error: %u, F2 error: %u\nPosition CRC: VALID\n",
               packet.pos.pos_one_revol, (unsigned int)packet.pos.rev_counter,
               (unsigned int)packet.pos.err_flag1, (unsigned int)packet.pos.err_flag2);
    }
    if (packet.parameter_present) {
        printf("Address: 0x%02X\n%s value: 0x%04X (%u)\nCRC: VALID\n",
               (unsigned int)packet.parameter.address,
               frame.command == ENDAT_CMD_RX_PARAMETERS ? "Written" : "Received",
               (unsigned int)packet.parameter.value, (unsigned int)packet.parameter.value);
        if (frame.command == ENDAT_CMD_RX_PARAMETERS) puts("Acknowledgement: CONFIRMED");
    }
    if (frame.command == ENDAT_CMD_SELECT_MEMORY ||
        (frame.command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY && endat_mrs_channel(frame.mrs_or_adr) == 0)) {
        printf("Selected MRS: 0x%02X\nCRC: VALID\n", (unsigned int)endat_sim_state().range);
    }
    if (packet.add_info2_present) print_ai(2U, &packet.add_info2);
    if (packet.add_info1_present) print_ai(1U, &packet.add_info1);
    if (frame.command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY) print_config();
    return status;
}

static endat_status_e select_ai1(cli_state_t *state, uint16_t mrs)
{
    return transact(state, "select22", (endat_device_frame_t){ENDAT_CMD_TX_POSITION_SELECT_MEMORY, mrs, 0U}, false);
}

static endat_status_e poll_position(cli_state_t *state)
{
    return transact(state, "position22", (endat_device_frame_t){ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U}, false);
}

static endat_status_e parameter_operation(cli_state_t *state, endat_cli_command_t command)
{
    if (endat_parameter_result().status == ENDAT_ERR_ACK_PENDING) {
        print_pending();
        return ENDAT_ERR_ACK_PENDING;
    }
    endat_ai_config_t saved = endat_sim_ai_config();
    endat_status_e status = ENDAT_OK;
    if (!saved.add_info1_enabled || saved.add_info1_mrs != ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB) {
        status = select_ai1(state, ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB);
    }
    for (unsigned int i = 0U; status == ENDAT_OK && i < 4U; ++i) {
        endat_sim_state_t sim = endat_sim_state();
        if (sim.busy_current && !sim.busy) break;
        status = poll_position(state);
    }
    endat_sim_state_t sim = endat_sim_state();
    if (status == ENDAT_OK && (!sim.busy_current || sim.busy)) status = ENDAT_ERR_BUSY;
    if (status == ENDAT_OK) {
        status = transact(state, command.name, command.frame, true);
        if (status == ENDAT_OK) {
            puts("Parameter operation initiated.");
            endat_pending_parameter_t result = endat_parameter_result();
            /* The transport owns the acknowledgement budget and validates each byte. */
            while (result.status == ENDAT_ERR_ACK_PENDING && status == ENDAT_OK) {
                if (result.lsb_received && endat_sim_ai_config().add_info1_mrs != ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB) {
                    status = select_ai1(state, ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB);
                } else {
                    status = poll_position(state);
                }
                result = endat_parameter_result();
            }
            if (status == ENDAT_OK) status = result.status;
            print_pending();
            if (status != ENDAT_OK && command.frame.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS) {
                puts("Write completion is unconfirmed. No retry was sent.");
            }
        } else if (endat_sim_state().needs_restart) {
            puts("Parameter completion is uncertain. No retry was sent.");
        }
    }
    endat_ai_config_t current = endat_sim_ai_config();
    if (endat_sim_state().active && (current.add_info1_enabled != saved.add_info1_enabled ||
        current.add_info1_mrs != saved.add_info1_mrs)) {
        endat_status_e restored = select_ai1(state, saved.add_info1_enabled ?
                                                 saved.add_info1_mrs : ENDAT_MRS_AI1_NO_MORE);
        if (restored != ENDAT_OK) {
            printf("AI1 restoration reported %s.\n", endat_status_string(restored));
            if (status == ENDAT_OK) status = restored;
        }
    }
    printf("Total operation clocks: %u\n", state->total_clocks);
    return status;
}

void endat_cli_run(const volatile sig_atomic_t *stop)
{
    cli_state_t state = {0};
    char line[ENDAT_CLI_LINE_MAX + 3U];
    while (!*stop) {
        fputs("endat> ", stdout);
        fflush(stdout);
        if (fgets(line, sizeof line, stdin) == NULL) break;
        char *newline = strchr(line, '\n');
        if (newline != NULL) {
            *newline = '\0';
            if (newline > line && newline[-1] == '\r') newline[-1] = '\0';
        } else if (!feof(stdin)) {
            int ch;
            do { ch = getchar(); } while (ch != '\n' && ch != EOF && !*stop);
        }
        if (*stop) break;
        endat_cli_command_t command = endat_cli_parse(line);
        switch (command.kind) {
        case ENDAT_CLI_EMPTY: break;
        case ENDAT_CLI_INVALID:
            printf("Error: %s\n", command.error);
            if (command.usage != NULL) printf("Usage: %s\n", command.usage);
            break;
        case ENDAT_CLI_HELP:
            puts("Use a command name or its six-bit alias. Operands accept decimal, 0x hex, or 0b binary.");
            for (size_t i = 0U; i < sizeof commands / sizeof commands[0]; ++i) {
                printf("  %-26s ", commands[i].usage);
                if (commands[i].kind == ENDAT_CLI_PROTOCOL) {
                    print_bits((uint64_t)commands[i].code, ENDAT_COMMAND_BITS);
                    printf("  ");
                } else {
                    printf("        ");
                }
                puts(commands[i].description);
            }
            break;
        case ENDAT_CLI_STATUS: {
            endat_sim_state_t sim = endat_sim_state();
            printf("Encoder session: %s\nSynchronization: POSIX semaphores\nSelected memory range: 0x%02X\n",
                   sim.active ? "ACTIVE" : "RESTART REQUIRED", (unsigned int)sim.range);
            print_config();
            printf("Last BUSY observation: %s%s\nPending operation: %s\nTrace: %s\nManual stepping: %s\n",
                   !sim.busy_observed ? "UNOBSERVED" : sim.busy ? "HIGH" : "LOW",
                   sim.busy_observed && !sim.busy_current ? " (stale)" : "",
                   endat_parameter_result().status == ENDAT_ERR_ACK_PENDING ? "YES" : "NONE",
                   sim.trace ? "ON" : "OFF", sim.manual_step ? "ON" : "OFF");
            if (state.last_command != NULL) {
                printf("Last transaction: %s\nLast clock count: %u\nLast status: %s\n",
                       state.last_command, state.last_clocks, endat_status_string(state.last_status));
            }
            break;
        }
        case ENDAT_CLI_MRS:
            puts("Supported simulated AI selections:");
            for (size_t i = 0U; i < sizeof ai_types / sizeof ai_types[0]; ++i) {
                printf("  0x%02X  %s\n", (unsigned int)ai_types[i].mrs, ai_types[i].name);
            }
            puts("Other 0x40-0x5F selections are unsupported by select22. Other codes select simulated memory.");
            break;
        case ENDAT_CLI_TRACE:
            endat_sim_set_trace(command.enabled);
            printf("Trace: %s\n", command.enabled ? "ON" : "OFF");
            break;
        case ENDAT_CLI_STEP:
            endat_sim_set_step(command.enabled);
            printf("Manual stepping: %s\n", command.enabled ? "ON" : "OFF");
            break;
        case ENDAT_CLI_PENDING: print_pending(); break;
        case ENDAT_CLI_EXIT: return;
        case ENDAT_CLI_PROTOCOL: {
            state.total_clocks = 0U;
            endat_status_e status = endat_is_parameter_22(command.frame.command) ?
                parameter_operation(&state, command) : transact(&state, command.name, command.frame, true);
            printf("Status: %s\n", endat_status_string(status));
            if (status == ENDAT_ERR_BUSY) {
                endat_ai_config_t ai = endat_sim_ai_config();
                if (!ai.add_info1_enabled && !ai.add_info2_enabled)
                    puts("Enable a status channel with select22 0x40.");
                puts("Poll position22 until BUSY is clear before retrying.");
            }
            if (endat_sim_state().needs_restart) puts("Synchronization lost. Exit and relaunch to restart the session.");
            break;
        }
        }
    }
}
