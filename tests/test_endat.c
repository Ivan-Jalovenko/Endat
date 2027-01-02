#include "endat_pack.h"
#include "endat_transport.h"

#ifdef NDEBUG
#error "These tests require assertions. Build without -DNDEBUG."
#endif

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static endat_transport_t pack_request(const endat_packet_t *packet)
{
    /* Preload every field so a missing initialization is visible. */
    endat_transport_t request = {
        .command = ENDAT_CMD_RESET,
        .tx_command = UINT32_MAX,
        .tx_supplement = UINT32_MAX,
        .tx_command_nbits = 32U,
        .tx_supplement_nbits = 32U,
        .rx_expected_nbits = 64U,
        .add_info1_control = ENDAT_AI_ENABLE,
        .add_info2_control = ENDAT_AI_DISABLE,
        .rx = {
            .response = UINT64_MAX, .response_nbits = 64U,
            .add_info1 = UINT32_MAX, .add_info2 = UINT32_MAX,
            .add_info1_present = true, .add_info2_present = true
        }
    };

    assert(endat_pack(packet, &request) == ENDAT_OK);
    assert(request.command == packet->cmd.command);
    assert(request.tx_supplement == 0U && request.tx_supplement_nbits == 0U);
    assert(request.rx.response == 0U && request.rx.response_nbits == 0U);
    assert(request.rx.add_info1 == 0U && request.rx.add_info2 == 0U);
    assert(request.add_info1_control == ENDAT_AI_NO_CHANGE);
    assert(request.add_info2_control == ENDAT_AI_NO_CHANGE);
    assert(!request.rx.add_info1_present && !request.rx.add_info2_present);
    return request;
}

static void check_request(endat_cmd_e command, uint16_t address, uint16_t value,
                          uint16_t nbits, uint32_t wire_bits)
{
    const endat_packet_t packet = {.cmd = {command, address, value}};
    const endat_transport_t request = pack_request(&packet);
    assert(request.tx_command_nbits == nbits);
    assert(request.tx_command == wire_bits);
    assert(request.rx_expected_nbits == (command == ENDAT_CMD_TX_POSITION ? 42U : 30U));
}

static void test_pack(void)
{
    check_request(ENDAT_CMD_TX_POSITION, 0xFFFFU, 0xFFFFU, 6U, 0x07U);
    check_request(ENDAT_CMD_SELECT_MEMORY, 0xA1U, 0xFFFFU, 30U, 0x0EA10000U);
    check_request(ENDAT_CMD_RX_PARAMETERS, 0x96U, 0xABCDU, 30U, 0x1C96ABCDU);
    check_request(ENDAT_CMD_TX_PARAMETERS, 0x0DU, 0xFFFFU, 30U, 0x230D0000U);
    check_request(ENDAT_CMD_RX_PARAMETERS, 0xFFU, 0xFFFFU, 30U, 0x1CFFFFFFU);

    endat_packet_t packet = {.cmd = {ENDAT_CMD_SELECT_MEMORY, 0x100U, 0U}};
    endat_transport_t request = {.tx_command = 0xFFFFU, .tx_command_nbits = 16U};
    assert(endat_pack(&packet, &request) == ENDAT_ERR_INVALID_ARGUMENT);
    assert(request.tx_command_nbits == 0U && request.tx_command == 0U);
    assert(request.rx_expected_nbits == 0U);
    packet.cmd.command = ENDAT_CMD_RX_PARAMETERS;
    assert(endat_pack(&packet, &request) == ENDAT_ERR_INVALID_ARGUMENT);
    packet.cmd.command = ENDAT_CMD_TX_PARAMETERS;
    assert(endat_pack(&packet, &request) == ENDAT_ERR_INVALID_ARGUMENT);
    packet.cmd.command = ENDAT_CMD_RESET;
    assert(endat_pack(&packet, &request) == ENDAT_ERR_UNSUPPORTED_CMD);
    assert(endat_pack(NULL, &request) == ENDAT_ERR_NULL_PTR);
    assert(endat_pack(&packet, NULL) == ENDAT_ERR_NULL_PTR);
}

static endat_transport_t simulate_exchange(const endat_packet_t *packet,
                                           const char *expected_tx,
                                           const char *reply_samples)
{
    endat_transport_t exchange = pack_request(packet);
    char sent[33];

    assert(exchange.tx_command_nbits <= 32U);
    for (uint16_t i = 0U; i < exchange.tx_command_nbits; ++i) {
        unsigned int shift = exchange.tx_command_nbits - 1U - i;
        sent[i] = ((exchange.tx_command >> shift) & 1U) != 0U ? '1' : '0';
    }
    sent[exchange.tx_command_nbits] = '\0';
    assert(strcmp(sent, expected_tx) == 0);

    /* Skip idle samples, then append each sampled bit starting with the start bit. */
    const char *sample = strchr(reply_samples, '1');
    assert(sample != NULL);
    for (; *sample != '\0'; ++sample) {
        assert(exchange.rx.response_nbits < 64U);
        assert(*sample == '0' || *sample == '1');
        exchange.rx.response = (exchange.rx.response << 1U) | (*sample == '1' ? 1U : 0U);
        ++exchange.rx.response_nbits;
    }
    return exchange;
}

static void test_position(void)
{
    endat_packet_t packet = {
        .cmd = {ENDAT_CMD_TX_POSITION, 0xA1U, 0x55AAU},
        .pos.err_flag2 = true,
        .parameter = {0x57U, 0xCAFEU, 0x10U},
        .parameter_present = true,
        .add_info1_present = true,
        .add_info2_present = true
    };
    /* Start=1, F1=1, ST=0x52345 then MT=0xC9A3 (each LSB-first), CRC=7. */
    endat_transport_t response = simulate_exchange(
        &packet, "000111", "00" "111010001011000100101110001011001001100111");
    assert(response.rx.response_nbits == 42U);
    assert(response.rx.response == UINT64_C(0x3A2C4B8B267));
    assert(endat_unpack(&packet, &response) == ENDAT_OK);
    assert(packet.pos_present && !packet.parameter_present);
    assert(!packet.add_info1_present && !packet.add_info2_present);
    assert(packet.pos.err_flag1 && !packet.pos.err_flag2);
    assert(packet.pos.pos_one_revol == 0x52345UL);
    assert(packet.pos.rev_counter == 0xC9A3U && packet.pos.crc == 7U);
    assert(packet.parameter.address == 0x57U);
    assert(packet.parameter.value == 0xCAFEU && packet.parameter.crc == 0x10U);
    assert(packet.cmd.command == ENDAT_CMD_TX_POSITION);
    assert(packet.cmd.mrs_or_adr == 0xA1U && packet.cmd.param == 0x55AAU);

    /* Change F1 only and supply its corresponding CRC (0x14). */
    response.rx.response = UINT64_C(0x2A2C4B8B274);
    assert(endat_unpack(&packet, &response) == ENDAT_OK);
    assert(!packet.pos.err_flag1 && packet.pos.crc == 0x14U);

    response.rx.response ^= 1U;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_CRC_MISMATCH);
    assert(!packet.pos_present && packet.pos.crc == 0x14U);
    response.rx.response &= ~(UINT64_C(1) << 41U);
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_INVALID_START_BIT);
    response.rx.response_nbits = 41U;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_INVALID_LENGTH);
    response.rx.response_nbits = 43U;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_INVALID_LENGTH);
    response.command = ENDAT_CMD_TX_PARAMETERS;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_INVALID_ARGUMENT);
    packet.cmd.command = ENDAT_CMD_TX_POSITION_RESET_ERRORS;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_UNSUPPORTED_CMD);
    assert(endat_unpack(NULL, &response) == ENDAT_ERR_NULL_PTR);
    assert(endat_unpack(&packet, NULL) == ENDAT_ERR_NULL_PTR);
}

static void test_memory_selection(void)
{
    endat_packet_t packet = {
        .cmd = {ENDAT_CMD_SELECT_MEMORY, 0xA1U, 0xFFFFU},
        .parameter = {0x57U, 0xCAFEU, 0x10U},
        .pos_present = true,
        .parameter_present = true,
        .add_info1_present = true,
        .add_info2_present = true
    };
    /* Start=1, MRS=0xA1, arbitrary=0xDEAD, CRC=0x1E. */
    endat_transport_t response = simulate_exchange(
        &packet, "001110" "10100001" "0000000000000000",
        "00" "110100001110111101010110111110");
    assert(response.rx.response_nbits == 30U);
    assert(response.rx.response == UINT64_C(0x343BD5BE));
    assert(endat_unpack(&packet, &response) == ENDAT_OK);
    assert(!packet.pos_present && !packet.parameter_present);
    assert(!packet.add_info1_present && !packet.add_info2_present);
    assert(packet.parameter.address == 0x57U);
    assert(packet.parameter.value == 0xCAFEU && packet.parameter.crc == 0x10U);
    assert(packet.cmd.command == ENDAT_CMD_SELECT_MEMORY);
    assert(packet.cmd.mrs_or_adr == 0xA1U && packet.cmd.param == 0xFFFFU);

    /* Valid CRC for the wrong MRS, 0xA0. */
    response.rx.response = UINT64_C(0x341BD5A8);
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_ACK_MISMATCH);
}

static void test_parameter_write(void)
{
    endat_packet_t packet = {
        .cmd = {ENDAT_CMD_RX_PARAMETERS, 0x96U, 0xABCDU},
        .pos_present = true,
        .add_info1_present = true,
        .add_info2_present = true
    };
    /* Start=1, address=0x96, value=0xABCD, CRC=3. */
    endat_transport_t response = simulate_exchange(
        &packet, "011100" "10010110" "1010101111001101",
        "00" "110010110101010111100110100011");
    assert(response.rx.response_nbits == 30U);
    assert(response.rx.response == UINT64_C(0x32D579A3));
    assert(endat_unpack(&packet, &response) == ENDAT_OK);
    assert(packet.parameter_present && !packet.pos_present);
    assert(!packet.add_info1_present && !packet.add_info2_present);
    assert(packet.parameter.address == 0x96U && packet.parameter.value == 0xABCDU);
    assert(packet.parameter.crc == 3U);
    assert(packet.cmd.command == ENDAT_CMD_RX_PARAMETERS);
    assert(packet.cmd.mrs_or_adr == 0x96U && packet.cmd.param == 0xABCDU);

    /* Valid CRC for the wrong address, 0x97. */
    response.rx.response = UINT64_C(0x32F579B5);
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_ACK_MISMATCH);
    assert(!packet.parameter_present);

    /* Valid CRC for the wrong value, 0xABCC. */
    response.rx.response = UINT64_C(0x32D57988);
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_ACK_MISMATCH);
    assert(packet.parameter.value == 0xABCDU);
    assert(packet.cmd.mrs_or_adr == 0x96U && packet.cmd.param == 0xABCDU);
}

static void test_parameter_read(void)
{
    endat_packet_t packet = {
        .cmd = {ENDAT_CMD_TX_PARAMETERS, 0x0DU, 0U},
        .pos = {true, false, 0x52345UL, 0xC9A3U, 7U},
        .pos_present = true,
        .add_info1_present = true,
        .add_info2_present = true
    };
    /* Start=1, address=0x0D, value=0xC35A, CRC=4. */
    endat_transport_t response = simulate_exchange(
        &packet, "100011" "00001101" "0000000000000000",
        "00" "100001101110000110101101000100");
    assert(response.rx.response_nbits == 30U);
    assert(response.rx.response == UINT64_C(0x21B86B44));
    assert(endat_unpack(&packet, &response) == ENDAT_OK);
    assert(packet.parameter_present && packet.parameter.address == 0x0DU);
    assert(!packet.pos_present && !packet.add_info1_present && !packet.add_info2_present);
    assert(packet.pos.err_flag1 && !packet.pos.err_flag2);
    assert(packet.pos.pos_one_revol == 0x52345UL);
    assert(packet.pos.rev_counter == 0xC9A3U && packet.pos.crc == 7U);
    assert(packet.parameter.value == 0xC35AU && packet.parameter.crc == 4U);
    assert(packet.cmd.command == ENDAT_CMD_TX_PARAMETERS);
    assert(packet.cmd.mrs_or_adr == 0x0DU && packet.cmd.param == 0U);

    response.rx.response ^= 0x20U;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_CRC_MISMATCH);
    assert(!packet.parameter_present);
    response.rx.response = UINT64_C(0x21D86B55);
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_ACK_MISMATCH);
    response.rx.response_nbits = 29U;
    assert(endat_unpack(&packet, &response) == ENDAT_ERR_INVALID_LENGTH);
}

static void test_crc(void)
{
    uint16_t crc = 0U;

    assert(endat_calculate_crc(UINT64_C(0xFF96ABCD), 24U, &crc) == ENDAT_CRC_OK && crc == 3U);
    assert(endat_calculate_crc(1U, 1U, &crc) == ENDAT_CRC_OK && crc == 1U);
    assert(endat_calculate_crc(0U, 64U, &crc) == ENDAT_CRC_OK && crc == 27U);
    assert(endat_calculate_crc(0U, 0U, &crc) == ENDAT_CRC_ERR_INVALID_LENGTH);
    assert(endat_calculate_crc(0U, 65U, &crc) == ENDAT_CRC_ERR_INVALID_LENGTH);
    assert(crc == 27U);
    assert(endat_calculate_crc(UINT64_C(0x96ABCD), 24U, NULL) == ENDAT_CRC_ERR_NULL_PTR);
}

/* Fixed vectors use polynomial long division, independent of the C CRC loop.
 * Divide (31 << width) XOR (payload << 5) by 0x2B, then XOR remainder with 31.
 * The reference calculation used arbitrary-width integers. */
static void test_crc_boundaries(void)
{
    const struct {
        uint64_t payload;
        uint16_t width;
        uint16_t expected;
    } cases[] = {
        {0, 1, 10},
        {UINT64_C(0x80000000), 32, 8},
        {UINT64_C(0x100000000), 33, 26},
        {UINT64_C(0x8000000000000000), 64, 21},
        {UINT64_MAX, 64, 15},
        {UINT64_C(0x0123456789ABCDEF), 64, 24}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        uint16_t crc = UINT16_MAX;
        assert(endat_calculate_crc(cases[i].payload, cases[i].width, &crc) == ENDAT_CRC_OK);
        assert(crc == cases[i].expected);
    }
}

static void test_position_boundaries(void)
{
    const struct {
        uint64_t frame;
        uint32_t single_turn;
        uint16_t multi_turn;
        bool f1;
    } cases[] = {
        {UINT64_C(0x2000000000F), 0, 0, false},
        {UINT64_C(0x2FFFFFFFFE7), 0x7FFFFU, 0xFFFFU, false},
        {UINT64_C(0x3FFFFFFFFF4), 0x7FFFFU, 0xFFFFU, true},
        /* Adjacent bits on opposite sides of the single/multi-turn boundary. */
        {UINT64_C(0x20000300012), 0x40000U, 1, false},
        {UINT64_C(0x28000000038), 1, 0x8000U, false}
    };
    endat_packet_t packet = {.cmd.command = ENDAT_CMD_TX_POSITION};
    endat_transport_t exchange = pack_request(&packet);
    exchange.rx.response_nbits = 42U;
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        exchange.rx.response = cases[i].frame;
        assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
        assert(packet.pos_present && packet.pos.err_flag1 == cases[i].f1);
        assert(packet.pos.pos_one_revol == cases[i].single_turn);
        assert(packet.pos.rev_counter == cases[i].multi_turn);
    }
}

static void test_parameter_boundaries(void)
{
    endat_packet_t packet = {.cmd = {ENDAT_CMD_RX_PARAMETERS, 0, 0}};
    endat_transport_t exchange = pack_request(&packet);
    assert(exchange.tx_command == UINT32_C(0x1C000000));
    exchange.rx.response = UINT64_C(0x20000018);
    exchange.rx.response_nbits = 30U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(packet.parameter_present && packet.parameter.value == 0U);
    assert(packet.parameter.address == 0U);

    /* Reuse the same objects for a read, ignoring the old write value. */
    packet.cmd = (endat_device_frame_t){ENDAT_CMD_TX_PARAMETERS, 0xFFU, 0x1234U};
    assert(endat_pack(&packet, &exchange) == ENDAT_OK);
    assert(exchange.rx.response_nbits == 0U && exchange.rx.response == 0U);
    assert(exchange.tx_command == UINT32_C(0x23FF0000));
    exchange.rx.response = UINT64_C(0x3FFFFFF2);
    exchange.rx.response_nbits = 30U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(packet.parameter_present && packet.parameter.address == 0xFFU);
    assert(packet.parameter.value == UINT16_MAX);
}

static void test_command_and_address_ranges(void)
{
    for (unsigned code = 0; code < 64U; ++code) {
        if (code == 0x07U || code == 0x0EU || code == 0x1CU || code == 0x23U ||
            endat_is_position_22((endat_cmd_e)code)) {
            continue; /* Supported commands have their own tests. */
        }
        endat_packet_t packet = {.cmd.command = (endat_cmd_e)code};
        endat_transport_t exchange = {.tx_command = 7U, .tx_command_nbits = 6U};
        assert(endat_pack(&packet, &exchange) == ENDAT_ERR_UNSUPPORTED_CMD);
        assert(exchange.tx_command_nbits == 0U && exchange.tx_command == 0U);
        exchange.command = packet.cmd.command;
        assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_UNSUPPORTED_CMD);
    }

    /* Check encoding of the address field, independent of encoder memory maps. */
    for (uint16_t address = 0; address < 256U; ++address) {
        uint32_t bits = (uint32_t)address << 16U;
        check_request(ENDAT_CMD_SELECT_MEMORY, address, 0xA55A, 30, 0x0E000000UL | bits);
        check_request(ENDAT_CMD_TX_PARAMETERS, address, 0xA55A, 30, 0x23000000UL | bits);
        check_request(ENDAT_CMD_RX_PARAMETERS, address, 0xA55A, 30, 0x1C00A55AUL | bits);
    }
}

static void test_invalid_replies(void)
{
    const struct {
        endat_device_frame_t request;
        uint64_t frame;
        uint16_t width;
    } cases[] = {
        {{ENDAT_CMD_TX_POSITION, 0, 0}, UINT64_C(0x2A2C4B8B274), 42},
        {{ENDAT_CMD_SELECT_MEMORY, 0xA1, 0}, UINT64_C(0x343BD5BE), 30},
        {{ENDAT_CMD_RX_PARAMETERS, 0x96, 0xABCD}, UINT64_C(0x32D579A3), 30},
        {{ENDAT_CMD_TX_PARAMETERS, 0x0D, 0}, UINT64_C(0x21B86B44), 30}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        endat_packet_t packet = {.cmd = cases[i].request};
        endat_transport_t exchange = pack_request(&packet);
        const uint16_t width = cases[i].width;
        exchange.rx.response_nbits = width;
        for (unsigned bit = 0; bit < width; ++bit) {
            /* A good reply followed by a bad one must invalidate old results. */
            exchange.rx.response = cases[i].frame;
            assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
            exchange.rx.response ^= UINT64_C(1) << bit;
            endat_status_e expected = bit + 1U == width
                ? ENDAT_ERR_INVALID_START_BIT : ENDAT_ERR_CRC_MISMATCH;
            assert(endat_unpack(&packet, &exchange) == expected);
            assert(!packet.pos_present && !packet.parameter_present);
        }

        exchange.rx.response = cases[i].frame;
        const uint16_t bad_lengths[] = {0, 1, width - 1, width + 1, 64, 65, UINT16_MAX};
        for (size_t j = 0; j < sizeof bad_lengths / sizeof bad_lengths[0]; ++j) {
            exchange.rx.response_nbits = bad_lengths[j];
            assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_INVALID_LENGTH);
        }
    }
}

static void test_position_22_and_ai(void)
{
    endat_packet_t packet = {.cmd.command = ENDAT_CMD_TX_POSITION_WITH_INFO};
    endat_transport_t exchange;
    assert(endat_pack(&packet, &exchange) == ENDAT_OK);
    assert(exchange.tx_command == 0x38U && exchange.tx_command_nbits == 6U);
    assert(exchange.rx_expected_nbits == 43U && exchange.tx_supplement_nbits == 0U);
    exchange.rx.response_nbits = 43U;
    exchange.rx.response = UINT64_C(0x50000000007);
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(packet.pos_present && !packet.pos.err_flag1 && !packet.pos.err_flag2);
    assert(packet.pos.pos_one_revol == 0U && packet.pos.rev_counter == 0U);
    exchange.rx.response = UINT64_C(0x40000000014);
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(!packet.pos.err_flag1 && packet.pos.err_flag2);
    exchange.rx.response = UINT64_C(0x7000000000A);
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(packet.pos.err_flag1 && !packet.pos.err_flag2);
    exchange.rx.response = UINT64_C(0x6FFFFFFFFF1);
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(packet.pos.err_flag1 && packet.pos.err_flag2);
    assert(packet.pos.pos_one_revol == 524287U && packet.pos.rev_counter == 65535U);

    exchange.rx.add_info1 = UINT32_C(0x14224685);
    exchange.rx.add_info2 = UINT32_C(0x0A2ACF0B);
    exchange.rx.add_info1_nbits = exchange.rx.add_info2_nbits = 30U;
    exchange.rx.add_info1_expected = exchange.rx.add_info1_present = true;
    exchange.rx.add_info2_expected = exchange.rx.add_info2_present = true;
    assert(endat_unpack(&packet, &exchange) == ENDAT_OK);
    assert(packet.add_info1_present && packet.add_info2_present);
    assert(packet.add_info1.wrn && !packet.add_info1.rm && packet.add_info1.busy);
    assert(packet.add_info1.info == 1U && packet.add_info1.adr_or_data == 0x12U);
    assert(packet.add_info1.data == 0x34U && packet.add_info1.crc == 5U);
    assert(!packet.add_info2.wrn && packet.add_info2.rm && !packet.add_info2.busy);
    assert(packet.add_info2.info == 17U && packet.add_info2.adr_or_data == 0x56U);
    assert(packet.add_info2.data == 0x78U && packet.add_info2.crc == 11U);

    exchange.rx.add_info2 = UINT32_C(0x14224685);
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_PHASE);
    exchange.rx.add_info2 = UINT32_C(0x0A2ACF0B);
    exchange.rx.response ^= 1U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_CRC_MISMATCH);
    assert(!packet.pos_present && !packet.add_info1_present && !packet.add_info2_present);
    exchange.rx.response ^= 1U;
    exchange.rx.add_info1 ^= 1U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_AI1_CRC_MISMATCH);
    exchange.rx.add_info1 ^= 1U;
    exchange.rx.add_info2 ^= 1U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_AI2_CRC_MISMATCH);
    exchange.rx.add_info2 ^= 1U;
    exchange.rx.add_info2 |= UINT32_C(1) << 29U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_AI_LEADING_BIT);
    exchange.rx.add_info2_nbits = 29U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_AI_LENGTH);
    exchange.rx.response_nbits = 42U;
    assert(endat_unpack(&packet, &exchange) == ENDAT_ERR_INVALID_LENGTH);
}

static void test_supplements(void)
{
    endat_packet_t packet = {.cmd = {ENDAT_CMD_TX_POSITION_SELECT_MEMORY, 0x50U, 0U}};
    endat_transport_t exchange;
    assert(endat_pack(&packet, &exchange) == ENDAT_OK);
    assert(exchange.tx_command == 0x09U && exchange.tx_command_nbits == 6U);
    assert(exchange.tx_supplement == 0x150U && exchange.tx_supplement_nbits == 9U);
    assert(exchange.add_info1_control == ENDAT_AI_NO_CHANGE);
    assert(exchange.add_info2_control == ENDAT_AI_ENABLE);
    assert(!exchange.rx.add_info2_expected && exchange.rx_expected_nbits == 43U);
    packet.cmd.mrs_or_adr = 0x4FU;
    assert(endat_pack(&packet, &exchange) == ENDAT_OK);
    assert(exchange.add_info1_control == ENDAT_AI_DISABLE && exchange.tx_supplement == 0x14FU);
    packet.cmd.mrs_or_adr = 0x42U;
    assert(endat_pack(&packet, &exchange) == ENDAT_ERR_UNSUPPORTED_MRS);
    packet.cmd = (endat_device_frame_t){ENDAT_CMD_TX_POSITION_RX_PARAMETERS, 0x96U, 0xABCDU};
    assert(endat_pack(&packet, &exchange) == ENDAT_OK);
    assert(exchange.tx_command == 0x1BU && exchange.tx_command_nbits == 6U);
    assert(exchange.tx_supplement == 0x196ABCDU && exchange.tx_supplement_nbits == 25U);
    packet.cmd.command = ENDAT_CMD_TX_POSITION_TX_PARAMETERS;
    assert(endat_pack(&packet, &exchange) == ENDAT_OK);
    assert(exchange.tx_command == 0x24U && exchange.tx_command_nbits == 6U);
    assert(exchange.tx_supplement == 0x196U && exchange.tx_supplement_nbits == 9U);
}

int main(void)
{
    test_pack();
    test_position();
    test_memory_selection();
    test_parameter_write();
    test_parameter_read();
    test_crc();
    test_crc_boundaries();
    test_position_boundaries();
    test_parameter_boundaries();
    test_command_and_address_ranges();
    test_invalid_replies();
    test_position_22_and_ai();
    test_supplements();
    puts("EnDat tests passed.");
    return 0;
}
