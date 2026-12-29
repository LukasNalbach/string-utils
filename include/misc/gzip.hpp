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
 * @file gzip.hpp
 * @brief random access to the uncompressed bytes of a gzip file (also with several members, e.g. a BGZF file)
 */

#ifndef STRING_UTILS_MISC_GZIP_HPP
#define STRING_UTILS_MISC_GZIP_HPP

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <misc/input_decoder.hpp>

// the first byte of a gzip member (RFC 1952)
inline constexpr uint8_t gzip_first_byte = 0x1f;

/**
 * @brief returns whether a file starts with the header of a gzip member with the compression method deflate (RFC 1952)
 * @param path path of the file
 */
bool is_gzip_file(const std::string& path);

/**
 * @brief positions of a gzip file at which the decompression can start (checkpoints). The constructor decompresses the
 *        whole file once in parallel and checks the checksums and the lengths of all members.
 */
class gzip_index {
public:
    // a position at which the decompression can start
    struct checkpoint {
        uint64_t pos; // position in the uncompressed bytes
        uint64_t bit; // position in the file in bits: the start of a deflate block or of a gzip member
    };

private:
    struct window_map; // the uncompressed bytes before each checkpoint (compressed)

    uint64_t length = 0; // number of uncompressed bytes
    std::vector<checkpoint> checkpoints; // in ascending order; the first one has pos = 0 (empty if length = 0)
    std::shared_ptr<const window_map> windows; // see window()

public:
    /**
     * @brief builds the index of a gzip file
     * @param path path of the file
     * @param num_threads number of threads to use
     * @throws std::runtime_error if the file cannot be read, is damaged or ends too early
     */
    gzip_index(const std::string& path, uint64_t num_threads);

    // returns the number of uncompressed bytes
    uint64_t size() const { return length; }

    /**
     * @brief returns the last checkpoint c with c.pos <= pos
     * @param pos [0..size()-1] position in the uncompressed bytes
     */
    const checkpoint& last_checkpoint(uint64_t pos) const;

    /**
     * @brief returns the uncompressed bytes before a checkpoint that the blocks after it refer to (at most 32 KiB, empty if
     *        there are none)
     * @param c a checkpoint of the index
     */
    std::vector<uint8_t> window(const checkpoint& c) const;
};

/**
 * @brief reads ranges of the uncompressed bytes of a gzip file; a range that starts at most history_bytes bytes before the
 *        end of the last one is decompressed from there on, another range from the last checkpoint before it on
 */
class gzip_decoder : public input_decoder {
private:
    struct state; // the state of the decompression
    std::unique_ptr<state> s;

public:
    // number of bytes before the end of the range read last that are kept (the length of the window of deflate)
    static constexpr uint64_t history_bytes = 32 * 1024;

    /**
     * @brief opens a gzip file
     * @param path path of the file
     * @param index the index of the file
     */
    gzip_decoder(const std::string& path, std::shared_ptr<const gzip_index> index);
    ~gzip_decoder() override;

    uint64_t size() const override;
    void read(uint64_t beg, uint64_t end, uint8_t* dst) override;
};

#endif // STRING_UTILS_MISC_GZIP_HPP
