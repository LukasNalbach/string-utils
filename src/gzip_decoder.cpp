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
 * @file gzip_decoder.cpp
 * @brief decompresses ranges of a gzip file with zlib-ng
 */

#include <algorithm>
#include <climits>
#include <cstring>
#include <stdexcept>
#define ZLIB_CONST // the compressed bytes are const
#include <zlib.h>
#include <misc/files.hpp>
#include <misc/gzip.hpp>
#include <misc/memory.hpp>

namespace {

// the values of the window size of inflateInit2 for a deflate stream without a header and for a gzip member
constexpr int deflate_window_bits = -MAX_WBITS;
constexpr int gzip_window_bits = MAX_WBITS + 16;
// length in bytes of the checksum and the length at the end of a gzip member
constexpr uint64_t gzip_footer_bytes = 2 * sizeof(uint32_t);
// number of bytes that are decompressed at once
constexpr uint64_t step_bytes = direct_reader::block;

} // namespace

struct gzip_decoder::state {
    const std::string path; // path of the file
    const std::shared_ptr<const gzip_index> index; // the index of the file
    direct_reader file; // reads the file
    uint64_t file_pos = 0; // position in the file of the first byte that has not been passed to stream
    z_stream stream {}; // the state of zlib
    int window_bits = gzip_window_bits; // what stream decompresses: deflate_window_bits or gzip_window_bits
    bool started = false; // true <=> stream has been set to a checkpoint
    no_init_vector<uint8_t> bytes; // the uncompressed bytes [beg, end) and space for step_bytes more
    uint64_t beg = 0, end = 0;

    state(const std::string& path, std::shared_ptr<const gzip_index> index)
        : path(path), index(std::move(index)), file(path), bytes(history_bytes + step_bytes)
    {
        if (inflateInit2(&stream, window_bits) != Z_OK) throw std::bad_alloc();
    }

    ~state() { inflateEnd(&stream); }

    // reports a damaged file
    [[noreturn]] void fail() const { throw std::runtime_error("cannot decompress " + path + ": the file is damaged"); }

    // sets stream to the start of a deflate block or of a gzip member (see window_bits)
    void reset(int bits)
    {
        window_bits = bits;
        if (inflateReset2(&stream, bits) != Z_OK) fail();
    }

    // skips the next num compressed bytes
    void skip(uint64_t num)
    {
        const uint32_t num_passed = uint32_t(std::min<uint64_t>(num, stream.avail_in));
        stream.next_in += num_passed;
        stream.avail_in -= num_passed;
        file_pos += num - num_passed;
    }

    // passes the next bytes of the file to stream
    void read_file()
    {
        if (file_pos >= file.size()) fail();
        const uint64_t num = std::min(direct_reader::block, file.size() - file_pos);
        stream.next_in = file.read(file_pos, file_pos + num);
        stream.avail_in = uint32_t(num);
        file_pos += num;
    }

    // sets stream to a checkpoint
    void start_at(const gzip_index::checkpoint& c)
    {
        const int used_bits = int(c.bit % CHAR_BIT); // number of bits of the first byte that are before the checkpoint
        file_pos = c.bit / CHAR_BIT;
        stream.avail_in = 0;
        beg = end = c.pos;
        started = true;

        // no deflate block starts with the first byte of a member
        if (used_bits == 0 && file[file_pos] == gzip_first_byte) {
            reset(gzip_window_bits);
            return;
        }

        reset(deflate_window_bits);

        if (used_bits != 0) {
            inflatePrime(&stream, CHAR_BIT - used_bits, file[file_pos] >> used_bits);
            file_pos++;
        }

        const std::vector<uint8_t> window = index->window(c);
        if (!window.empty() && inflateSetDictionary(&stream, window.data(), uint32_t(window.size())) != Z_OK) fail();
    }

    // decompresses the next (at most step_bytes) bytes and keeps history_bytes bytes before them
    void step()
    {
        const uint64_t kept = std::min(history_bytes, end - beg);
        std::memmove(bytes.data(), bytes.data() + (end - beg - kept), kept);
        beg = end - kept;
        const uint64_t num = std::min(step_bytes, index->size() - end);
        stream.next_out = bytes.data() + kept;
        stream.avail_out = uint32_t(num);

        while (stream.avail_out > 0) {
            if (stream.avail_in == 0) read_file();
            const int result = inflate(&stream, Z_NO_FLUSH);

            if (result == Z_STREAM_END) {
                if (window_bits == deflate_window_bits) skip(gzip_footer_bytes);
                reset(gzip_window_bits);
            } else if (result != Z_OK && result != Z_BUF_ERROR) {
                fail();
            }
        }

        end += num;
    }
};

gzip_decoder::gzip_decoder(const std::string& path, std::shared_ptr<const gzip_index> index)
    : s(std::make_unique<state>(path, std::move(index)))
{ }

gzip_decoder::~gzip_decoder() = default;

uint64_t gzip_decoder::size() const { return s->index->size(); }

void gzip_decoder::read(uint64_t beg, uint64_t end, uint8_t* dst)
{
    if (end > size()) throw std::runtime_error("the file ends before the range does");
    if (beg == end) return;
    const gzip_index::checkpoint& c = s->index->last_checkpoint(beg);
    if (!s->started || beg < s->beg || c.pos > s->end) s->start_at(c);

    while (beg < end) {
        while (beg >= s->end) s->step();
        const uint64_t num = std::min(end, s->end) - beg;
        std::memcpy(dst, s->bytes.data() + (beg - s->beg), num);
        dst += num;
        beg += num;
    }
}
