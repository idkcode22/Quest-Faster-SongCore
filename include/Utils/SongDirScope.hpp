#pragma once

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SongCore::Utils {
    /// @brief a value that changes when files are added to, removed from or replaced in a folder (the folder's modified time).
    /// This is what we use to decide whether a song folder is unchanged since the last time it was loaded.
    /// Editing a file in place does not change it.
    inline std::optional<int> DirectoryStamp(std::filesystem::path const& dir) {
        struct stat st;
        if (::stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return std::nullopt;
        uint64_t sec = static_cast<uint64_t>(static_cast<int64_t>(st.st_mtim.tv_sec));
        uint64_t nsec = static_cast<uint64_t>(st.st_mtim.tv_nsec);
        uint64_t mixed = (sec * 1000003ULL) ^ (nsec * 2654435761ULL) ^ (sec >> 17);
        return static_cast<int>(mixed ^ (mixed >> 32));
    }

    inline std::string Utf16ToUtf8(std::u16string_view in) {
        std::string out;
        out.reserve(in.size() + in.size() / 4);
        for (size_t i = 0; i < in.size(); i++) {
            uint32_t c = in[i];
            if (c >= 0xD800 && c <= 0xDBFF && i + 1 < in.size() && in[i + 1] >= 0xDC00 && in[i + 1] <= 0xDFFF) {
                c = 0x10000 + ((c - 0xD800) << 10) + (in[i + 1] - 0xDC00);
                i++;
            } else if (c >= 0xD800 && c <= 0xDFFF) {
                c = '?';
            }
            if (c < 0x80) {
                out.push_back(static_cast<char>(c));
            } else if (c < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (c >> 6)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            } else if (c < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (c >> 12)));
                out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (c >> 18)));
                out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
        }
        return out;
    }

    inline std::u16string Utf8ToUtf16(std::string_view in) {
        std::u16string out;
        out.reserve(in.size());
        size_t i = 0;
        while (i < in.size()) {
            unsigned char b = static_cast<unsigned char>(in[i]);
            uint32_t c;
            size_t extra;
            if (b < 0x80) { c = b; extra = 0; }
            else if ((b >> 5) == 0x6) { c = b & 0x1F; extra = 1; }
            else if ((b >> 4) == 0xE) { c = b & 0x0F; extra = 2; }
            else if ((b >> 3) == 0x1E) { c = b & 0x07; extra = 3; }
            else { out.push_back(u'?'); i++; continue; }
            if (i + extra >= in.size()) { out.push_back(u'?'); break; } // truncated sequence
            for (size_t k = 1; k <= extra; k++) c = (c << 6) | (static_cast<unsigned char>(in[i + k]) & 0x3F);
            i += extra + 1;
            if (c >= 0x10000) {
                c -= 0x10000;
                out.push_back(static_cast<char16_t>(0xD800 + (c >> 10)));
                out.push_back(static_cast<char16_t>(0xDC00 + (c & 0x3FF)));
            } else {
                out.push_back(static_cast<char16_t>(c));
            }
        }
        return out;
    }

    /// @brief folder listings gathered by the folder scan (or restored from the snapshot file), so loading a song
    /// doesn't have to read its folder, or its info.dat, from storage again
    class SongDirListings {
        public:
            struct Entry {
                std::string name;
                bool isDir;
            };

            struct Listing {
                /// @brief DirectoryStamp of the folder from before it was listed
                std::optional<int> stamp;
                std::vector<Entry> entries;
                /// @brief the utf8 text of the folder's info.dat, if known
                std::optional<std::string> infoText;
                /// @brief true if this came from the snapshot file rather than being read from the folder just now
                bool fromSnapshot = false;
            };

            static void Store(std::string dir, Listing listing) {
                std::lock_guard<std::mutex> lock(Mutex());
                Map()[std::move(dir)] = std::move(listing);
            }

            /// @brief removes and returns the listing for the folder, if the scan stored one
            static bool Take(std::string const& dir, Listing& out) {
                std::lock_guard<std::mutex> lock(Mutex());
                auto itr = Map().find(dir);
                if (itr == Map().end()) return false;
                out = std::move(itr->second);
                Map().erase(itr);
                return true;
            }

            static void Clear() {
                std::lock_guard<std::mutex> lock(Mutex());
                Map().clear();
            }

        private:
            static std::mutex& Mutex() { static std::mutex m; return m; }
            static std::unordered_map<std::string, Listing>& Map() { static std::unordered_map<std::string, Listing> m; return m; }
    };

    /// @brief While alive on a thread, this holds one directory listing of the song folder that thread is loading.
    /// Loading a song asks "does this file exist?" dozens of times and re-reads the folder's file sizes / times
    /// more than once. On /sdcard each of those is a slow system call, so instead we list the folder once, answer
    /// existence checks from that listing, and keep the info.dat text in memory.
    /// If no scope is active (or the path isn't directly inside the scoped folder) everything falls back to the filesystem.
    class SongDirScope {
        public:
            explicit SongDirScope(std::filesystem::path const& dir) : _dir(dir), _previous(_current) {
                SongDirListings::Listing listing;
                if (SongDirListings::Take(dir.string(), listing)) {
                    _entries = std::move(listing.entries);
                    _stamp = listing.stamp;
                    _fromSnapshot = listing.fromSnapshot;
                    if (listing.infoText) _infoText = Utf8ToUtf16(*listing.infoText);
                    _valid = true;
                } else {
                    _stamp = DirectoryStamp(dir);
                    std::error_code ec;
                    auto itr = std::filesystem::directory_iterator(dir, ec);
                    if (!ec) {
                        for (; !ec && itr != std::filesystem::directory_iterator(); itr.increment(ec)) {
                            std::error_code typeError;
                            _entries.push_back({itr->path().filename().string(), itr->is_directory(typeError)});
                        }
                        _valid = !ec;
                    }
                }

                for (auto const& entry : _entries) {
                    _names.insert(Lower(entry.name));
                    if (!entry.isDir) _files.emplace_back(dir / entry.name);
                }
                _current = this;
            }

            ~SongDirScope() { _current = _previous; }

            SongDirScope(SongDirScope const&) = delete;
            SongDirScope& operator=(SongDirScope const&) = delete;

            /// @brief the scope active on this thread, or nullptr
            static SongDirScope* Current() { return _current; }

            /// @brief true if the listing is usable and covers the given directory
            bool Covers(std::filesystem::path const& dir) const { return _valid && dir == _dir; }

            /// @brief answers from the listing if the path is directly inside the scoped folder
            /// @return nullopt if this scope can't answer
            std::optional<bool> Exists(std::filesystem::path const& path) const {
                if (!_valid || path.parent_path() != _dir) return std::nullopt;
                return _names.contains(Lower(path.filename().string()));
            }

            /// @brief non-directory entries of the scoped folder
            std::vector<std::filesystem::path> const& Files() const { return _files; }

            /// @brief the folder's modified-time stamp from before it was listed
            std::optional<int> Stamp() const { return _stamp; }

            /// @brief whether this listing (and info.dat text) came from the snapshot file
            bool FromSnapshot() const { return _fromSnapshot; }

            /// @brief the text of this folder's info.dat if it was already read (or restored from the snapshot)
            std::u16string const* CachedInfoText(std::filesystem::path const& path) const {
                return (_infoText && IsInfoPath(path)) ? &*_infoText : nullptr;
            }

            /// @brief remembers the text of this folder's info.dat (other files are ignored) so it's only read from storage once
            void CacheInfoText(std::filesystem::path const& path, std::u16string const& text) {
                if (!_valid || !IsInfoPath(path)) return;
                _infoText = text;
            }

            /// @brief everything needed to restore this folder later without touching it, if we have it all
            std::optional<SongDirListings::Listing> ToListing() const {
                if (!_valid || !_stamp || !_infoText) return std::nullopt;
                SongDirListings::Listing listing;
                listing.stamp = _stamp;
                listing.entries = _entries;
                listing.infoText = Utf16ToUtf8(*_infoText);
                return listing;
            }

        private:
            bool IsInfoPath(std::filesystem::path const& path) const {
                return path.parent_path() == _dir && Lower(path.filename().string()) == "info.dat";
            }

            static std::string Lower(std::string s) {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
                return s;
            }

            std::filesystem::path _dir;
            std::vector<SongDirListings::Entry> _entries;
            std::unordered_set<std::string> _names;
            std::vector<std::filesystem::path> _files;
            std::optional<std::u16string> _infoText;
            std::optional<int> _stamp;
            bool _fromSnapshot = false;
            bool _valid = false;
            SongDirScope* _previous;

            static inline thread_local SongDirScope* _current = nullptr;
    };

    /// @brief std::filesystem::exists, but answered from the current thread's SongDirScope listing when possible
    inline bool FastExists(std::filesystem::path const& path) {
        if (auto scope = SongDirScope::Current()) {
            if (auto result = scope->Exists(path)) return *result;
        }
        std::error_code ec;
        return std::filesystem::exists(path, ec);
    }
}
