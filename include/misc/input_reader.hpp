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
 * @file input_reader.hpp
 * @brief reads the input files of the programs, which are compressed files (detected from their content) or files that
 *        are read as they are
 */

#ifndef STRING_UTILS_MISC_INPUT_READER_HPP
#define STRING_UTILS_MISC_INPUT_READER_HPP

#include <array>
#include <cstdint>
#include <future>
#include <istream>
#include <memory>
#include <streambuf>
#include <string>
#include <misc/agc.hpp>
#include <misc/files.hpp>
#include <misc/input_decoder.hpp>
#include <misc/memory.hpp>

// the formats of the input files
enum class input_format : uint8_t {
    plain, // the file is read as it is
    gzip, // a gzip file, also with several members (e.g. a BGZF file); it is decompressed
    agc // an AGC archive; it is read as the FASTA text of its samples (see agc_archive)
};

// returns the format of an input file, which is detected from its content, unless set_plain_input has been called for it
// (throws std::runtime_error if the name of a file that is no AGC archive ends with ".agc")
inline input_format format_of_input(const std::string& path);

// from now on, an input file is read as it is, even if it is compressed (the file does not have to exist)
inline void set_plain_input(const std::string& path);

/**
 * @brief sets the samples of an AGC archive that are read (without a call: all samples)
 * @param path path of the archive
 * @param samples the samples
 */
inline void set_input_samples(const std::string& path, const agc_samples& samples);

// removes everything that is stored for an input file: the settings of the two functions above, its format, the index of a
// gzip file and an AGC archive (call it before the file is deleted: an AGC archive stays open, and Windows deletes no open
// file)
inline void forget_input(const std::string& path);

/**
 * @brief returns the base name of the files that store data computed from an input file
 * @param path path of the file
 * @return path; with a choice of the samples of an AGC archive (see set_input_samples), path + ".samples-<h>", where <h> is
 *         a hash of the choice
 */
inline std::string input_cache_base(const std::string& path);

/**
 * @brief opens a compressed input file
 * @param path path of the file
 * @param num_threads number of threads that prepare the decompression when the file is opened for the first time
 * @return a decoder of the file, or nullptr if the file is read as it is
 * @throws std::runtime_error if the file is damaged
 */
inline std::unique_ptr<input_decoder> open_input_decoder(const std::string& path,
    uint64_t num_threads = omp_get_max_threads());

/**
 * @brief prepares the reading of an input file and logs it: a gzip file is checked and indexed, an AGC archive is loaded
 *        into memory (without a call, this happens when the file is opened for the first time)
 * @param path path of the file
 * @param num_threads number of threads to use
 * @return the number of bytes of the file, of a compressed file after the decompression
 * @throws std::runtime_error if the file cannot be read or is damaged
 */
inline uint64_t prepare_input(const std::string& path, uint64_t num_threads);

// returns the number of bytes of an input file, of a compressed file after the decompression (throws std::runtime_error
// if the file cannot be read)
inline uint64_t input_file_size(const std::string& path);

/**
 * @brief reads an input file with the interface of direct_reader; the positions of a compressed file are those of the
 *        bytes after the decompression. Several threads need one reader each.
 */
class input_reader {
public:
    // number of bytes that operator[] reads at once
    static constexpr uint64_t block = direct_reader::block;

private:
    direct_reader file; // reads the file, if it is not compressed
    std::shared_ptr<input_decoder> decoder; // reads the file, if it is compressed
    no_init_vector<uint8_t> buffer; // the bytes read last from decoder
    const uint8_t* bytes = nullptr; // the bytes [beg, end) of the file
    uint64_t beg = 0, end = 0;

    // reads the bytes [from, to) and sets bytes, beg and end
    void read_range(uint64_t from, uint64_t to);

public:
    input_reader() = default;
    explicit input_reader(const std::string& path) { open_file(path); }

    /**
     * @brief returns two readers of a file that never read at the same time (the readers of a compressed file share the
     *        state of its decompression, so that both together decompress consecutive ranges only once)
     * @param path path of the file
     */
    static std::array<input_reader, 2> alternating_readers(const std::string& path);

    // opens a file; throws std::runtime_error if it cannot be read
    void open_file(const std::string& path);

    // returns the number of bytes of the file
    uint64_t size() const { return decoder != nullptr ? decoder->size() : file.size(); }

    /**
     * @brief returns the byte at a position; if it has not been read, the block bytes from the position on are read
     *        (intended for ascending positions)
     * @param pos [0..size()-1] the position
     */
    uint8_t operator[](uint64_t pos)
    {
        if (pos < beg || pos >= end) [[unlikely]] read_range(pos, std::min(size(), pos + block));
        return bytes[pos - beg];
    }

    /**
     * @brief reads the bytes [from, to)
     * @param from [0..size()-1] first position of the range
     * @param to [from+1..size()] position after the last position of the range
     * @return pointer to the first byte of the range, valid until the next call of read() or operator[]
     */
    const uint8_t* read(uint64_t from, uint64_t to)
    {
        if (from < beg || to > end) read_range(from, to);
        return bytes + (from - beg);
    }
};

/**
 * @brief reads ranges of a file through two input_readers: while a range is used, the range that is read next can be read
 *        with the other reader in a background thread (std::async, see prefetch)
 */
class prefetching_reader {
public:
    // maximum number of bytes of a window (see fasta_window)
    static constexpr uint64_t block = input_reader::block;

private:
    std::array<input_reader, 2> readers; // the reader of the current range and the one that reads ahead
    uint64_t current = 0; // the index of the reader of the current range
    std::future<void> ahead; // the read of the next range into readers[1 - current] (if valid)
    uint64_t ahead_beg = 0, ahead_end = 0; // the bytes [ahead_beg, ahead_end) read by ahead

    // waits for the read ahead and switches to its reader if its bytes contain [beg, end)
    void finish_ahead(uint64_t beg, uint64_t end)
    {
        if (!ahead.valid()) return;
        ahead.get();
        if (beg >= ahead_beg && end <= ahead_end) current = 1 - current;
    }

public:
    prefetching_reader() = default;
    explicit prefetching_reader(const std::string& path) : readers(input_reader::alternating_readers(path)) { }
    prefetching_reader(prefetching_reader&& other) noexcept { *this = std::move(other); }

    // the range that other reads ahead is discarded and read again when it is requested
    prefetching_reader& operator=(prefetching_reader&& other) noexcept
    {
        if (ahead.valid()) ahead.wait();
        if (other.ahead.valid()) other.ahead.wait();
        readers = std::move(other.readers);
        current = other.current;
        ahead = std::future<void>();
        other.ahead = std::future<void>();
        return *this;
    }

    ~prefetching_reader()
    {
        if (ahead.valid()) ahead.wait();
    }

    // returns the length of the file in bytes
    uint64_t size() const { return readers[current].size(); }

    /**
     * @brief reads the bytes [beg, end) of the file
     * @param beg [0..size()-1] first position of the range
     * @param end [beg+1..size()] position after the last position of the range
     * @return pointer to the first byte of the range, valid until the next call of read()
     */
    const uint8_t* read(uint64_t beg, uint64_t end)
    {
        finish_ahead(beg, end);
        return readers[current].read(beg, end);
    }

    /**
     * @brief starts reading the bytes [beg, end) of the file in a background thread; the next call of read() waits for them
     * @param beg [0..size()-1] first position of the range
     * @param end [beg+1..size()] position after the last position of the range
     */
    void prefetch(uint64_t beg, uint64_t end);
};

/**
 * @brief reads a file in consecutive windows (as fasta_window loads them: a window starts at the last byte of the
 *        window before it, with the byte before that): when a window is read, the window after it is read ahead (see
 *        prefetching_reader)
 */
class read_ahead_reader {
public:
    // maximum number of bytes of a window (see fasta_window)
    static constexpr uint64_t block = prefetching_reader::block;

private:
    prefetching_reader reader; // the reader of the windows

public:
    read_ahead_reader() = default;
    explicit read_ahead_reader(const std::string& path) : reader(path) { }

    // returns the length of the file in bytes
    uint64_t size() const { return reader.size(); }

    /**
     * @brief reads the bytes [beg, end) of the file and starts reading the window after them, the bytes
     *        [end - 2, end - 1 + block)
     * @param beg [0..size()-1] first position of the range
     * @param end [beg+1..size()] position after the last position of the range
     * @return pointer to the first byte of the range, valid until the next call of read()
     */
    const uint8_t* read(uint64_t beg, uint64_t end);
};

/**
 * @brief input stream that reads an input file (see input_reader)
 */
class input_stream : public std::istream {
private:
    // a stream buffer whose characters are the bytes read last
    class buffer_t : public std::streambuf {
        input_reader file;
        uint64_t pos = 0; // position in the file after the bytes in the buffer

    protected:
        int_type underflow() override;

    public:
        explicit buffer_t(const std::string& path) : file(path) { }

        // returns the number of characters read
        uint64_t read_pos() const { return pos - uint64_t(egptr() - gptr()); }
    };

    buffer_t buffer;

public:
    // opens a file; throws std::runtime_error if it cannot be read
    explicit input_stream(const std::string& path) : std::istream(nullptr), buffer(path) { rdbuf(&buffer); }

    // returns the number of characters read
    uint64_t read_pos() const { return buffer.read_pos(); }
};

/**
 * @brief reads an input file to a buffer; a compressed file is read in parallel
 * @param path path of the file
 * @param size number of bytes to read
 * @param dst buffer of at least size bytes
 * @param num_threads number of threads to use
 * @param prog the read bytes are counted in it
 * @return whether all size bytes were read
 */
inline bool read_input(const std::string& path, uint64_t size, char* dst, uint64_t num_threads, phase_progress* prog);

#include <misc/input_reader.tpp>

#endif // STRING_UTILS_MISC_INPUT_READER_HPP
