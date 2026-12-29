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
 * @file test-compressed-input.hpp
 * @brief random input files in the formats of input_format, and the check of their readers
 */

#ifndef STRING_UTILS_TESTS_TEST_COMPRESSED_INPUT_HPP
#define STRING_UTILS_TESTS_TEST_COMPRESSED_INPUT_HPP

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <zlib.h>

#include <coding/byte_codes.hpp>
#include <misc/input_reader.hpp>
#include <misc/temp_files.hpp>
#include "test-fasta.hpp"
#include "test-inputs.hpp"

// ############################# gzip #############################

// how a gzip file is divided into members
enum class gzip_layout : uint8_t {
    members, // members of any length
    bgzf // members of at most max_bgzf_text bytes with their length in an extra field, the last one without text
};

// the largest number of bytes of the text of a member of a BGZF file (the one of bgzip)
inline constexpr uint64_t max_bgzf_text = 0xff00;

// returns the num_bytes low bytes of a value, starting with the lowest one
inline std::string little_endian_bytes(uint64_t value, uint64_t num_bytes)
{
    std::string bytes;
    for (uint64_t i = 0; i < num_bytes; i++) bytes += char(uint8_t(value >> (8 * i)));
    return bytes;
}

/**
 * @brief returns a member of a gzip file
 * @param text the text of the member
 * @param layout the layout of the file
 * @param level the compression level [0..9]
 */
inline std::string gzip_member(std::string_view text, gzip_layout layout, int level)
{
    z_stream stream {};
    if (deflateInit2(&stream, level, Z_DEFLATED, -MAX_WBITS, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY) != Z_OK) throw std::bad_alloc();
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(text.data()));
    stream.avail_in = uint32_t(text.size());
    std::string data;

    do {
        data.resize(stream.total_out + deflateBound(&stream, stream.avail_in));
        stream.next_out = reinterpret_cast<Bytef*>(data.data() + stream.total_out);
        stream.avail_out = uint32_t(data.size() - stream.total_out);
    } while (deflate(&stream, Z_FINISH) != Z_STREAM_END);

    data.resize(stream.total_out);
    deflateEnd(&stream);

    const uint32_t checksum = crc32(0, reinterpret_cast<const Bytef*>(text.data()), uint32_t(text.size()));
    const std::string footer = little_endian_bytes(checksum, sizeof(uint32_t)) + little_endian_bytes(text.size(), sizeof(uint32_t));

    // the header (RFC 1952), for BGZF with the extra field "BC" (SAM specification, section 4.1)
    constexpr char deflate_method = 8, extra_field_flag = 4;
    const bool extra_field = layout == gzip_layout::bgzf;
    std::string header { char(gzip_first_byte), '\x8b', deflate_method, extra_field ? extra_field_flag : '\0' };
    header += std::string(sizeof(uint32_t) + 2, '\0'); // time of the last change, extra flags and operating system

    if (extra_field) {
        const std::string field = "BC" + little_endian_bytes(sizeof(uint16_t), sizeof(uint16_t));
        const uint64_t field_bytes = field.size() + sizeof(uint16_t);
        header += little_endian_bytes(field_bytes, sizeof(uint16_t)) + field;
        header += little_endian_bytes(header.size() + sizeof(uint16_t) + data.size() + footer.size() - 1, sizeof(uint16_t));
    }

    return header + data + footer;
}

/**
 * @brief returns a gzip file with a text, in a random layout with a random compression level; the text is cut at random
 *        positions into the texts of the members
 * @param text the text
 * @param gen random number generator
 */
template <typename gen_t>
inline std::string random_gzip_file(std::string_view text, gen_t& gen)
{
    const gzip_layout layout = std::bernoulli_distribution()(gen) ? gzip_layout::bgzf : gzip_layout::members;
    const int level = std::uniform_int_distribution<int>(Z_NO_COMPRESSION, Z_BEST_COMPRESSION)(gen);
    const uint64_t max_member_text = layout == gzip_layout::bgzf ? max_bgzf_text : text.size();
    std::string file;
    uint64_t pos = 0;

    while (pos < text.size()) {
        const uint64_t length = std::uniform_int_distribution<uint64_t>(0, std::min(max_member_text, text.size() - pos))(gen);
        file += gzip_member(text.substr(pos, length), layout, level);
        pos += length;
    }

    if (file.empty() || layout == gzip_layout::bgzf) file += gzip_member("", layout, level);
    return file;
}

// ############################# AGC #############################

// the sequences of a sample of an AGC archive, each with its name, over the symbols of agc_test_symbols
struct agc_test_sample {
    std::string name;
    std::vector<std::pair<std::string, std::string>> sequences;
};

// the symbols by their codes in an AGC archive
inline constexpr std::string_view agc_test_symbols = "ACGTNRYSWKMBDHVU";

/**
 * @brief writes an AGC archive with the classes of agc: each sequence is cut at random positions into segments, and each
 *        segment (or its reverse complement) is added to a random group
 * @param path path of the archive
 * @param samples the samples
 * @param seed seed of the random number generator
 */
void write_agc_archive(const std::string& path, const std::vector<agc_test_sample>& samples, uint64_t seed);

/**
 * @brief returns random samples for write_agc_archive: the sequences are pieces of a repetitive sequence
 * @param max_size the largest total length of the sequences
 * @param gen random number generator
 */
template <typename gen_t>
inline std::vector<agc_test_sample> random_agc_samples(uint64_t max_size, gen_t& gen)
{
    constexpr uint64_t max_samples = 8, max_sequences = 6;
    auto uniform = [&](uint64_t min, uint64_t max) { return std::uniform_int_distribution<uint64_t>(min, max)(gen); };
    std::vector<agc_test_sample> samples(uniform(1, max_samples));
    uint64_t num_sequences = 0;

    for (agc_test_sample& sample : samples) {
        sample.sequences.resize(uniform(1, max_sequences));
        num_sequences += sample.sequences.size();
    }

    const uint64_t n = std::max(num_sequences, random_log_uniform_size(1, max_size, gen));
    const std::vector<uint8_t> codes = generate_repetitive_input<std::vector<uint8_t>>(random_repetitive_params(n, gen), 0,
        uint8_t(uniform(0, agc_test_symbols.size() - 1)));
    uint64_t rest = codes.size(), index = 0;

    for (uint64_t s = 0; s < samples.size(); s++) samples[s].name = "s" + std::to_string(s);
    std::shuffle(samples.begin(), samples.end(), gen);

    for (agc_test_sample& sample : samples) {
        for (auto& [name, sequence] : sample.sequences) {
            num_sequences--;
            const uint64_t length = num_sequences == 0 ? rest : uniform(1, rest - num_sequences);
            name = "c" + std::to_string(index++) + (uniform(0, 1) == 1 ? " a description" : "");
            for (uint64_t i = codes.size() - rest; i < codes.size() - rest + length; i++) sequence += agc_test_symbols[codes[i]];
            rest -= length;
        }
    }

    return samples;
}

// returns the FASTA text of samples (see agc_archive)
inline std::string agc_fasta_text(std::vector<agc_test_sample> samples)
{
    std::sort(samples.begin(), samples.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    std::string text;

    for (const agc_test_sample& sample : samples) {
        for (const auto& [name, sequence] : sample.sequences) {
            text += ">" + name + "\n";
            for (uint64_t i = 0; i < sequence.size(); i += agc_archive::line_length)
                text += sequence.substr(i, agc_archive::line_length) + "\n";
        }
    }

    return text;
}

// ############################# random input files #############################

/**
 * @brief writes a file with a text in a random format: plain or gzip
 * @param path path of the file
 * @param text the text
 * @param gen random number generator
 */
template <typename gen_t>
inline void write_random_format(const std::string& path, std::string_view text, gen_t& gen)
{
    std::ofstream out(path, std::ios::binary);
    if (std::bernoulli_distribution()(gen)) out << text;
    else out << random_gzip_file(text, gen);
}

/**
 * @brief writes a random FASTA file in a random format: the file of random_fasta_file, plain or as a gzip file, or (with
 *        probability 1/2) the FASTA text of random samples of an AGC archive, plain, as a gzip file or as an archive; the
 *        archive can contain further samples, which are not chosen (see set_input_samples)
 * @param path path of the file
 * @param max_size the largest length of the sequences
 * @param max_sigma the largest number of distinct bytes of the file of random_fasta_file
 * @param gen random number generator
 * @return the FASTA text
 */
template <typename gen_t>
inline std::string write_random_fasta_file(const std::string& path, uint64_t max_size, uint64_t max_sigma, gen_t& gen)
{
    auto coin = [&] { return std::bernoulli_distribution()(gen); };

    if (coin()) {
        const std::string text = random_fasta_file(max_size, max_sigma, gen);
        write_random_format(path, text, gen);
        return text;
    }

    const std::vector<agc_test_sample> samples = random_agc_samples(max_size, gen);

    if (coin()) {
        const std::string text = agc_fasta_text(samples);
        write_random_format(path, text, gen);
        return text;
    }

    write_agc_archive(path, samples, gen());
    if (coin()) return agc_fasta_text(samples);

    // the samples whose names start like the name of a random sample, without another random sample
    auto random_name = [&] { return samples[std::uniform_int_distribution<uint64_t>(0, samples.size() - 1)(gen)].name; };
    const std::string name = random_name(), excluded = random_name();
    const std::string prefix = name.substr(0, std::uniform_int_distribution<uint64_t>(0, name.size())(gen));
    std::vector<agc_test_sample> chosen;
    std::ranges::copy_if(samples, std::back_inserter(chosen), [&](const agc_test_sample& sample) {
        return sample.name.starts_with(prefix) && sample.name != excluded; });
    if (chosen.empty()) return agc_fasta_text(samples);
    set_input_samples(path, { .included = { prefix + "*" }, .excluded = { excluded } });
    return agc_fasta_text(chosen);
}

// ############################# check of the readers #############################

/**
 * @brief checks that an input file is read as a text: its size, random ranges (read by one reader and by alternating
 *        readers), single bytes, a stream over the whole file, and the whole file into a buffer
 * @param path path of the file
 * @param text the text
 * @param gen random number generator
 */
template <typename gen_t>
inline void verify_input_file(const std::string& path, const std::string& text, gen_t& gen)
{
    constexpr uint64_t num_reads = 16;
    const uint64_t n = text.size();
    ASSERT_EQ(input_file_size(path), n);

    // the whole file as a stream
    input_stream stream(path);
    ASSERT_TRUE(std::equal(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>(), text.begin(), text.end()));
    ASSERT_EQ(stream.read_pos(), n);

    // the whole file into a buffer
    std::string read(n, '\0');
    ASSERT_TRUE(read_input(path, n, read.data(), std::uniform_int_distribution<uint64_t>(1, omp_get_max_threads())(gen), nullptr));
    ASSERT_TRUE(read == text);
    if (n == 0) return;

    input_reader reader(path);
    std::array<input_reader, 2> readers = input_reader::alternating_readers(path);
    uint64_t end = 0; // the end of the range read last

    for (uint64_t i = 0; i < num_reads; i++) {
        // a range that starts at or before the end of the last one, or a random range
        const uint64_t back = random_log_uniform_size(1, end + 1, gen) - 1;
        const bool consecutive = end < n && std::bernoulli_distribution()(gen);
        const uint64_t beg = consecutive ? end - back : std::uniform_int_distribution<uint64_t>(0, n - 1)(gen);
        end = beg + random_log_uniform_size(1, n - beg, gen);
        ASSERT_EQ(std::memcmp(reader.read(beg, end), text.data() + beg, end - beg), 0);
        ASSERT_EQ(std::memcmp(readers[i % 2].read(beg, end), text.data() + beg, end - beg), 0);
        const uint64_t pos = std::uniform_int_distribution<uint64_t>(0, n - 1)(gen);
        ASSERT_EQ(char(reader[pos]), text[pos]);
    }
}

/**
 * @brief checks a random input file (see verify_input_file): a random byte text in a random format, or a random FASTA file
 *        (see write_random_fasta_file); then a random byte of a gzip file is changed or the file is truncated, and the file
 *        must be rejected or read as a prefix of the text
 * @param max_size the largest length of the text or of the sequences
 * @param gen random number generator
 */
template <typename gen_t>
inline void verify_random_input_file(uint64_t max_size, gen_t& gen)
{
    auto uniform = [&](uint64_t min, uint64_t max) { return std::uniform_int_distribution<uint64_t>(min, max)(gen); };
    temporary_files files;
    files.paths.push_back(temporary_file_path("input"));
    const std::string& path = files.paths[0];
    std::string text;

    if (uniform(0, 1) == 0) {
        const uint64_t n = random_log_uniform_size(1, max_size + 1, gen) - 1;
        if (n > 0) text = random_repetitive_input<std::string>(n, n, std::numeric_limits<char>::min(), std::numeric_limits<char>::max(), gen());
        write_random_format(path, text, gen);
    } else {
        text = write_random_fasta_file(path, max_size, num_byte_values - 1, gen);
    }

    verify_input_file(path, text, gen);

    if (format_of_input(path) == input_format::gzip) {
        std::ifstream in(path, std::ios::binary);
        std::string bytes(std::istreambuf_iterator<char>(in), {});
        if (uniform(0, 1) == 0) bytes.resize(uniform(0, bytes.size() - 1));
        else bytes[uniform(0, bytes.size() - 1)] ^= char(uniform(1, num_byte_values - 1));
        std::ofstream(path, std::ios::binary) << bytes;
        forget_input(path);

        if (format_of_input(path) == input_format::gzip) {
            try {
                std::string read(input_file_size(path), '\0');
                ASSERT_TRUE(read_input(path, read.size(), read.data(), omp_get_max_threads(), nullptr));
                ASSERT_TRUE(text.starts_with(read));
            } catch (const std::runtime_error&) { }
        }
    }

    forget_input(path);
}

#endif // STRING_UTILS_TESTS_TEST_COMPRESSED_INPUT_HPP
