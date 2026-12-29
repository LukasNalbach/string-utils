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
 * @file gzip_index.cpp
 * @brief builds the index of a gzip file with librapidarchive (compiled as C++23, see CMakeLists.txt)
 */

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <filereader/Standard.hpp>
#include <rapidgzip/rapidgzip.hpp>
#include <misc/files.hpp>
#include <misc/gzip.hpp>
#include <misc/threads.hpp>

namespace {

// the second and the third byte of a gzip member (RFC 1952)
constexpr uint8_t gzip_second_byte = 0x8b, gzip_method_deflate = 8;
constexpr uint8_t gzip_reserved_flags = 0xe0; // the bits of the flags that are always 0

} // namespace

struct gzip_index::window_map {
    std::shared_ptr<const rapidgzip::WindowMap> map; // the windows by the bit positions of the checkpoints
};

bool is_gzip_file(const std::string& path)
{
    std::array<uint8_t, 4> start {};
    std::ifstream in(path, std::ios::binary);
    in.read(reinterpret_cast<char*>(start.data()), start.size());
    return in.gcount() == std::streamsize(start.size()) && start[0] == gzip_first_byte && start[1] == gzip_second_byte &&
        start[2] == gzip_method_deflate && (start[3] & gzip_reserved_flags) == 0;
}

gzip_index::gzip_index(const std::string& path, uint64_t num_threads)
{
    using reader_t = rapidgzip::ParallelGzipReader<>;

    try {
        const full_affinity affinity; // for the threads of reader
        reader_t reader(std::make_unique<rapidgzip::StandardFileReader>(path), num_threads, direct_reader::block);
        reader.setCRC32Enabled(true);
        length = reader.read(reader_t::WriteFunctor(), std::numeric_limits<size_t>::max());
        const rapidgzip::GzipIndex index = reader.gzipIndex();

        for (const auto& c : index.checkpoints) {
            if (c.uncompressedOffsetInBytes < length) {
                checkpoints.push_back({ c.uncompressedOffsetInBytes, c.compressedOffsetInBits });
            }
        }

        windows = std::make_shared<const window_map>(index.windows);
    } catch (const std::exception& e) {
        throw std::runtime_error("cannot decompress " + path + ": " + e.what());
    }
}

const gzip_index::checkpoint& gzip_index::last_checkpoint(uint64_t pos) const
{
    return *std::prev(std::ranges::upper_bound(checkpoints, pos, {}, &checkpoint::pos));
}

std::vector<uint8_t> gzip_index::window(const checkpoint& c) const
{
    const auto window = windows->map->get(c.bit);
    if (window == nullptr || window->empty()) return { };
    const auto bytes = window->decompress();
    return std::vector<uint8_t>(bytes->begin(), bytes->end());
}
