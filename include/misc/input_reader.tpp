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
 * @file input_reader.tpp
 * @brief the methods of the readers of input files
 */

#ifndef STRING_UTILS_MISC_INPUT_READER_TPP
#define STRING_UTILS_MISC_INPUT_READER_TPP

#include <mutex>
#include <sstream>
#include <unordered_map>
#include <misc/agc.hpp>
#include <misc/file_cache.hpp>
#include <misc/gzip.hpp>
#include <misc/hashing.hpp>
#include <misc/input_reader.hpp>
#include <misc/threads.hpp>

// ############################# formats of the input files #############################

// how an input file is read (see set_plain_input and set_input_samples)
struct input_settings {
    bool plain = false;
    agc_samples samples;
};

// the settings of the input files (by path) and their lock
inline std::mutex input_settings_lock;
inline std::unordered_map<std::string, input_settings> settings_of_inputs;

// the formats of the input files, the indexes of the gzip files and the AGC archives
inline file_cache<input_format> input_formats;
inline file_cache<gzip_index> gzip_indexes;
inline file_cache<agc_archive> agc_archives;

inline void set_plain_input(const std::string& path)
{
    std::lock_guard<std::mutex> guard(input_settings_lock);
    settings_of_inputs[path].plain = true;
}

inline void set_input_samples(const std::string& path, const agc_samples& samples)
{
    {
        std::lock_guard<std::mutex> guard(input_settings_lock);
        settings_of_inputs[path].samples = samples;
    }

    agc_archives.erase(path);
}

inline void forget_input(const std::string& path)
{
    {
        std::lock_guard<std::mutex> guard(input_settings_lock);
        settings_of_inputs.erase(path);
    }

    input_formats.erase(path);
    gzip_indexes.erase(path);
    agc_archives.erase(path);
}

// returns the settings of an input file
inline input_settings settings_of_input(const std::string& path)
{
    std::lock_guard<std::mutex> guard(input_settings_lock);
    const auto it = settings_of_inputs.find(path);
    return it == settings_of_inputs.end() ? input_settings() : it->second;
}

inline std::string input_cache_base(const std::string& path)
{
    const agc_samples samples = settings_of_input(path).samples;
    if (samples.all()) return path;
    uint64_t hash = 0;

    // each pattern is hashed with the null character at its end, and each of the two lists with another one
    for (const std::vector<std::string>* patterns : { &samples.included, &samples.excluded }) {
        for (const std::string& pattern : *patterns) {
            for (uint64_t i = 0; i <= pattern.size(); i++) hash = hash_64(hash ^ uint8_t(pattern.c_str()[i]));
        }

        hash = hash_64(hash);
    }

    std::ostringstream name;
    name << path << ".samples-" << std::hex << hash;
    return name.str();
}

inline input_format format_of_input(const std::string& path)
{
    // a pipe is read as it is
    std::error_code ec;
    if (settings_of_input(path).plain || !std::filesystem::is_regular_file(path, ec)) return input_format::plain;

    return *input_formats.get(path, [&] {
        const input_format format = is_gzip_file(path) ? input_format::gzip : is_agc_file(path) ? input_format::agc : input_format::plain;
        if (format != input_format::agc && path.ends_with(".agc")) throw std::runtime_error(path + " is no complete AGC archive");
        return std::make_shared<const input_format>(format);
    });
}

inline std::unique_ptr<input_decoder> open_input_decoder(const std::string& path, uint64_t num_threads)
{
    const agc_samples samples = settings_of_input(path).samples;

    switch (format_of_input(path)) {
        case input_format::gzip: return std::make_unique<gzip_decoder>(path, gzip_indexes.get(path, [&] {
            return std::make_shared<const gzip_index>(path, num_threads); }));
        case input_format::agc: return std::make_unique<agc_decoder>(agc_archives.get(path, [&] {
            return std::make_shared<const agc_archive>(path, samples); }));
        default: return nullptr;
    }
}

inline uint64_t prepare_input(const std::string& path, uint64_t num_threads)
{
    const input_format format = format_of_input(path);
    if (format == input_format::plain) return input_file_size(path);
    std::chrono::steady_clock::time_point time;
    log_phase_start(true, time, (format == input_format::gzip ? "checking and indexing the gzip file " : "loading the AGC archive ") + path);
    const uint64_t size = open_input_decoder(path, num_threads)->size();
    log_phase_detail(true, " (" + format_size(size) + " uncompressed)");
    log_phase_end(true, time);
    return size;
}

inline uint64_t input_file_size(const std::string& path)
{
    const std::unique_ptr<input_decoder> decoder = open_input_decoder(path);
    if (decoder != nullptr) return decoder->size();
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(path, ec);
    if (ec) throw std::runtime_error("cannot read " + path);
    return size;
}

// ############################# input_reader #############################

inline void input_reader::open_file(const std::string& path)
{
    decoder = open_input_decoder(path);
    if (decoder == nullptr) file.open_file(path);
    beg = end = 0;
}

inline std::array<input_reader, 2> input_reader::alternating_readers(const std::string& path)
{
    std::array<input_reader, 2> readers { input_reader(path), input_reader() };
    readers[1].decoder = readers[0].decoder;
    if (readers[1].decoder == nullptr) readers[1].file.open_file(path);
    return readers;
}

inline void input_reader::read_range(uint64_t from, uint64_t to)
{
    if (decoder != nullptr) {
        if (buffer.size() < to - from) resize_no_init(buffer, to - from);
        decoder->read(from, to, buffer.data());
        bytes = buffer.data();
    } else {
        bytes = file.read(from, to);
    }

    beg = from;
    end = to;
}

// ############################# prefetching_reader, read_ahead_reader #############################

inline void prefetching_reader::prefetch(uint64_t beg, uint64_t end)
{
    if (ahead.valid()) ahead.get();
    ahead_beg = beg;
    ahead_end = end;
    input_reader& next = readers[1 - current];
    ahead = std::async(std::launch::async, [&next, beg, end] { next.read(beg, end); });
}

inline const uint8_t* read_ahead_reader::read(uint64_t beg, uint64_t end)
{
    const uint8_t* bytes = reader.read(beg, end);
    const uint64_t n = size();
    if (end < n) reader.prefetch(end - std::min<uint64_t>(end, 2), std::min(n, end - 1 + block));
    return bytes;
}

// ############################# input_stream #############################

inline input_stream::buffer_t::int_type input_stream::buffer_t::underflow()
{
    if (pos == file.size()) return traits_type::eof();
    const uint64_t num = std::min(input_reader::block, file.size() - pos);
    char* chars = const_cast<char*>(reinterpret_cast<const char*>(file.read(pos, pos + num)));
    setg(chars, chars, chars + num);
    pos += num;
    return traits_type::to_int_type(*chars);
}

// ############################# read_input #############################

inline bool read_input(const std::string& path, uint64_t size, char* dst, uint64_t num_threads, phase_progress* prog)
{
    if (format_of_input(path) == input_format::plain) {
        return read_file_in_blocks(path, size, dst, ignore_block, file_block_bytes, prog);
    }

    if (input_file_size(path) < size) return false;
    place_pages_on_threads(dst, size);

    // each thread reads a contiguous part of the bytes
    run_on_threads(num_threads, [&](uint64_t thread, uint64_t threads) {
        const std::unique_ptr<input_decoder> decoder = open_input_decoder(path);
        const uint64_t end = (thread + 1) * size / threads;

        for (uint64_t pos = thread * size / threads; pos < end;) {
            const uint64_t num = std::min(input_reader::block, end - pos);
            decoder->read(pos, pos + num, reinterpret_cast<uint8_t*>(dst) + pos);
            if (prog != nullptr) prog->advance(num);
            pos += num;
        }
    });

    return true;
}

#endif // STRING_UTILS_MISC_INPUT_READER_TPP
