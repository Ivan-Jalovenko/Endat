#include "simulation.h"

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
    assert(transport.rx_response_nbits == 0U);
    assert(endat_transfer(&transport) == ENDAT_OK);
    assert(transport.rx_response_nbits == transport.rx_expected_nbits);
    assert(endat_sim_clock_count() == expected_clocks);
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
    assert(endat_transfer(NULL) == ENDAT_ERR_NULL_PTR);
    pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.tx_command_nbits = 33U;
    assert(endat_transfer(&transport) == ENDAT_ERR_INVALID_LENGTH);
    assert(endat_sim_clock_count() == 0U);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.rx_expected_nbits = 65U;
    assert(endat_transfer(&transport) == ENDAT_ERR_INVALID_LENGTH);
    assert(endat_sim_clock_count() == 0U);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.command = ENDAT_CMD_RESET;
    assert(endat_transfer(&transport) == ENDAT_ERR_UNSUPPORTED_CMD);

    /* Position metadata with unsupported bits on DATA must elicit no reply. */
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    transport.tx_command = ENDAT_CMD_RESET;
    assert(endat_transfer(&transport) == ENDAT_ERR_INVALID_LENGTH);
    assert(endat_sim_clock_count() == 7U && transport.rx_response_nbits == 0U);
    check_position(0U, 0U);

    assert(kill(pid, SIGKILL) == 0);
    assert(endat_pack(&packet, &transport) == ENDAT_OK);
    assert(endat_transfer(&transport) == ENDAT_ERR_TRANSPORT);
    check_cleanup(pid, -1);
}

int main(void)
{
    /* This watchdog also fails the test if a regression introduces a deadlock. */
    alarm(30U);
    test_exchanges();
    pid_t pid = start_encoder(ENDAT_POSITION_MINIMUM);
    check_position(0U, 0U);
    check_cleanup(pid, 0);
    pid = start_encoder(ENDAT_POSITION_MAXIMUM);
    check_position(524287U, 65535U);
    check_cleanup(pid, 0);
    test_errors();
    puts("Transport tests passed (including 1,000 consecutive position requests).");
    return 0;
}
