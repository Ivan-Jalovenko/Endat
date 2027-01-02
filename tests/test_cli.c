#include "cli.h"
#include "endat_parameter.h"
#include "simulation.h"

#ifdef NDEBUG
#error "These tests require assertions."
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void test_parser(void)
{
    const struct {
        const char *input;
        endat_cmd_e command;
        uint16_t address;
        uint16_t value;
    } valid[] = {
        {"position", ENDAT_CMD_TX_POSITION, 0, 0},
        {"select 0xA1", ENDAT_CMD_SELECT_MEMORY, 161, 0},
        {"select 0161", ENDAT_CMD_SELECT_MEMORY, 161, 0},
        {"write 150 43981", ENDAT_CMD_RX_PARAMETERS, 0x96, 0xABCD},
        {"write 0x96 0xABCD", ENDAT_CMD_RX_PARAMETERS, 0x96, 0xABCD},
        {"read 000", ENDAT_CMD_TX_PARAMETERS, 0, 0},
        {"position22", ENDAT_CMD_TX_POSITION_WITH_INFO, 0, 0},
        {"select22 0x52", ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x52, 0},
        {"write22 255 65535", ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 255, 65535},
        {"write22 0 0", ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0, 0},
        {"read22 0XFF", ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 255, 0},
        {"000111", ENDAT_CMD_TX_POSITION, 0, 0},
        {"001110 0b10100001", ENDAT_CMD_SELECT_MEMORY, 0xA1, 0},
        {"011100 150 0b1010101111001101", ENDAT_CMD_RX_PARAMETERS, 0x96, 0xABCD},
        {"100011 0B10010110", ENDAT_CMD_TX_PARAMETERS, 0x96, 0},
        {"111000", ENDAT_CMD_TX_POSITION_WITH_INFO, 0, 0},
        {"001001 0x41", ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x41, 0},
        {"011011 0 65535", ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0, 65535},
        {"100100 255", ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 255, 0}
    };
    for (size_t i = 0; i < sizeof valid / sizeof valid[0]; ++i) {
        endat_cli_command_t parsed = endat_cli_parse(valid[i].input);
        assert(parsed.kind == ENDAT_CLI_PROTOCOL && parsed.frame.command == valid[i].command);
        assert(parsed.frame.mrs_or_adr == valid[i].address && parsed.frame.param == valid[i].value);
    }

    const char *invalid[] = {
        "read -1", "write 0 -3", "read 0x", "select 0xAG", "read 123junk",
        "read 9999999999999999999999999999999999999", "read 256", "write 1 65536",
        "write 1", "read 0 1", "position 1", "unknown", "trace", "trace yes", "exit now",
        "00011", "0001110", "000000", "000111 1", "read 0b", "read 0b102", "read 0b+1"
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        assert(endat_cli_parse(invalid[i]).kind == ENDAT_CLI_INVALID);
    }
    char long_line[ENDAT_CLI_LINE_MAX + 2U];
    memset(long_line, 'a', sizeof long_line - 1U);
    long_line[sizeof long_line - 1U] = '\0';
    assert(endat_cli_parse(long_line).kind == ENDAT_CLI_INVALID);
    assert(endat_cli_parse(" \r\n\t").kind == ENDAT_CLI_EMPTY);
    assert(endat_cli_parse("trace on").enabled);
    assert(!endat_cli_parse("step off").enabled);
    assert(endat_cli_parse("quit").kind == ENDAT_CLI_EXIT);
    endat_cli_command_t missing = endat_cli_parse("001110");
    assert(missing.kind == ENDAT_CLI_INVALID && strcmp(missing.usage, "select <mrs>") == 0);
}

static void test_cli_ack_failure(endat_sim_fault_e fault, endat_status_e expected)
{
    endat_sim_options_t options = {.quiet = true, .fault = fault};
    assert(endat_sim_start(options) > 0);
    FILE *input = tmpfile();
    assert(input != NULL);
    assert(fputs("select22 0x41\nselect22 0x52\nwrite22 0x96 0x1234\npending\nposition22\nquit\n", input) >= 0);
    rewind(input);
    int saved = dup(STDIN_FILENO);
    assert(saved >= 0 && dup2(fileno(input), STDIN_FILENO) >= 0);
    volatile sig_atomic_t stop = 0;
    endat_cli_run(&stop);
    assert(dup2(saved, STDIN_FILENO) >= 0 && close(saved) == 0);
    assert(fclose(input) == 0);
    clearerr(stdin);

    endat_pending_parameter_t pending = endat_parameter_result();
    assert(pending.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS && pending.status == expected);
    endat_ai_config_t ai = endat_sim_ai_config();
    assert(ai.add_info1_enabled && ai.add_info1_mrs == ENDAT_MRS_AI1_DIAGNOSIS);
    assert(ai.add_info2_enabled && ai.add_info2_mrs == ENDAT_MRS_AI2_ACCELERATION);
    assert(endat_sim_state().active && endat_sim_stop() == 0);
}

int main(void)
{
    test_parser();
    test_cli_ack_failure(ENDAT_SIM_ACK_WRONG_VALUE, ENDAT_ERR_ACK_MISMATCH);
    test_cli_ack_failure(ENDAT_SIM_ACK_OMIT, ENDAT_ERR_ACK_MISSING);
    puts("CLI parser and acknowledgement tests passed.");
    return 0;
}
