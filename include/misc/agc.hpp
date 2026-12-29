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
 * @file agc.hpp
 * @brief random access to the sequences of an AGC archive (Assembled Genomes Compressor) as the text of a FASTA file
 */

#ifndef STRING_UTILS_MISC_AGC_HPP
#define STRING_UTILS_MISC_AGC_HPP

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <misc/input_decoder.hpp>

/**
 * @brief returns whether a file is an AGC archive
 * @param path path of the file
 */
bool is_agc_file(const std::string& path);

/**
 * @brief a choice of samples (genomes) of an AGC archive; in a pattern, '*' stands for any string
 */
struct agc_samples {
    std::vector<std::string> included; // a sample is chosen if its name matches one of these patterns (empty: all samples)
    std::vector<std::string> excluded; // and none of these patterns

    // returns whether all samples are chosen
    bool all() const { return included.empty() && excluded.empty(); }
};

/**
 * @brief an AGC archive and the FASTA text of the chosen samples: the samples in the order in which agc lists them (sorted
 *        by their names), the sequences of a sample in the order of the archive, each with its header line and lines of
 *        line_length symbols (the output of agc getset -l line_length for the chosen samples in this order)
 */
class agc_archive {
public:
    // number of symbols of a line of the FASTA text
    static constexpr uint64_t line_length = 1000;

private:
    friend class agc_decoder;

    struct state; // the archive and the positions of its sequences in the text
    std::unique_ptr<state> s;

public:
    /**
     * @brief opens an archive; the compressed archive is loaded into memory
     * @param path path of the file
     * @param samples the samples
     * @throws std::runtime_error if the archive cannot be read, a pattern matches no sample or no sample is chosen
     */
    agc_archive(const std::string& path, const agc_samples& samples);
    ~agc_archive();

    agc_archive(const agc_archive&) = delete;
    agc_archive& operator=(const agc_archive&) = delete;

    // returns the number of bytes of the FASTA text
    uint64_t size() const;
};

/**
 * @brief reads ranges of the FASTA text of an AGC archive; the segments (parts of a sequence) that overlap a range are
 *        decompressed, and the last one is kept
 */
class agc_decoder : public input_decoder {
private:
    struct state; // the segment decompressed last
    std::unique_ptr<state> s;

public:
    explicit agc_decoder(std::shared_ptr<const agc_archive> archive);
    ~agc_decoder() override;

    uint64_t size() const override;
    void read(uint64_t beg, uint64_t end, uint8_t* dst) override;
};

#endif // STRING_UTILS_MISC_AGC_HPP
