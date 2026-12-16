/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <array>
#include <random>

#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/Prbs9.hpp"
#include "protocols/M17/Utils.hpp"

using namespace M17;

static softFrame_t softBits(const frame_t &frame)
{
    softFrame_t soft;
    for (size_t i = 0; i < soft.size(); i++)
        soft[i] = getBit(frame, i) ? UINT16_MAX : 0;

    return soft;
}

TEST_CASE("PRBS9 has period 511", "[m17][bert]")
{
    Prbs9Generator gen;
    std::array<uint8_t, 511> first;
    for (auto &b : first)
        b = gen.next();

    for (size_t i = 0; i < first.size(); i++)
        REQUIRE(gen.next() == first[i]);

    // 256 ones and 255 zeros in one period
    size_t ones = 0;
    for (auto b : first)
        ones += b;
    REQUIRE(ones == 256);
}

TEST_CASE("BERT frames decode back to the PRBS9 sequence", "[m17][bert]")
{
    FrameEncoder encoder;
    FrameDecoder decoder;
    Prbs9Generator gen;
    frame_t frame;

    decoder.reset();
    for (int i = 0; i < 10; i++) {
        encoder.encodeBertFrame(gen, frame);
        REQUIRE(decoder.decodeFrame(softBits(frame)) == FrameType::BERT);
        REQUIRE(decoder.bertBitErrors() == 0);
    }

    // The checker locks within the first frame and sees no errors
    REQUIRE(decoder.bertChecker().isLocked());
    REQUIRE(decoder.bertChecker().errors() == 0);
    REQUIRE(decoder.bertChecker().bits() >= 9 * BERT_BITS);
}

TEST_CASE("BERT channel bit errors are counted and corrected", "[m17][bert]")
{
    FrameEncoder encoder;
    FrameDecoder decoder;
    Prbs9Generator gen;
    frame_t frame;
    std::mt19937 rng(17);

    decoder.reset();
    encoder.encodeBertFrame(gen, frame);
    decoder.decodeFrame(softBits(frame));

    for (int i = 0; i < 20; i++) {
        encoder.encodeBertFrame(gen, frame);

        // Flip five payload bits, spread over the frame
        for (int e = 0; e < 5; e++) {
            size_t bit = 16 + (rng() % 368);
            size_t byte = bit / 8;
            frame[byte] ^= (0x80 >> (bit % 8));
        }

        decoder.decodeFrame(softBits(frame));
        // Flips landing on the same bit twice cancel out
        REQUIRE(decoder.bertBitErrors() <= 5);
        REQUIRE(decoder.bertBitErrors() >= 1);
    }

    // Five errors in 368 coded bits are well within the code's reach
    REQUIRE(decoder.bertChecker().errors() == 0);
}

TEST_CASE("PRBS9 checker locks mid-sequence and counts errors", "[m17][bert]")
{
    Prbs9Generator gen;
    for (int i = 0; i < 100; i++)
        gen.next();

    std::array<uint8_t, BERT_PAYLOAD_BYTES> bits;
    auto fill = [&]() {
        bits.fill(0);
        for (size_t i = 0; i < BERT_BITS; i++)
            if (gen.next())
                bits[i / 8] |= (0x80 >> (i % 8));
    };

    Prbs9Checker checker;
    fill();
    checker.checkFrame(bits.data(), BERT_BITS);
    REQUIRE(checker.isLocked());
    REQUIRE(checker.errors() == 0);

    fill();
    bits[3] ^= 0x10;
    bits[20] ^= 0x01;
    checker.checkFrame(bits.data(), BERT_BITS);
    REQUIRE(checker.errors() == 2);
    REQUIRE(checker.bits() > BERT_BITS);
}
