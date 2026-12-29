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
 * @file agc.cpp
 * @brief decompresses the sequences of AGC archives with the library of agc
 */

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <common/agc_decompressor_lib.h>
#include <misc/agc.hpp>
#include <misc/memory.hpp>
#include <misc/utils.hpp>

namespace {

// the name of a stream that each archive has
constexpr std::string_view agc_type_stream = "file_type_info";

// the symbols by their codes in an archive
constexpr std::string_view agc_symbols = "ACGTNRYSWKMBDHVU";

// returns the table of the symbols by their codes, with the given symbols for the codes of A, C, G and T
constexpr std::array<uint8_t, 256> symbol_table(std::string_view bases)
{
    std::array<uint8_t, 256> table {};
    for (uint64_t c = 0; c < agc_symbols.size(); c++) table[c] = uint8_t(c < bases.size() ? bases[c] : agc_symbols[c]);
    return table;
}

constexpr std::array<uint8_t, 256> symbols = symbol_table("ACGT");
constexpr std::array<uint8_t, 256> complement_symbols = symbol_table("TGCA");

// returns whether a name matches a pattern, in which '*' stands for any string
bool matches(std::string_view name, std::string_view pattern)
{
    const uint64_t star = pattern.find('*');
    if (star == std::string_view::npos) return name == pattern;
    if (!name.starts_with(pattern.substr(0, star))) return false;
    pattern.remove_prefix(star + 1);

    for (uint64_t pos = star; pos <= name.size(); pos++) {
        if (matches(name.substr(pos), pattern)) return true;
    }

    return false;
}

// a segment of a sequence
struct segment_t {
    uint64_t start : 63; // position in the sequence of its first symbol
    uint64_t reversed : 1; // whether its reverse complement is stored
    uint32_t group; // the group of the segment
    uint32_t index; // its index in the group
};

// a sequence
struct sequence_t {
    std::string header; // the header line
    uint64_t pos; // position in the text of the header line
    uint64_t length; // number of symbols
    uint64_t first_segment; // index of its first segment

    // returns the number of bytes of its lines (without the header line)
    uint64_t line_bytes() const { return length + div_ceil(length, agc_archive::line_length); }
};

// the library of agc with access to the segments
class agc_library : public CAGCDecompressorLibrary {
public:
    agc_library() : CAGCDecompressorLibrary(false) { }

    // returns the sequences of a sample, each with its name and its segments
    sample_desc_t sequences(const std::string& sample)
    {
        sample_desc_t result;
        if (!collection_desc->get_sample_desc(sample, result)) throw std::runtime_error("the sample " + sample + " is missing");
        return result;
    }

    // returns the number of symbols that consecutive segments of a sequence share
    uint64_t overlap() const { return kmer_length; }

    // the sequences are not needed any more
    void clear_sequences() { collection_desc.reset(); }

    // decompresses a segment to codes
    void decompress(const segment_t& segment, contig_t& codes, ZSTD_DCtx* context)
    {
        decompress_segment(segment.group, segment.index, codes, context);
    }
};

} // namespace

bool is_agc_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const uint64_t file_bytes = in.good() ? uint64_t(in.tellg()) : 0;

    // the last eight bytes are the size of the list of the streams before them
    uint64_t list_bytes = 0;
    if (file_bytes <= sizeof(list_bytes)) return false;
    in.seekg(file_bytes - sizeof(list_bytes));
    in.read(reinterpret_cast<char*>(&list_bytes), sizeof(list_bytes));
    if (list_bytes == 0 || list_bytes > file_bytes - sizeof(list_bytes)) return false;
    no_init_vector<char> list(list_bytes);
    in.seekg(file_bytes - sizeof(list_bytes) - list_bytes);
    in.read(list.data(), std::streamsize(list.size()));
    return in.good() && std::string_view(list.data(), list.size()).rfind(agc_type_stream) != std::string_view::npos;
}

// ############################# agc_archive #############################

struct agc_archive::state {
    std::string path; // path of the file
    std::unique_ptr<agc_library> library;
    std::vector<sequence_t> sequences; // the sequences in the order of the text
    std::vector<segment_t> segments; // the segments of the sequences, one after another
    uint64_t length = 0; // number of bytes of the text

    // appends a sequence to the text
    void append(const std::string& name, const std::vector<segment_desc_t>& parts)
    {
        sequence_t seq { ">" + name + "\n", length, 0, segments.size() };

        for (uint64_t i = 0; i < parts.size(); i++) {
            if (i != 0) seq.length -= library->overlap();
            segments.push_back({ seq.length, parts[i].is_rev_comp, parts[i].group_id, parts[i].in_group_id });
            seq.length += parts[i].raw_length;
        }

        length += seq.header.size() + seq.line_bytes();
        sequences.push_back(std::move(seq));
    }

    // returns the index after the last segment of a sequence
    uint64_t segments_end(const sequence_t& seq) const
    {
        return &seq == &sequences.back() ? segments.size() : (&seq + 1)->first_segment;
    }

    // returns the position in sequence seq at which the segment after segment i starts (the length of seq, if i is the last)
    uint64_t segment_end(const sequence_t& seq, uint64_t i) const
    {
        return i + 1 < segments_end(seq) ? uint64_t(segments[i + 1].start) : seq.length;
    }

    // returns the index of the last segment of sequence seq that starts at or before position pos
    uint64_t segment_at(const sequence_t& seq, uint64_t pos) const
    {
        const auto after = std::upper_bound(segments.begin() + seq.first_segment, segments.begin() + segments_end(seq), pos,
            [](uint64_t pos, const segment_t& part) { return pos < part.start; });
        return uint64_t(after - segments.begin()) - 1;
    }
};

agc_archive::agc_archive(const std::string& path, const agc_samples& samples) : s(std::make_unique<state>())
{
    s->path = path;
    s->library = std::make_unique<agc_library>();
    if (!s->library->Open(path, true)) throw std::runtime_error("cannot read the AGC archive " + path);
    std::vector<std::string> names;
    s->library->ListSamples(names);

    for (const std::vector<std::string>* patterns : { &samples.included, &samples.excluded }) {
        for (const std::string& pattern : *patterns) {
            if (std::ranges::none_of(names, [&](const std::string& name) { return matches(name, pattern); })) {
                throw std::runtime_error("no sample of " + path + " matches " + pattern);
            }
        }
    }

    for (const std::string& name : names) {
        const auto matches_name = [&](const std::string& pattern) { return matches(name, pattern); };
        if (!samples.included.empty() && std::ranges::none_of(samples.included, matches_name)) continue;
        if (std::ranges::any_of(samples.excluded, matches_name)) continue;
        for (const auto& [sequence, parts] : s->library->sequences(name)) s->append(sequence, parts);
    }

    if (s->sequences.empty()) throw std::runtime_error("no sequence of " + path + " is chosen");
    s->segments.shrink_to_fit();
    s->library->clear_sequences();
}

agc_archive::~agc_archive() = default;
uint64_t agc_archive::size() const { return s->length; }

// ############################# agc_decoder #############################

struct agc_decoder::state {
    static constexpr uint64_t none = ~uint64_t { 0 };

    const std::shared_ptr<const agc_archive> owner;
    const agc_archive::state& archive;
    ZSTD_DCtx* context = ZSTD_createDCtx();
    uint64_t segment = none; // index of the segment decompressed last
    contig_t codes; // its codes
    no_init_vector<uint8_t> text; // its symbols

    explicit state(std::shared_ptr<const agc_archive> archive) : owner(std::move(archive)), archive(*owner->s) { }
    ~state() { ZSTD_freeDCtx(context); }

    // decompresses segment i of sequence seq into text
    void decompress(const sequence_t& seq, uint64_t i)
    {
        const segment_t& part = archive.segments[i];
        segment = none;
        archive.library->decompress(part, codes, context);

        if (part.start + codes.size() < archive.segment_end(seq, i)) {
            throw std::runtime_error("cannot decompress " + archive.path + ": the archive is damaged");
        }

        resize_no_init(text, codes.size());

        if (part.reversed) {
            for (uint64_t j = 0; j < codes.size(); j++) text[j] = complement_symbols[codes[codes.size() - 1 - j]];
        } else {
            for (uint64_t j = 0; j < codes.size(); j++) text[j] = symbols[codes[j]];
        }

        segment = i;
    }

    // writes the symbols [beg, end) of a sequence to dst
    void read_symbols(const sequence_t& seq, uint64_t beg, uint64_t end, uint8_t* dst)
    {
        uint64_t i = archive.segment_at(seq, beg);

        for (; beg < end; i++) {
            if (segment != i) decompress(seq, i);
            const uint64_t num = std::min(end, archive.segment_end(seq, i)) - beg;
            std::memcpy(dst, text.data() + (beg - archive.segments[i].start), num);
            dst += num;
            beg += num;
        }
    }

    // writes the bytes [beg, end) of the lines of a sequence (without its header line) to dst
    void read_lines(const sequence_t& seq, uint64_t beg, uint64_t end, uint8_t* dst)
    {
        constexpr uint64_t line_bytes = agc_archive::line_length + 1; // the bytes of a full line
        const uint64_t all_bytes = seq.line_bytes();

        while (beg < end) {
            // the bytes [beg, line_end) belong to one line, whose last byte is the line feed
            const uint64_t line = beg / line_bytes;
            const uint64_t line_end = std::min((line + 1) * line_bytes, all_bytes);
            const uint64_t symbols_end = std::min(end, line_end - 1);

            if (beg < symbols_end) {
                read_symbols(seq, beg - line, symbols_end - line, dst);
                dst += symbols_end - beg;
                beg = symbols_end;
            }

            if (beg < end) {
                *dst++ = '\n';
                beg++;
            }
        }
    }
};

agc_decoder::agc_decoder(std::shared_ptr<const agc_archive> archive) : s(std::make_unique<state>(std::move(archive))) { }
agc_decoder::~agc_decoder() = default;
uint64_t agc_decoder::size() const { return s->archive.length; }

void agc_decoder::read(uint64_t beg, uint64_t end, uint8_t* dst)
{
    if (end > size()) throw std::runtime_error("the file ends before the range does");
    const std::vector<sequence_t>& sequences = s->archive.sequences;
    auto seq = std::prev(std::ranges::upper_bound(sequences, beg, {}, &sequence_t::pos));

    for (; beg < end; seq++) {
        const uint64_t seq_end = std::next(seq) == sequences.end() ? size() : std::next(seq)->pos;
        const uint64_t lines_start = seq->pos + seq->header.size();

        if (beg < lines_start) {
            const uint64_t num = std::min(end, lines_start) - beg;
            std::memcpy(dst, seq->header.data() + (beg - seq->pos), num);
            dst += num;
            beg += num;
        }

        if (beg < end && beg < seq_end) {
            const uint64_t part_end = std::min(end, seq_end);
            s->read_lines(*seq, beg - lines_start, part_end - lines_start, dst);
            dst += part_end - beg;
            beg = part_end;
        }
    }
}
