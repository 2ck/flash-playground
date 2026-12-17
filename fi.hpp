#pragma once

#include <cstddef>
#include <cstdint>

#include "util/logger.hpp"

class FI {
  public:
    enum event_type {
        BEFORE_READ,
        AFTER_READ,
        BEFORE_WRITE,
        AFTER_WRITE,
        BEFORE_ERASE,
        AFTER_ERASE,
    };

    // Called to let the FI know that a call to the flash interface is going to
    // happen, or has just happened. Then we can choose to inject into the flash
    // itself, or into the "bus", aka the buffer being passed around, leaving
    // the flash unchanged.
    // NOTE: beware of the side effects of overwriting buf when it's the op
    // destination
    void notify(event_type type, uint8_t *flash_loc, uint8_t *buf, size_t len) {
        switch (type) {
        case BEFORE_READ:
            // FI in flash location before it is read
            break;
        case AFTER_READ:
            // FI on "bus" after a read
            // re-reading from flash can catch this

            // flip a single random bit, chosen by fair dice roll
            // flip_bit(buf, len, 4);
            break;
        case BEFORE_WRITE:
            // FI on "bus" before a write
            // reading and re-writing can catch this
            // equivalent result to AFTER_WRITE case
            break;
        case AFTER_WRITE:
            // FI in flash location after it is written
            // reading and re-writing can catch this
            break;
        case BEFORE_ERASE:
            // FI before an erase does nothing
            break;
        case AFTER_ERASE:
            break;
        default:
            LOG_WARN("Invalid event_type");
        }
    }

    void flip_bit(uint8_t *buf, size_t len, size_t bit_loc) {
        if (bit_loc <= len * 8) {
            buf[bit_loc / 8] ^= (1 << (bit_loc % 8));
        } else {
            LOG_ERR("loc %zu out of bounds", bit_loc);
        }
    }
};
