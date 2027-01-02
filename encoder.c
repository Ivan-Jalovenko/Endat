#include "simulation.h"

#include <errno.h>

#define MEMORY_SIZE (1U << ENDAT_ADDRESS_BITS)
#define PARAMETER_PAYLOAD_BITS (ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS)

typedef enum {
    RX_OPENING,
    RX_COMMAND,
    TURN_TO_ENCODER,
    WAIT_START,
    TX_MAIN,
    TX_TRUNCATED,
    TX_SILENT,
    TX_AI2,
    TX_AI1,
    TURN_TO_MASTER,
    RX_SUPPLEMENT
} encoder_phase_e;

typedef struct {
    uint16_t memory[MEMORY_SIZE][MEMORY_SIZE];
    uint16_t selected_range;
    uint32_t random_state;
    endat_sim_position_e position;
    endat_ai_config_t ai;
    uint16_t ack_address;
    uint16_t ack_value;
    bool parameter_ack_available;
    bool reply_busy;
    bool defer_selection_on_busy;
    unsigned int busy_replies;
    endat_sim_fault_e fault;
    uint16_t response_delay_clocks;
    uint16_t delay_left;
    bool suppress_start;
    bool second_handoff_clock;
    encoder_phase_e phase;
    endat_cmd_e command;
    uint32_t request;
    uint16_t received_bits;
    uint16_t expected_request_bits;
    uint64_t response;
    uint16_t response_bits_left;
    uint32_t ai1_response;
    uint32_t ai2_response;
} encoder_t;

static uint32_t next_random(encoder_t *encoder)
{
    /* Unsigned wraparound gives the same sequence on every host. */
    encoder->random_state = encoder->random_state * UINT32_C(1664525) +
                            UINT32_C(1013904223);
    return encoder->random_state;
}

static uint64_t position_payload(encoder_t *encoder, bool version22)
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

    /* F1=0 and (when transmitted) F2=1 indicate no error. */
    uint64_t payload = version22 ? 1U : 0U;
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
        case ENDAT_CMD_TX_POSITION_WITH_INFO:
        case ENDAT_CMD_TX_POSITION_SELECT_MEMORY:
        case ENDAT_CMD_TX_POSITION_RX_PARAMETERS:
        case ENDAT_CMD_TX_POSITION_TX_PARAMETERS:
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

static uint64_t make_reply(uint64_t payload, uint16_t payload_bits, bool leading_high)
{
    uint16_t crc = 0U;
    /* All callers supply a fixed, valid payload width. */
    (void)endat_calculate_crc(payload, payload_bits, &crc);
    uint64_t leading = (uint64_t)leading_high << payload_bits;
    return ((leading | payload) << ENDAT_CRC_BITS) | crc;
}

static uint32_t make_ai(const encoder_t *encoder, uint16_t mrs)
{
    uint16_t data = 0U;
    uint16_t identifier = mrs & 0x1FU;
    switch (mrs) {
    case ENDAT_MRS_AI1_DIAGNOSIS:
        data = 0x125AU;
        break;
    case ENDAT_MRS_AI1_TEMPERATURE_1:
        data = 0x0032U;
        break;
    case ENDAT_MRS_AI2_COMMUTATION:
        data = 0x3456U;
        break;
    case ENDAT_MRS_AI2_ACCELERATION:
        data = 0x0078U;
        break;
    case ENDAT_MRS_AI1_ACK_MRS_CODE:
        data = (uint16_t)(encoder->selected_range << 8U);
        break;
    case ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB:
    case ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB:
        if (encoder->parameter_ack_available && !encoder->reply_busy) {
            uint16_t byte = mrs == ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB ?
                            (uint16_t)(encoder->ack_value & 0xFFU) : encoder->ack_value >> 8U;
            data = (uint16_t)((encoder->ack_address << 8U) | byte);
        } else {
            /* An unavailable acknowledgement is an AI1 NOP in this model. */
            identifier = 0U;
        }
        break;
    default: /* NOP carries status and the identifier, with zero filler. */
        break;
    }

    uint32_t payload = (UINT32_C(1) << 22U) | ((uint32_t)encoder->reply_busy << 21U) |
                       ((uint32_t)identifier << 16U) | data;
    return (uint32_t)make_reply(payload, ENDAT_AI_PAYLOAD_BITS, false);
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

    endat_cmd_e command = (endat_cmd_e)(request >> (received_bits - ENDAT_COMMAND_BITS));
    encoder->command = command;
    bool version22 = endat_is_position_22(command);
    encoder->reply_busy = version22 && encoder->busy_replies != 0U &&
                          (encoder->ai.add_info1_enabled || encoder->ai.add_info2_enabled);
    if (encoder->reply_busy) {
        --encoder->busy_replies;
    }
    uint64_t payload;
    uint16_t payload_bits;
    if (command == ENDAT_CMD_TX_POSITION || version22) {
        payload = position_payload(encoder, version22);
        payload_bits = (uint16_t)((version22 ? 2U : 1U) + ENDAT_POSITION_BITS);
        if (version22 && encoder->ai.add_info2_enabled) {
            encoder->ai2_response = make_ai(encoder, encoder->ai.add_info2_mrs);
        }
        if (version22 && encoder->ai.add_info1_enabled) {
            encoder->ai1_response = make_ai(encoder, encoder->ai.add_info1_mrs);
        }
    } else {
        uint16_t address = (uint16_t)((request >> ENDAT_PARAMETER_BITS) & (MEMORY_SIZE - 1U));
        uint16_t value = 0U;
        if (command == ENDAT_CMD_SELECT_MEMORY) {
            encoder->selected_range = address;
            encoder->parameter_ack_available = false;
        } else if (command == ENDAT_CMD_RX_PARAMETERS) {
            value = (uint16_t)request;
            encoder->memory[encoder->selected_range][address] = value;
        } else {
            value = encoder->memory[encoder->selected_range][address];
        }
        payload = ((uint64_t)address << ENDAT_PARAMETER_BITS) | value;
        payload_bits = PARAMETER_PAYLOAD_BITS;
    }

    encoder->response = make_reply(payload, payload_bits, true);
    if (command == ENDAT_CMD_TX_POSITION_WITH_INFO && encoder->fault == ENDAT_SIM_POSITION_BAD_CRC) {
        encoder->response ^= 1U;
        encoder->fault = ENDAT_SIM_NO_FAULT;
    }
    encoder->response_bits_left = (uint16_t)(1U + payload_bits + ENDAT_CRC_BITS);
    encoder->delay_left = encoder->response_delay_clocks;
    encoder->phase = WAIT_START;
}

static bool receive_supplement(encoder_t *encoder, bool bit)
{
    uint16_t width = endat_supplement_nbits(encoder->command);
    if (encoder->received_bits == 0U && !bit) {
        return false;
    }
    encoder->request = (encoder->request << 1U) | (bit ? 1U : 0U);
    if (++encoder->received_bits < width) {
        return true;
    }
    uint32_t request = encoder->request;
    encoder->request = 0U;
    encoder->received_bits = 0U;
    encoder->phase = RX_OPENING;

    bool write = encoder->command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS;
    unsigned int address_shift = write ? ENDAT_PARAMETER_BITS : 0U;
    uint16_t address = (uint16_t)((request >> address_shift) & (MEMORY_SIZE - 1U));
    if (encoder->command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY) {
        int channel = endat_mrs_channel(address);
        if (channel < 0) {
            return false;
        }
        if (channel == 0) {
            encoder->selected_range = address;
            encoder->parameter_ack_available = false;
        } else {
            endat_apply_ai_selection(&encoder->ai, address, channel);
        }
    } else {
        uint16_t *value = &encoder->memory[encoder->selected_range][address];
        if (write) {
            *value = (uint16_t)request;
        }
        /* Replace the old acknowledgement only after the new supplement. */
        encoder->ack_address = encoder->fault == ENDAT_SIM_ACK_WRONG_ADDRESS ?
                               (uint16_t)(address ^ 1U) : address;
        encoder->ack_value = encoder->fault == ENDAT_SIM_ACK_WRONG_VALUE ?
                             (uint16_t)(*value ^ 1U) : *value;
        encoder->parameter_ack_available = encoder->fault != ENDAT_SIM_ACK_OMIT;
    }
    return true;
}

static void advance_response(encoder_t *encoder)
{
    if (encoder->phase == TX_MAIN && endat_is_position_22(encoder->command) &&
        encoder->ai.add_info2_enabled) {
        encoder->phase = TX_AI2;
        encoder->response = encoder->ai2_response;
        encoder->response_bits_left = ENDAT_AI_BLOCK_BITS;
    } else if ((encoder->phase == TX_MAIN || encoder->phase == TX_AI2) &&
               endat_is_position_22(encoder->command) && encoder->ai.add_info1_enabled) {
        encoder->phase = TX_AI1;
        encoder->response = encoder->ai1_response;
        encoder->response_bits_left = ENDAT_AI_BLOCK_BITS;
    } else {
        /* BUSY on DATA ends a parameter exchange at the last response bit.
           Both sides omit the supplement and can send another command. */
        bool busy_memory = encoder->reply_busy &&
                           (endat_is_parameter_22(encoder->command) ||
                            (encoder->command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY &&
                             encoder->defer_selection_on_busy));
        encoder->phase = busy_memory || endat_supplement_nbits(encoder->command) == 0U ?
                         RX_OPENING : TURN_TO_MASTER;
    }
}

static void process_line(encoder_t *encoder, endat_shared_t *shared)
{
    shared->phase_error = false;
    shared->reply_valid = false;
    shared->encoder_transmitting = false;

    switch (encoder->phase) {
    case RX_OPENING:
    case TURN_TO_MASTER:
        /* Release first, then allow one clock for the master to enable. */
        shared->phase_error = shared->master_transmitting != encoder->second_handoff_clock ||
                              shared->master_bit_valid;
        if (encoder->second_handoff_clock) {
            encoder->phase = encoder->phase == RX_OPENING ? RX_COMMAND : RX_SUPPLEMENT;
        }
        encoder->second_handoff_clock = !encoder->second_handoff_clock;
        return;

    case RX_COMMAND:
        if (!shared->master_transmitting || !shared->master_bit_valid) {
            shared->phase_error = true;
            return;
        }
        receive_bit(encoder, shared->master_data);
        if (encoder->received_bits == ENDAT_COMMAND_BITS && encoder->expected_request_bits == 0U) {
            shared->phase_error = true;
        } else if (encoder->received_bits == encoder->expected_request_bits) {
            encoder->phase = TURN_TO_ENCODER;
        }
        return;

    case TURN_TO_ENCODER:
        /* Master release occupies one full clock before encoder enable. */
        shared->phase_error = shared->master_transmitting;
        if (encoder->second_handoff_clock) {
            shared->encoder_transmitting = true;
            shared->encoder_data = false;
            encoder->defer_selection_on_busy = shared->defer_selection_on_busy;
            prepare_response(encoder);
        }
        encoder->second_handoff_clock = !encoder->second_handoff_clock;
        return;

    case RX_SUPPLEMENT:
        shared->phase_error = !shared->master_transmitting || !shared->master_bit_valid ||
                              !receive_supplement(encoder, shared->master_data);
        return;

    case WAIT_START:
        shared->encoder_transmitting = true;
        shared->encoder_data = false;
        if (encoder->suppress_start) return;
        if (encoder->delay_left != 0U) {
            --encoder->delay_left;
            return;
        }
        encoder->phase = TX_MAIN;
        break;

    case TX_TRUNCATED:
        shared->encoder_transmitting = true;
        shared->reply_valid = true;
        shared->encoder_data = ((encoder->response >> (encoder->response_bits_left - 1U)) & 1U) != 0U;
        encoder->phase = TX_SILENT;
        return;

    case TX_SILENT:
        return;

    case TX_MAIN:
    case TX_AI2:
    case TX_AI1:
        break;
    }

    /* The encoder owns DATA through the last sampled bit of each field. */
    shared->encoder_transmitting = true;
    shared->reply_valid = true;
    --encoder->response_bits_left;
    shared->encoder_data = ((encoder->response >> encoder->response_bits_left) & 1U) != 0U;
    if (encoder->phase == TX_MAIN && encoder->fault == ENDAT_SIM_RESPONSE_TRUNCATED) {
        /* Emit the start and first payload bit, then stop driving DATA. */
        encoder->fault = ENDAT_SIM_NO_FAULT;
        encoder->phase = TX_TRUNCATED;
    } else if (encoder->response_bits_left == 0U) {
        advance_response(encoder);
    }
}

int endat_encoder_run(endat_shared_t *shared, endat_sim_options_t options)
{
    encoder_t encoder = {
        .random_state = options.seed, .position = options.position,
        .busy_replies = options.initial_busy_replies, .fault = options.fault,
        .response_delay_clocks = options.response_delay_clocks, .suppress_start = options.suppress_start
    };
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
        process_line(&encoder, shared);
        shared->command_ready = encoder.phase == RX_OPENING && !encoder.second_handoff_clock;
        if (sem_post(&shared->step_complete) == -1) {
            return 1;
        }
    }
}
