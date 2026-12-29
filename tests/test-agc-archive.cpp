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
 * @file test-agc-archive.cpp
 * @brief writes AGC archives for the tests (compiled on its own, since the headers of agc use the namespace std)
 */

#include <algorithm>
#include <memory>
#include <common/collection_v3.h>
#include <common/segment.h>
#include "test-compressed-input.hpp"

void write_agc_archive(const std::string& path, const std::vector<agc_test_sample>& samples, uint64_t seed)
{
    std::mt19937_64 gen(seed);
    auto uniform = [&](uint64_t min, uint64_t max) { return std::uniform_int_distribution<uint64_t>(min, max)(gen); };
    constexpr uint32_t version = 1000 * AGC_FILE_MAJOR + AGC_FILE_MINOR; // the version of the format, as agc numbers it
    constexpr uint32_t num_raw_groups = 16; // the segments of the first groups are not encoded with a reference (see agc)
    constexpr uint32_t num_groups = 2 * num_raw_groups;
    // the ranges of the options -k, -l and -b of agc
    constexpr uint32_t min_overlap = 17, max_overlap = 32, min_min_match = 15, max_min_match = 32, max_pack_size = 100;
    const uint32_t overlap = uint32_t(uniform(min_overlap, max_overlap)); // number of symbols that consecutive segments share
    const uint32_t min_match_length = uint32_t(uniform(min_min_match, max_min_match));
    const uint32_t pack_size = uint32_t(uniform(1, max_pack_size)); // number of segments (and of samples) of a part of the archive
    const uint32_t segment_size = uint32_t(uniform(4 * max_min_match, agc_archive::line_length)); // the largest length of a segment

    const auto archive = std::make_shared<CArchive>(false);
    ASSERT_TRUE(archive->Open(path));
    CCollection_V3 collection;
    collection.set_archives(nullptr, archive, 1, pack_size, segment_size, overlap);
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> compression(ZSTD_createCCtx(), &ZSTD_freeCCtx);
    std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> decompression(ZSTD_createDCtx(), &ZSTD_freeDCtx);
    std::vector<std::unique_ptr<CSegment>> groups;

    for (uint32_t g = 0; g < num_groups; g++) {
        groups.push_back(std::make_unique<CSegment>(ss_base(version, g), nullptr, archive, pack_size, min_match_length, false, version));
    }

    for (const agc_test_sample& sample : samples) {
        for (const auto& [name, sequence] : sample.sequences) {
            collection.register_sample_contig(sample.name, name);

            for (uint64_t start = 0, i = 0; ; i++) {
                const uint64_t rest = sequence.size() - start;
                // the next segment starts overlap symbols before the end of this one and contains further symbols
                const uint64_t length = rest <= 2 * overlap ? rest
                    : std::min<uint64_t>(rest, uniform(overlap + 1, segment_size));
                contig_t codes(length);
                for (uint64_t j = 0; j < length; j++) codes[j] = uint8_t(agc_test_symbols.find(sequence[start + j]));
                const bool reversed = uniform(0, 1) == 1;

                if (reversed) {
                    std::reverse(codes.begin(), codes.end());
                    for (uint8_t& code : codes) if (code < 4) code = 3 - code;
                }

                // a segment that is shorter than a match is not encoded with a reference
                const uint32_t group = uint32_t(uniform(0, length <= 2 * max_min_match ? num_raw_groups - 1 : num_groups - 1));
                const uint32_t index = group < num_raw_groups ? groups[group]->add_raw(codes, compression.get(), decompression.get())
                    : groups[group]->add(codes, compression.get(), decompression.get());
                collection.add_segment_placed(sample.name, name, uint32_t(i), group, index, reversed, uint32_t(length));
                if (length == rest) break;
                start += length - overlap;
            }
        }
    }

    for (const auto& group : groups) group->finish(compression.get());

    for (uint32_t i = 0; i < samples.size(); i += pack_size) {
        collection.store_contig_batch(i, std::min<uint32_t>(uint32_t(samples.size()), i + pack_size));
    }

    collection.complete_serialization();

    auto add_stream = [&](const std::string& name, const std::string& data, uint64_t metadata) {
        archive->AddPart(archive->RegisterStream(name), std::vector<uint8_t>(data.begin(), data.end()), metadata); };
    std::string parameters;
    for (uint32_t value : { overlap, min_match_length, pack_size, segment_size }) parameters += little_endian_bytes(value, sizeof(value));
    add_stream("params", parameters, 0);

    // names and values, each with a null character at its end
    const std::vector<std::string> file_type = { "file_version_major", std::to_string(AGC_FILE_MAJOR), "file_version_minor",
        std::to_string(AGC_FILE_MINOR) };
    std::string file_type_info;
    for (const std::string& s : file_type) file_type_info += s + '\0';
    add_stream("file_type_info", file_type_info, file_type.size() / 2);
    ASSERT_TRUE(archive->Close());
}
