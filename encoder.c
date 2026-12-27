#include "simulation.h"

#include <errno.h>

#define MEMORY_SIZE (1U << ENDAT_ADDRESS_BITS)
#define PARAMETER_PAYLOAD_BITS (ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS)

typedef struct {
    uint16_t memory[MEMORY_SIZE][MEMORY_SIZE];
    uint16_t selected_range;
    uint32_t random_state;
    endat_sim_position_e position;
    uint32_t request;
    uint16_t received_bits;
    uint16_t expected_request_bits;
    uint64_t response;
    uint16_t response_bits_left;
} encoder_t;

static uint32_t next_random(encoder_t *encoder)
{
    /* Unsigned wraparound gives the same sequence on every host. */
    encoder->random_state = encoder->random_state * UINT32_C(1664525) +
                            UINT32_C(1013904223);
    return encoder->random_state;
}

static uint64_t position_payload(encoder_t *encoder)
{
    const uint32_t single_max = (UINT32_C(1) << ENDAT_SINGLE_TURN_BITS) - 1U;
    const uint32_t multi_max = (UINT32_C(1) << ENDAT_MULTI_TURN_BITS) - 1U;
    uint32_t single_turn = 0U;
    uint32_t multi_turn = 0U;
    if (encoder->position == ENDAT_POSITION_MAXIMUM) {
        single_turn = single_max;
        multi_turn = multi_max;
    } else if (encoder->position == ENDAT_POSITION_RANDOM) {
        single_turn = next_random(encoder) >> (32U - ENDAT_SINGLE_TURN_BITS);
        multi_turn = next_random(encoder) >> (32U - ENDAT_MULTI_TURN_BITS);
    }

    uint64_t payload = 0U; /* F1 is the first bit and remains zero. */
    for (unsigned int i = 0U; i < ENDAT_SINGLE_TURN_BITS; ++i) {
        payload = (payload << 1U) | ((single_turn >> i) & 1U);
    }
    for (unsigned int i = 0U; i < ENDAT_MULTI_TURN_BITS; ++i) {
        payload = (payload << 1U) | ((multi_turn >> i) & 1U);
    }
    return payload;
}

static void receive_bit(encoder_t *encoder, bool bit)
{
    if (encoder->received_bits >= ENDAT_COMMAND_BITS &&
        encoder->received_bits >= encoder->expected_request_bits) {
        /* Discard an overlong request, including any precomputed length. */
        encoder->expected_request_bits = 0U;
        return;
    }
    encoder->request = (encoder->request << 1U) | (bit ? 1U : 0U);
    ++encoder->received_bits;
    if (encoder->received_bits == ENDAT_COMMAND_BITS) {
        switch (encoder->request) {
        case ENDAT_CMD_TX_POSITION:
            encoder->expected_request_bits = ENDAT_COMMAND_BITS;
            break;
        case ENDAT_CMD_SELECT_MEMORY:
        case ENDAT_CMD_RX_PARAMETERS:
        case ENDAT_CMD_TX_PARAMETERS:
            encoder->expected_request_bits = ENDAT_COMMAND_BITS + PARAMETER_PAYLOAD_BITS;
            break;
        default:
            break;
        }
    }
}

static void prepare_response(encoder_t *encoder)
{
    uint32_t request = encoder->request;
    uint16_t received_bits = encoder->received_bits;
    bool complete = received_bits >= ENDAT_COMMAND_BITS &&
                    received_bits == encoder->expected_request_bits;
    encoder->request = 0U;
    encoder->received_bits = 0U;
    encoder->expected_request_bits = 0U;
    if (!complete) {
        return;
    }

    uint32_t command = request >> (received_bits - ENDAT_COMMAND_BITS);
    uint64_t payload;
    uint16_t payload_bits;
    if (command == ENDAT_CMD_TX_POSITION) {
        payload = position_payload(encoder);
        payload_bits = 1U + ENDAT_POSITION_BITS;
    } else {
        uint16_t address = (uint16_t)((request >> ENDAT_PARAMETER_BITS) & (MEMORY_SIZE - 1U));
        uint16_t value = 0U;
        if (command == ENDAT_CMD_SELECT_MEMORY) {
            encoder->selected_range = address;
        } else if (command == ENDAT_CMD_RX_PARAMETERS) {
            value = (uint16_t)request;
            encoder->memory[encoder->selected_range][address] = value;
        } else {
            value = encoder->memory[encoder->selected_range][address];
        }
        payload = ((uint64_t)address << ENDAT_PARAMETER_BITS) | value;
        payload_bits = PARAMETER_PAYLOAD_BITS;
    }

    uint16_t crc;
    if (endat_calculate_crc(payload, payload_bits, &crc) == ENDAT_CRC_OK) {
        /* Insert the start bit above the payload, then append the CRC. */
        encoder->response = (((UINT64_C(1) << payload_bits) | payload) << ENDAT_CRC_BITS) | crc;
        encoder->response_bits_left = (uint16_t)(1U + payload_bits + ENDAT_CRC_BITS);
    }
}

int endat_encoder_run(endat_shared_t *shared, endat_sim_options_t options)
{
    encoder_t encoder = {.random_state = options.seed, .position = options.position};
    for (;;) {
        int result;
        do {
            result = sem_wait(&shared->encoder_step);
        } while (result == -1 && errno == EINTR);
        if (result == -1) {
            return 1;
        }
        if (shared->shutdown) {
            return 0;
        }
        if (shared->master_transmitting) {
            encoder.response_bits_left = 0U;
            receive_bit(&encoder, shared->data);
        } else {
            if (encoder.received_bits != 0U) {
                prepare_response(&encoder);
            }
            shared->reply_valid = encoder.response_bits_left != 0U;
            shared->data = false;
            if (shared->reply_valid) {
                --encoder.response_bits_left;
                shared->data = ((encoder.response >> encoder.response_bits_left) & 1U) != 0U;
            }
        }
        if (sem_post(&shared->step_complete) == -1) {
            return 1;
        }
    }
}
