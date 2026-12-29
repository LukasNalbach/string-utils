/**
 * part of LukasNalbach/string-utils
 *
 * MIT License
 *
 * Copyright (c) Lukas Nalbach
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */


/**
 * @file input_decoder.hpp
 * @brief interface of the decoders of compressed input files (see input_reader)
 */

#ifndef STRING_UTILS_MISC_INPUT_DECODER_HPP
#define STRING_UTILS_MISC_INPUT_DECODER_HPP

#include <cstdint>

/**
 * @brief reads ranges of the bytes that a compressed file describes (its text); several threads need one decoder each
 */
class input_decoder {
public:
    input_decoder() = default;
    virtual ~input_decoder() = default;

    input_decoder(const input_decoder&) = delete;
    input_decoder& operator=(const input_decoder&) = delete;

    // returns the number of bytes of the text
    virtual uint64_t size() const = 0;

    /**
     * @brief reads the bytes [beg, end) of the text
     * @param beg [0..end] first position of the range
     * @param end [beg..size()] position after the last position of the range
     * @param dst the bytes are written to dst[0..end-beg-1]
     * @throws std::runtime_error if the file cannot be read or is damaged
     */
    virtual void read(uint64_t beg, uint64_t end, uint8_t* dst) = 0;
};

#endif // STRING_UTILS_MISC_INPUT_DECODER_HPP
