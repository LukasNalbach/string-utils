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
 * @file file_cache.hpp
 * @brief objects that are computed once for each file
 */

#ifndef STRING_UTILS_MISC_FILE_CACHE_HPP
#define STRING_UTILS_MISC_FILE_CACHE_HPP

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>

/**
 * @brief stores an object for each file until the program ends; an object is computed again if the size or the time of the
 *        last change of its file has changed
 * @tparam value_t type of the objects
 */
template <typename value_t>
class file_cache {
private:
    // an object and the version of the file it was computed for
    struct entry_t {
        uint64_t file_bytes; // size of the file
        std::filesystem::file_time_type changed; // time of the last change of the file
        std::shared_ptr<const value_t> value;
    };

    std::mutex lock;
    std::map<std::filesystem::path, entry_t> entries;

public:
    /**
     * @brief returns the object of a file
     * @param path path of the file
     * @param compute compute() returns the object as a std::shared_ptr<const value_t>; it is called if the object is not
     *        stored (other threads that call get meanwhile wait)
     */
    template <typename compute_fnc_t>
    std::shared_ptr<const value_t> get(const std::string& path, compute_fnc_t compute)
    {
        const std::filesystem::path file = std::filesystem::canonical(path);
        const uint64_t file_bytes = std::filesystem::file_size(file);
        const auto changed = std::filesystem::last_write_time(file);

        std::lock_guard<std::mutex> guard(lock);
        const auto it = entries.find(file);

        if (it != entries.end() && it->second.file_bytes == file_bytes && it->second.changed == changed) {
            return it->second.value;
        }

        const std::shared_ptr<const value_t> value = compute();
        entries.insert_or_assign(file, entry_t { file_bytes, changed, value });
        return value;
    }

    // removes the object of a file
    void erase(const std::string& path)
    {
        std::lock_guard<std::mutex> guard(lock);
        entries.erase(std::filesystem::weakly_canonical(path));
    }
};

#endif // STRING_UTILS_MISC_FILE_CACHE_HPP
