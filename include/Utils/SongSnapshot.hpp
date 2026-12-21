#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Utils/SongDirScope.hpp"

namespace SongCore::Utils {
    /// @brief A saved copy of what we learned about each song folder last time (its file list, its modified-time stamp and
    /// the text of its info.dat). If a folder's stamp is unchanged, loading it needs no storage access except one stat,
    /// which is what makes startup fast. Stored in one file, read in one go.
    class SongSnapshot {
        public:
            using Listing = SongDirListings::Listing;

            /// @brief reads the snapshot file, but only the first time (afterwards the in-memory copy is kept up to date)
            static void LoadIfNeeded(std::filesystem::path const& file) {
                std::lock_guard<std::mutex> lock(Mutex());
                if (_loaded) return;
                _loaded = true;
                _entries.clear();
                ReadFile(file, _entries);
            }

            /// @brief the saved listing for a folder, or nullptr. Only call while nothing is modifying the snapshot (during the scan).
            static Listing const* Find(std::string const& dir) {
                auto itr = _entries.find(dir);
                return itr == _entries.end() ? nullptr : &itr->second;
            }

            static void RecordHit(std::string dir) {
                std::lock_guard<std::mutex> lock(Mutex());
                _hits.insert(std::move(dir));
            }

            static void AddPending(std::string dir, Listing listing) {
                std::lock_guard<std::mutex> lock(Mutex());
                _pending[std::move(dir)] = std::move(listing);
            }

            /// @brief writes the snapshot if anything was added or dropped since it was loaded.
            static void SaveIfChanged(std::filesystem::path const& file) {
                std::lock_guard<std::mutex> lock(Mutex());
                bool dropped = _hits.size() < _entries.size();
                if (_pending.empty() && !dropped) {
                    Release();
                    return;
                }

                // new snapshot = unchanged folders from the old one + folders loaded fresh this time
                std::unordered_map<std::string, Listing> merged;
                merged.reserve(_hits.size() + _pending.size());
                for (auto const& dir : _hits) {
                    auto itr = _entries.find(dir);
                    if (itr != _entries.end()) merged.emplace(dir, std::move(itr->second));
                }
                for (auto& [dir, listing] : _pending) merged[dir] = std::move(listing);

                WriteFile(file, merged);
                Release();
            }

        private:
            /// @brief the snapshot is big (all the info.dat texts), so it isn't kept in memory between refreshes
            static void Release() {
                _entries = {};
                _pending = {};
                _hits = {};
                _loaded = false;
            }

            static constexpr char MAGIC[8] = {'S', 'C', 'S', 'N', 'A', 'P', '0', '1'};

            static std::mutex& Mutex() { static std::mutex m; return m; }

            static inline bool _loaded = false;
            static inline std::unordered_map<std::string, Listing> _entries;
            static inline std::unordered_set<std::string> _hits;
            static inline std::unordered_map<std::string, Listing> _pending;

            static void Put32(std::string& out, uint32_t v) { out.append(reinterpret_cast<char const*>(&v), 4); }
            static void PutStr(std::string& out, std::string const& s) { Put32(out, static_cast<uint32_t>(s.size())); out.append(s); }

            static void WriteFile(std::filesystem::path const& file, std::unordered_map<std::string, Listing> const& entries) {
                std::string out;
                out.append(MAGIC, 8);
                Put32(out, static_cast<uint32_t>(entries.size()));
                for (auto const& [dir, listing] : entries) {
                    if (!listing.stamp || !listing.infoText) continue;
                    PutStr(out, dir);
                    Put32(out, static_cast<uint32_t>(*listing.stamp));
                    Put32(out, static_cast<uint32_t>(listing.entries.size()));
                    for (auto const& entry : listing.entries) {
                        PutStr(out, entry.name);
                        out.push_back(entry.isDir ? 1 : 0);
                    }
                    PutStr(out, *listing.infoText);
                }

                // write to a temp file and rename so a crash mid-write can't leave a half file behind
                std::error_code ec;
                auto tmp = file;
                tmp += ".tmp";
                {
                    std::ofstream stream(tmp, std::ios::out | std::ios::binary | std::ios::trunc);
                    if (!stream.is_open()) return;
                    stream.write(out.data(), static_cast<std::streamsize>(out.size()));
                    if (!stream.good()) return;
                }
                std::filesystem::rename(tmp, file, ec);
            }

            struct Reader {
                char const* p;
                char const* end;
                bool ok = true;

                uint32_t Get32() {
                    if (end - p < 4) { ok = false; return 0; }
                    uint32_t v;
                    std::memcpy(&v, p, 4);
                    p += 4;
                    return v;
                }
                std::string GetStr() {
                    uint32_t len = Get32();
                    if (!ok || static_cast<size_t>(end - p) < len) { ok = false; return {}; }
                    std::string s(p, len);
                    p += len;
                    return s;
                }
                bool GetByte(uint8_t& b) {
                    if (end - p < 1) { ok = false; return false; }
                    b = static_cast<uint8_t>(*p++);
                    return true;
                }
            };

            static void ReadFile(std::filesystem::path const& file, std::unordered_map<std::string, Listing>& out) {
                std::ifstream stream(file, std::ios::in | std::ios::binary | std::ios::ate);
                if (!stream.is_open()) return;
                auto size = stream.tellg();
                if (size < 12) return;
                stream.seekg(0, std::ios::beg);
                std::string data(static_cast<size_t>(size), '\0');
                if (!stream.read(data.data(), size)) return;
                if (std::memcmp(data.data(), MAGIC, 8) != 0) return;

                Reader r{data.data() + 8, data.data() + data.size()};
                uint32_t count = r.Get32();
                if (count > 10000000) return;
                out.reserve(count);
                for (uint32_t i = 0; i < count && r.ok; i++) {
                    std::string dir = r.GetStr();
                    Listing listing;
                    listing.stamp = static_cast<int>(r.Get32());
                    uint32_t entryCount = r.Get32();
                    if (!r.ok || entryCount > 1000000) break;
                    listing.entries.reserve(entryCount);
                    for (uint32_t k = 0; k < entryCount && r.ok; k++) {
                        std::string name = r.GetStr();
                        uint8_t isDir = 0;
                        r.GetByte(isDir);
                        listing.entries.push_back({std::move(name), isDir != 0});
                    }
                    listing.infoText = r.GetStr();
                    listing.fromSnapshot = true;
                    if (!r.ok) break;
                    out.emplace(std::move(dir), std::move(listing));
                }
                // a damaged file is thrown away completely rather than half trusted
                if (!r.ok) out.clear();
            }
    };
}
