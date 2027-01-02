#include "simulation.h"
#include "endat_io.h"
#include "endat_parameter.h"

#ifdef NDEBUG
#error "These tests require assertions. Build without -DNDEBUG."
#endif

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

static pid_t start_encoder(endat_sim_position_e position)
{
    endat_sim_options_t options = {.quiet = true, .seed = 1U, .position = position};
    pid_t pid = endat_sim_start(options);
    assert(pid > 0);
    return pid;
}

static void check_cleanup(pid_t pid, int expected_stop_status)
{
    assert(endat_sim_stop() == expected_stop_status);
    assert(waitpid(pid, NULL, WNOHANG) == -1 && errno == ECHILD);

    char name[64];
    (void)snprintf(name, sizeof(name), "/endat-sim-%ld", (long)getpid());
    assert(shm_open(name, O_RDWR, 0) == -1 && errno == ENOENT);
}

static endat_packet_t exchange(endat_cmd_e command, uint16_t address, uint16_t value,
                               unsigned int expected_clocks)
{
    endat_packet_t packet = {.cmd = {command, address, value}};
    endat_transport_t transport;
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    assert(transport.rx.response_nbits == 0U);
    assert(endat_parameter_transfer(&transport) == ENDAT_OK);
    assert(transport.rx.transfer_attempted && transport.rx.transaction_complete);
    assert(transport.rx.response_nbits == transport.rx_expected_nbits);
    /* Callers supply meaningful bits only. Each exchange opens and turns
       around, and a transmitted supplement needs a second turnaround. */
    unsigned int framing = 4U + (transport.tx_supplement_nbits != 0U ? 2U : 0U);
    if (endat_sim_clock_count() != expected_clocks + framing) {
        fprintf(stderr, "Command 0x%02X: expected %u clocks, observed %u\n",
                (unsigned int)command, expected_clocks + framing, endat_sim_clock_count());
    }
    assert(endat_sim_clock_count() == expected_clocks + framing);
    assert(endat_unpack(&packet, &transport) == ENDAT_OK); /* Includes CRC verification. */
    return packet;
}

static void check_position(uint32_t single_turn, uint16_t multi_turn)
{
    endat_packet_t packet = exchange(ENDAT_CMD_TX_POSITION, 0U, 0U, 48U);
    assert(packet.pos_present && !packet.pos.err_flag1);
    assert(packet.pos.pos_one_revol == single_turn);
    assert(packet.pos.rev_counter == multi_turn);
}

static void test_io_clock_contract(bool conflict)
{
    pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
    unsigned int clocks = endat_io_clock_count();
    endat_io_begin_exchange(false);
    endat_io_sample_e sample;
    assert(endat_io_set_tx_enable(false, ENDAT_IO_INITIAL) == ENDAT_OK);
    assert(endat_io_clock_count() == clocks);
    assert(endat_io_clock_and_sample_line(&sample) == ENDAT_OK && sample == ENDAT_IO_DATA_RELEASED);
    assert(endat_io_clock_count() == ++clocks);
    assert(endat_io_set_tx_enable(true, ENDAT_IO_TURNAROUND) == ENDAT_OK);
    assert(endat_io_clock_count() == clocks);
    assert(endat_io_clock_pulse() == ENDAT_OK);
    assert(endat_io_clock_count() == ++clocks);
    assert(endat_io_set_tx_enable(true, ENDAT_IO_COMMAND) == ENDAT_OK);
    assert(endat_io_clock_count() == clocks);

    for (unsigned int i = ENDAT_COMMAND_BITS; i > 0U; --i) {
        endat_io_write_bit(((ENDAT_CMD_TX_POSITION >> (i - 1U)) & 1U) != 0U);
        assert(endat_io_clock_count() == clocks);
        assert(endat_io_clock_pulse() == ENDAT_OK);
        assert(endat_io_clock_count() == ++clocks);
    }

    assert(endat_io_set_tx_enable(false, ENDAT_IO_TURNAROUND) == ENDAT_OK);
    assert(endat_io_clock_count() == clocks);
    assert(endat_io_clock_and_sample_line(&sample) == ENDAT_OK && sample == ENDAT_IO_DATA_RELEASED);
    assert(endat_io_clock_count() == ++clocks);
    if (conflict) {
        assert(endat_io_set_tx_enable(true, ENDAT_IO_TURNAROUND) == ENDAT_OK);
        assert(endat_io_clock_count() == clocks);
        assert(endat_io_clock_pulse() == ENDAT_ERR_PHASE);
        assert(endat_io_clock_count() == ++clocks);
        check_cleanup(pid, 0);
        return;
    }
    assert(endat_io_clock_and_sample_line(&sample) == ENDAT_OK && sample == ENDAT_IO_DATA_LOW);
    assert(endat_io_clock_count() == ++clocks);

    assert(endat_io_set_tx_enable(false, ENDAT_IO_START) == ENDAT_OK);
    assert(endat_io_clock_and_sample_line(&sample) == ENDAT_OK && sample == ENDAT_IO_DATA_HIGH);
    assert(endat_io_clock_count() == ++clocks && clocks == 11U);
    assert(endat_io_set_tx_enable(false, ENDAT_IO_POSITION) == ENDAT_OK);
    uint64_t frame = 1U;
    for (unsigned int i = 1U; i < ENDAT_POSITION_REPLY_BITS; ++i) {
        bool bit;
        assert(endat_io_clock_and_read_bit(&bit) == ENDAT_OK);
        assert(endat_io_clock_count() == ++clocks);
        frame = (frame << 1U) | (bit ? 1U : 0U);
    }
    assert(frame == UINT64_C(0x2000000000F));
    assert(endat_io_finish_exchange() == ENDAT_OK);
    assert(endat_io_clock_count() == clocks);
    check_cleanup(pid, 0);
}

static void test_exchanges(void)
{
    pid_t pid = start_encoder(ENDAT_POSITION_RANDOM);
    const uint32_t first_single_turn[] = {123970U, 264368U, 26499U};
    const uint16_t first_multi_turn[] = {24200U, 46195U, 24216U};
    /* Check seed-1 values independently of the received frame and its CRC. */
    for (unsigned int i = 0U; i < 1000U; ++i) {
        if (i < 3U) {
            check_position(first_single_turn[i], first_multi_turn[i]);
        } else {
            endat_packet_t packet = exchange(ENDAT_CMD_TX_POSITION, 0U, 0U, 48U);
            assert(packet.pos_present && packet.pos.pos_one_revol < (1U << ENDAT_SINGLE_TURN_BITS));
            assert(!packet.pos.err_flag1);
        }
    }

    (void)exchange(ENDAT_CMD_SELECT_MEMORY, 0xA1U, 0U, 60U);
    endat_packet_t packet = exchange(ENDAT_CMD_RX_PARAMETERS, 0x96U, 0xABCDU, 60U);
    assert(packet.parameter_present && packet.parameter.value == 0xABCDU);
    packet = exchange(ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U, 60U);
    assert(packet.parameter_present && packet.parameter.value == 0xABCDU);
    (void)exchange(ENDAT_CMD_SELECT_MEMORY, 0xA2U, 0U, 60U);
    packet = exchange(ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U, 60U);
    assert(packet.parameter_present && packet.parameter.value == 0U);
    (void)exchange(ENDAT_CMD_SELECT_MEMORY, 0xA1U, 0U, 60U);
    packet = exchange(ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U, 60U);
    assert(packet.parameter_present && packet.parameter.value == 0xABCDU);
    check_cleanup(pid, 0);
}

static void test_errors(void)
{
    const endat_packet_t packet = {.cmd.command = ENDAT_CMD_TX_POSITION};
    endat_transport_t transport;
    assert(endat_parameter_transfer(NULL) == ENDAT_ERR_NULL_PTR);
    pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.tx_command_nbits = 33U;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_LENGTH);
    assert(endat_sim_clock_count() == 0U);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.rx_expected_nbits = 65U;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_LENGTH);
    assert(endat_sim_clock_count() == 0U);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.command = ENDAT_CMD_RESET;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_UNSUPPORTED_CMD);

    /* Reject inconsistent metadata before driving the shared line. */
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.tx_command = ENDAT_CMD_RESET;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_ARGUMENT);
    assert(endat_sim_clock_count() == 0U && transport.rx.response_nbits == 0U);
    endat_packet_t selection = {.cmd = {ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x40U, 0U}};
    assert(endat_pack(&selection, &transport) == ENDAT_OK);
    transport.tx_supplement ^= 0x100U;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_SUPPLEMENT);
    assert(endat_sim_clock_count() == 0U);
    check_position(0U, 0U);

    assert(kill(pid, SIGKILL) == 0);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_TRANSPORT);
    check_cleanup(pid, -1);
}

static endat_packet_t select_mrs(uint16_t mrs, unsigned int clocks)
{
    return exchange(ENDAT_CMD_TX_POSITION_SELECT_MEMORY, mrs, 0U, clocks);
}

static void check_parameter_result(endat_cmd_e command, uint16_t range, uint16_t address,
                                   uint16_t value)
{
    endat_pending_parameter_t result = endat_parameter_result();
    assert(result.status == ENDAT_OK && result.command == command);
    assert(result.range == range && result.address == address);
    assert(result.lsb_received && result.msb_received && result.received_value == value);
}

static void test_endat22(void)
{
    pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
    endat_packet_t packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 49U);
    assert(packet.pos_present && !packet.pos.err_flag1 && !packet.pos.err_flag2);
    assert(packet.pos.pos_one_revol == 0U && packet.pos.rev_counter == 0U);
    assert(!packet.add_info1_present && !packet.add_info2_present);

    packet = select_mrs(ENDAT_MRS_AI1_NOP, 58U);
    assert(!packet.add_info1_present);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(packet.add_info1_present && !packet.add_info2_present);
    assert(packet.add_info1.info == 0U && packet.add_info1.rm);
    assert(packet.add_info1.adr_or_data == 0U && packet.add_info1.data == 0U);
    packet = select_mrs(ENDAT_MRS_AI2_NOP, 88U);
    assert(packet.add_info1_present && !packet.add_info2_present);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 109U);
    /* A swap of AI2 and AI1 fails identifier validation in the transport. */
    assert(packet.add_info1_present && packet.add_info2_present);
    assert(packet.add_info1.info == 0U && packet.add_info2.info == 16U);
    assert(packet.add_info2.adr_or_data == 0U && packet.add_info2.data == 0U);
    (void)select_mrs(ENDAT_MRS_AI1_NO_MORE, 118U);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(!packet.add_info1_present && packet.add_info2_present);
    (void)select_mrs(ENDAT_MRS_AI2_NO_MORE, 88U);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 49U);
    assert(!packet.add_info1_present && !packet.add_info2_present);

    (void)select_mrs(0xA1U, 58U);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MRS_CODE, 58U);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(packet.add_info1.info == 7U && packet.add_info1.adr_or_data == 0xA1U);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, 88U);
    packet = exchange(ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x96U, 0xABCDU, 104U);
    assert(!packet.add_info1.busy && packet.add_info1.info == 0U && !packet.parameter_present);
    assert(endat_parameter_result().status == ENDAT_ERR_ACK_PENDING);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(!packet.add_info1.busy && packet.add_info1.adr_or_data == 0x96U);
    assert(packet.add_info1.data == 0xCDU);
    assert(endat_parameter_result().lsb_received && !endat_parameter_result().msb_received);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, 88U);
    (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    check_parameter_result(ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0xA1U, 0x96U, 0xABCDU);
    packet = exchange(ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U, 60U);
    assert(packet.parameter_present && packet.parameter.value == 0xABCDU);
    (void)exchange(ENDAT_CMD_RX_PARAMETERS, 0x97U, 0x5432U, 60U);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, 88U);
    packet = exchange(ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 0x97U, 0U, 88U);
    assert(packet.add_info1.adr_or_data == 0x96U && packet.add_info1.data == 0xCDU);
    assert(!endat_parameter_result().lsb_received && !endat_parameter_result().msb_received);
    packet = select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, 88U);
    assert(packet.add_info1.adr_or_data == 0x97U && packet.add_info1.data == 0x32U);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(packet.add_info1.info == 6U && packet.add_info1.adr_or_data == 0x97U);
    assert(packet.add_info1.data == 0x54U);
    check_parameter_result(ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 0xA1U, 0x97U, 0x5432U);

    (void)select_mrs(ENDAT_MRS_AI1_DIAGNOSIS, 88U);
    packet = select_mrs(ENDAT_MRS_AI2_COMMUTATION, 88U);
    assert(packet.add_info1.info == 1U && packet.add_info1.adr_or_data == 0x12U);
    assert(packet.add_info1.data == 0x5AU);
    packet = select_mrs(ENDAT_MRS_AI1_TEMPERATURE_1, 118U);
    assert(packet.add_info2.info == 17U && packet.add_info2.adr_or_data == 0x34U);
    assert(packet.add_info2.data == 0x56U);
    packet = select_mrs(ENDAT_MRS_AI2_ACCELERATION, 118U);
    assert(packet.add_info1.info == 12U && packet.add_info1.data == 0x32U);
    packet = select_mrs(ENDAT_MRS_AI2_NO_MORE, 118U);
    assert(packet.add_info2.info == 18U && packet.add_info2.data == 0x78U);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, 88U);

    /* Each round confirms both parameter operations before submitting another. */
    for (unsigned int i = 0U; i < 125U; ++i) {
        uint16_t value = (uint16_t)((i << 8U) | 0x5AU);
        (void)exchange(ENDAT_CMD_TX_POSITION, 0U, 0U, 48U);
        (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, 88U);
        (void)exchange(ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x97U,
                       value, 104U);
        (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, 88U);
        (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
        check_parameter_result(ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0xA1U, 0x97U, value);
        (void)exchange(ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 0x97U, 0U, 88U);
        (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, 88U);
        (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
        check_parameter_result(ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 0xA1U, 0x97U, value);
        (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, 88U);
    }
    check_cleanup(pid, 0);

    pid = start_encoder(ENDAT_POSITION_MAXIMUM);
    packet = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 49U);
    assert(packet.pos.pos_one_revol == 524287U && packet.pos.rev_counter == 65535U);
    check_cleanup(pid, 0);
}

static void test_busy_and_overlap(void)
{
    pid_t pid = endat_sim_start((endat_sim_options_t){.quiet = true, .initial_busy_replies = 2U});
    assert(pid > 0);
    (void)select_mrs(ENDAT_MRS_AI2_NOP, 58U);
    endat_packet_t write = {.cmd = {ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x96U, 0x1234U}};
    endat_packet_t read = {.cmd = {ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 0x96U, 0U}};
    endat_transport_t transport;
    assert(endat_pack(&write, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_BUSY);
    assert(endat_sim_clock_count() == 83U && !transport.rx.transaction_complete);
    assert(endat_unpack(&write, &transport) == ENDAT_ERR_INCOMPLETE_CMD && !write.pos_present);
    assert(endat_pack(&read, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_BUSY);
    assert(endat_sim_clock_count() == 0U && !transport.rx.transaction_complete);

    endat_packet_t legacy = {.cmd = {ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U}};
    assert(endat_pack(&legacy, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_BUSY && endat_sim_clock_count() == 0U);
    endat_packet_t poll = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(poll.add_info2.busy);
    poll = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(!poll.add_info2.busy);
    legacy = exchange(ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U, 60U);
    assert(legacy.parameter_present && legacy.parameter.value == 0U);

    assert(endat_pack(&write, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_OK && transport.rx.transaction_complete);
    assert(endat_sim_clock_count() == 110U);
    assert(endat_parameter_result().status == ENDAT_ERR_ACK_PENDING);
    assert(endat_pack(&read, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_ACK_PENDING && endat_sim_clock_count() == 0U);
    endat_pending_parameter_t pending = endat_parameter_result();
    assert(pending.command == write.cmd.command && pending.expected_value == 0x1234U);
    assert(!pending.lsb_received && !pending.msb_received);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, 88U);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB, 118U);
    (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 109U);
    check_parameter_result(write.cmd.command, 0U, 0x96U, 0x1234U);
    check_cleanup(pid, 0);
    assert(endat_parameter_result().status == ENDAT_ERR_INCOMPLETE_CMD);
    assert(!endat_sim_ai_config().add_info1_enabled && !endat_sim_ai_config().add_info2_enabled);

    pid = endat_sim_start((endat_sim_options_t){.quiet = true, .initial_busy_replies = 1U});
    assert(pid > 0);
    (void)select_mrs(ENDAT_MRS_AI1_NOP, 58U);
    assert(endat_pack(&read, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_BUSY && endat_sim_clock_count() == 83U);
    assert(!transport.rx.transaction_complete);
    (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(endat_parameter_transfer(&transport) == ENDAT_OK && endat_sim_clock_count() == 94U);
    assert(endat_parameter_result().status == ENDAT_ERR_ACK_PENDING);
    check_cleanup(pid, 0);
}

static void test_ack_failure(endat_sim_fault_e fault, endat_status_e expected)
{
    pid_t pid = endat_sim_start((endat_sim_options_t){.quiet = true, .fault = fault});
    assert(pid > 0);
    (void)select_mrs(ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB, 58U);
    (void)exchange(ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x96U, 0xABCDU, 104U);
    endat_packet_t poll = {.cmd.command = ENDAT_CMD_TX_POSITION_WITH_INFO};
    endat_transport_t transport;
    assert(endat_pack(&poll, &transport) == ENDAT_OK);
    unsigned int attempts = 0U;
    endat_status_e status;
    do {
        status = endat_parameter_transfer(&transport);
        ++attempts;
        assert(transport.rx.transaction_complete);
    } while (status == ENDAT_OK && attempts < 16U);
    assert(status == expected && endat_parameter_result().status == expected);
    assert(attempts == (expected == ENDAT_ERR_ACK_MISSING ? 16U : 1U));
    assert(!endat_parameter_result().lsb_received && !endat_parameter_result().msb_received);
    (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    check_cleanup(pid, 0);
}

static void test_integrity_and_recovery(void)
{
    pid_t pid = endat_sim_start((endat_sim_options_t){
        .quiet = true, .position = ENDAT_POSITION_MINIMUM, .fault = ENDAT_SIM_POSITION_BAD_CRC,
        .response_delay_clocks = 5U
    });
    assert(pid > 0);
    endat_packet_t poll = {.cmd.command = ENDAT_CMD_TX_POSITION_WITH_INFO};
    endat_transport_t transport;
    assert(endat_pack(&poll, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_CRC_MISMATCH);
    assert(endat_sim_clock_count() == 58U && !transport.rx.transaction_complete);
    assert(endat_parameter_transfer(&transport) == ENDAT_OK && transport.rx.transaction_complete);
    assert(endat_unpack(&poll, &transport) == ENDAT_OK && poll.pos_present);
    transport.tx_command_nbits = 5U;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_LENGTH);
    assert(!transport.rx.transaction_complete && transport.rx.response_nbits == 0U);
    assert(endat_unpack(&poll, &transport) == ENDAT_ERR_INCOMPLETE_CMD && !poll.pos_present);

    const struct { endat_cmd_e command; uint32_t mask; } cases[] = {
        {ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 1U},
        {ENDAT_CMD_TX_POSITION_RX_PARAMETERS, UINT32_C(1) << 16U},
        {ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 1U},
        {ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 1U}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        endat_packet_t request = {.cmd = {cases[i].command, 0xA1U, 0x1234U}};
        assert(endat_pack(&request, &transport) == ENDAT_OK);
        transport.tx_supplement ^= cases[i].mask;
        assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_SUPPLEMENT);
        assert(endat_sim_clock_count() == 0U && !transport.rx.transaction_complete);
    }
    endat_packet_t selection = {.cmd = {ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x40U, 0U}};
    assert(endat_pack(&selection, &transport) == ENDAT_OK);
    --transport.tx_supplement_nbits;
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_INVALID_SUPPLEMENT);
    assert(endat_sim_clock_count() == 0U && !transport.rx.transaction_complete);
    endat_packet_t delayed_position = exchange(ENDAT_CMD_TX_POSITION, 0U, 0U, 53U);
    assert(delayed_position.pos_present && delayed_position.pos.pos_one_revol == 0U &&
           delayed_position.pos.rev_counter == 0U && !delayed_position.pos.err_flag1);
    check_cleanup(pid, 0);

    pid = endat_sim_start((endat_sim_options_t){.quiet = true, .interrupt_at_clock = 57U});
    assert(pid > 0);
    endat_packet_t write = {.cmd = {ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x96U, 0xABCDU}};
    assert(endat_pack(&write, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_TRANSPORT);
    assert(endat_sim_clock_count() == 56U && transport.rx.response_nbits == 43U);
    assert(!transport.rx.transaction_complete && transport.rx.supplement_bits_sent == 1U);
    assert(endat_unpack(&write, &transport) == ENDAT_ERR_INCOMPLETE_CMD && !write.pos_present);
    assert(endat_parameter_result().status == ENDAT_ERR_INCOMPLETE_CMD);
    assert(endat_pack(&poll, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_TRANSPORT && endat_sim_clock_count() == 0U);
    check_cleanup(pid, -1);
}

static void test_busy_memory_selection(void)
{
    pid_t pid = endat_sim_start((endat_sim_options_t){.quiet = true, .initial_busy_replies = 1U});
    assert(pid > 0);
    (void)select_mrs(ENDAT_MRS_AI1_NOP, 58U);
    endat_packet_t packet = {.cmd = {ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0xA1U, 0U}};
    endat_transport_t transport;
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    assert(endat_parameter_transfer(&transport) == ENDAT_ERR_BUSY);
    assert(endat_sim_clock_count() == 83U && endat_sim_state().range == 0U);
    assert(!transport.rx.transaction_complete && endat_sim_state().active);
    (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
    assert(endat_parameter_transfer(&transport) == ENDAT_OK);
    assert(endat_sim_clock_count() == 94U && endat_sim_state().range == 0xA1U);
    check_cleanup(pid, 0);
}

static void test_explicit_busy_polling(bool ai1, unsigned int busy_replies, bool expect_busy)
{
    pid_t pid = endat_sim_start((endat_sim_options_t){.quiet = true, .initial_busy_replies = busy_replies});
    assert(pid > 0);
    (void)select_mrs(ai1 ? ENDAT_MRS_AI1_NOP : ENDAT_MRS_AI2_NOP, 58U);
    endat_packet_t reply = select_mrs(ai1 ? ENDAT_MRS_AI1_NO_MORE : ENDAT_MRS_AI2_NO_MORE, 88U);
    assert(ai1 ? reply.add_info1.busy : reply.add_info2.busy);
    assert(!endat_sim_ai_config().add_info1_enabled && !endat_sim_ai_config().add_info2_enabled);
    (void)exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 49U);
    assert(endat_sim_state().busy_observed && endat_sim_state().busy && !endat_sim_state().busy_current);
    endat_packet_t write = {.cmd = {ENDAT_CMD_RX_PARAMETERS, 0x96U, 0xABCDU}};
    endat_transport_t transport;
    assert(endat_pack(&write, &transport) == ENDAT_OK);
    /* A blocked transfer must neither clock DATA nor enable an AI channel. */
    assert(endat_transfer(&transport) == ENDAT_ERR_BUSY);
    assert(endat_sim_clock_count() == 0U);
    assert(!endat_sim_ai_config().add_info1_enabled && !endat_sim_ai_config().add_info2_enabled);
    assert(endat_sim_state().active);

    (void)select_mrs(ENDAT_MRS_AI1_NOP, 58U);
    bool busy = true;
    for (unsigned int i = 0U; i < 4U && busy; ++i) {
        reply = exchange(ENDAT_CMD_TX_POSITION_WITH_INFO, 0U, 0U, 79U);
        busy = reply.add_info1.busy;
    }
    assert(busy == expect_busy);
    (void)select_mrs(ENDAT_MRS_AI1_NO_MORE, 88U);
    assert(endat_transfer(&transport) == (expect_busy ? ENDAT_ERR_BUSY : ENDAT_OK));
    assert(endat_sim_clock_count() == (expect_busy ? 0U : 64U));
    if (!expect_busy) {
        reply = exchange(ENDAT_CMD_TX_PARAMETERS, 0x96U, 0U, 60U);
        assert(reply.parameter.value == 0xABCDU);
    }
    check_cleanup(pid, 0);
}

static void test_transfer_plans(void)
{
    const struct {
        endat_cmd_e command;
        uint16_t tx, rx, supplement, base_clocks;
    } cases[] = {
        {ENDAT_CMD_TX_POSITION, 6U, 42U, 0U, 52U},
        {ENDAT_CMD_SELECT_MEMORY, 30U, 30U, 0U, 64U},
        {ENDAT_CMD_RX_PARAMETERS, 30U, 30U, 0U, 64U},
        {ENDAT_CMD_TX_PARAMETERS, 30U, 30U, 0U, 64U},
        {ENDAT_CMD_TX_POSITION_WITH_INFO, 6U, 43U, 0U, 53U},
        {ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 6U, 43U, 9U, 64U},
        {ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 6U, 43U, 25U, 80U},
        {ENDAT_CMD_TX_POSITION_TX_PARAMETERS, 6U, 43U, 9U, 64U}
    };
    for (unsigned int layout = 0U; layout < 4U; ++layout) {
        pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
        if ((layout & 1U) != 0U) (void)select_mrs(ENDAT_MRS_AI1_NOP, 58U);
        if ((layout & 2U) != 0U) (void)select_mrs(ENDAT_MRS_AI2_NOP, (layout & 1U) ? 88U : 58U);

        for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
            endat_packet_t packet = {.cmd = {cases[i].command, 0xA1U, 0xC35AU}};
            endat_transport_t request;
            assert(endat_pack(&packet, &request) == ENDAT_OK);
            assert(request.tx_command_nbits == cases[i].tx && request.rx_expected_nbits == cases[i].rx);
            assert(request.tx_supplement_nbits == cases[i].supplement);

            ++request.rx_expected_nbits;
            assert(endat_transfer(&request) == ENDAT_ERR_INVALID_LENGTH);
            assert(endat_sim_clock_count() == 0U && !request.rx.transaction_complete);
            --request.rx_expected_nbits;
            assert(endat_transfer(&request) == ENDAT_OK);

            bool ai1 = cases[i].rx == 43U && (layout & 1U) != 0U;
            bool ai2 = cases[i].rx == 43U && (layout & 2U) != 0U;
            assert(request.rx.response_nbits == cases[i].rx);
            assert(request.rx.add_info1_expected == ai1 && request.rx.add_info1_present == ai1);
            assert(request.rx.add_info2_expected == ai2 && request.rx.add_info2_present == ai2);
            assert(request.rx.add_info1_nbits == (ai1 ? 30U : 0U));
            assert(request.rx.add_info2_nbits == (ai2 ? 30U : 0U));
            unsigned int expected = cases[i].base_clocks + (ai1 ? 30U : 0U) + (ai2 ? 30U : 0U);
            assert(endat_sim_clock_count() == expected);
            assert(request.rx.initial_clocks == 2U && request.rx.start_wait_clocks == 0U);
            assert(request.rx.turnaround_clocks == (cases[i].supplement != 0U ? 4U : 2U));
            assert(request.rx.command_bits_sent == cases[i].tx);
            assert(request.rx.supplement_bits_sent == cases[i].supplement);
            assert(request.rx.other_clocks == 0U);
            if (layout == 0U) {
                printf("Command 0x%02X: expected %u clocks, observed %u\n",
                       (unsigned int)cases[i].command, expected, endat_sim_clock_count());
            }
            assert(request.rx.transaction_complete && endat_unpack(&packet, &request) == ENDAT_OK);
        }
        endat_transport_t unsupported = {.command = ENDAT_CMD_RESET};
        assert(endat_transfer(&unsupported) == ENDAT_ERR_UNSUPPORTED_CMD);
        assert(endat_sim_clock_count() == 0U);
        check_cleanup(pid, 0);
    }
}

static void test_start_detection(void)
{
    const uint16_t delays[] = {0U, 1U, 5U, 20U, ENDAT_MAX_START_CLOCKS - 1U,
                              ENDAT_MAX_START_CLOCKS, 0U};
    uint64_t immediate_response = 0U;
    for (size_t i = 0U; i < sizeof delays / sizeof delays[0]; ++i) {
        bool missing = i == sizeof delays / sizeof delays[0] - 1U;
        pid_t pid = endat_sim_start((endat_sim_options_t){
            .quiet = true, .seed = 1U, .response_delay_clocks = delays[i], .suppress_start = missing
        });
        assert(pid > 0);
        endat_packet_t packet = {.cmd.command = ENDAT_CMD_TX_POSITION};
        endat_transport_t request;
        assert(endat_pack(&packet, &request) == ENDAT_OK);
        if (missing || delays[i] >= ENDAT_MAX_START_CLOCKS) {
            assert(endat_transfer(&request) == ENDAT_ERR_START_TIMEOUT);
            assert(endat_sim_clock_count() == 10U + ENDAT_MAX_START_CLOCKS);
            assert(request.rx.start_wait_clocks == ENDAT_MAX_START_CLOCKS);
            assert(request.rx.response_nbits == 0U && request.rx.response == 0U);
            assert(endat_sim_state().needs_restart);
            assert(endat_transfer(&request) == ENDAT_ERR_TRANSPORT && endat_sim_clock_count() == 0U);
            check_cleanup(pid, -1);
            continue;
        }
        assert(endat_transfer(&request) == ENDAT_OK);
        assert(request.rx.response_nbits == 42U && (request.rx.response >> 41U) == 1U);
        if (i == 0U) immediate_response = request.rx.response;
        assert(request.rx.response == immediate_response);
        assert(request.rx.start_wait_clocks == delays[i] && endat_sim_clock_count() == 52U + delays[i]);
        assert(endat_unpack(&packet, &request) == ENDAT_OK);
        assert(packet.pos.pos_one_revol == 123970U && packet.pos.rev_counter == 24200U);
        if (delays[i] == 5U) {
            /* Parameter address and value stay contiguous before the handoff. */
            packet = (endat_packet_t){.cmd = {ENDAT_CMD_RX_PARAMETERS, 0x96U, 0xABCDU}};
            assert(endat_pack(&packet, &request) == ENDAT_OK);
            assert(endat_transfer(&request) == ENDAT_OK);
            assert(request.rx.start_wait_clocks == 5U && endat_sim_clock_count() == 69U);
            assert(endat_unpack(&packet, &request) == ENDAT_OK);
            assert(packet.parameter.address == 0x96U && packet.parameter.value == 0xABCDU);
        }
        check_cleanup(pid, 0);
    }

    /* A detected start followed by a truncated reply is a length error. */
    pid_t pid = endat_sim_start((endat_sim_options_t){
        .quiet = true, .response_delay_clocks = 5U, .fault = ENDAT_SIM_RESPONSE_TRUNCATED
    });
    assert(pid > 0);
    endat_packet_t packet = {.cmd.command = ENDAT_CMD_TX_POSITION};
    endat_transport_t request;
    assert(endat_pack(&packet, &request) == ENDAT_OK);
    assert(endat_transfer(&request) == ENDAT_ERR_INVALID_LENGTH);
    assert(request.rx.response_nbits == 2U && request.rx.response == 2U);
    assert(request.rx.start_wait_clocks == 5U && request.rx.other_clocks == 1U);
    assert(endat_sim_clock_count() == 18U && endat_sim_state().needs_restart);
    check_cleanup(pid, -1);

    pid = start_encoder(ENDAT_POSITION_MINIMUM);
    check_position(0U, 0U);
    check_cleanup(pid, 0);
}

int main(void)
{
    /* This watchdog also fails the test if a regression introduces a deadlock. */
    alarm(30U);
    test_io_clock_contract(false);
    test_io_clock_contract(true);
    test_exchanges();
    pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
    check_position(0U, 0U);
    check_cleanup(pid, 0);
    pid = start_encoder(ENDAT_POSITION_MAXIMUM);
    check_position(524287U, 65535U);
    check_cleanup(pid, 0);
    test_errors();
    test_endat22();
    test_busy_and_overlap();
    test_ack_failure(ENDAT_SIM_ACK_WRONG_ADDRESS, ENDAT_ERR_ACK_MISMATCH);
    test_ack_failure(ENDAT_SIM_ACK_WRONG_VALUE, ENDAT_ERR_ACK_MISMATCH);
    test_ack_failure(ENDAT_SIM_ACK_OMIT, ENDAT_ERR_ACK_MISSING);
    test_integrity_and_recovery();
    test_busy_memory_selection();
    test_explicit_busy_polling(true, 2U, false);
    test_explicit_busy_polling(false, 2U, false);
    test_explicit_busy_polling(false, 100U, true);
    test_transfer_plans();
    test_start_detection();
    puts("Transport tests passed (including 1,000 consecutive mixed requests).");
    return 0;
}
