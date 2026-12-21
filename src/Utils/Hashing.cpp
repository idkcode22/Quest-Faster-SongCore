#include "Utils/Hashing.hpp"
#include "CustomJSONData.hpp"
#include "Utils/Cache.hpp"
#include "Utils/SongDirScope.hpp"
#include "logging.hpp"
#include <filesystem>
#include <sys/stat.h>

#include "libcryptopp/shared/sha.h"
#include "libcryptopp/shared/hex.h"
#include "libcryptopp/shared/files.h"

using namespace GlobalNamespace;
using namespace CryptoPP;

namespace SongCore::Utils {
    std::optional<std::string> GetCustomLevelHash(std::filesystem::path const& levelPath, SongCore::CustomJSONData::CustomLevelInfoSaveDataV2* saveData) {
        auto start = std::chrono::high_resolution_clock::now();
        std::string hashHex;

        // get cached info
        auto cacheData = GetCachedInfo(levelPath);
        if(!cacheData.has_value()) return std::nullopt;

        if (cacheData->sha1.has_value()) {
            SONG_TRACE("GetCustomLevelHash Stop Result {} from cache", *cacheData->sha1);
            return *cacheData->sha1;
        }

        auto infoPath = levelPath / "info.dat";
        if(!FastExists(infoPath)) {
            infoPath = levelPath / "Info.dat";
            if(!FastExists(infoPath)) return std::nullopt;
        }

        SHA1 hashType;
        std::string hashResult;
        HashFilter hashFilter(hashType, new StringSink(hashResult));

        FileSource fs(infoPath.c_str(), false);
        fs.Attach(new Redirector(hashFilter));
        fs.Pump(LWORD_MAX);
        fs.Detach();
        for(auto val : saveData->difficultyBeatmapSets) {
            if (!val) continue;
            auto difficultyBeatmaps = val->difficultyBeatmaps;
            if (!difficultyBeatmaps) continue;
            for(auto difficultyBeatmap : difficultyBeatmaps) {
                auto diffPath = levelPath / static_cast<std::string>(difficultyBeatmap->beatmapFilename);
                if(!FastExists(diffPath)) {
                    ERROR("GetCustomLevelHash File {} did not exist", diffPath.string());
                    continue;
                }
                FileSource fs(diffPath.c_str(), false);
                fs.Attach(new Redirector(hashFilter));
                fs.Pump(LWORD_MAX);
                fs.Detach();
            }
        }

        hashFilter.MessageEnd();

        HexEncoder hexEncoder(new StringSink(hashHex));
        hexEncoder.Put((const byte*)hashResult.data(), hashResult.size());

        cacheData->sha1 = hashHex;
        SetCachedInfo(levelPath, *cacheData);

        std::chrono::milliseconds duration = duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start);
        SONG_TRACE("GetCustomLevelHash Stop Result {} Time {}", hashHex, duration.count());
        return hashHex;
    }

    std::optional<std::string> GetCustomLevelHash(std::filesystem::path const& levelPath, SongCore::CustomJSONData::CustomBeatmapLevelSaveDataV4* saveData) {
        auto start = std::chrono::high_resolution_clock::now();
        std::string hashHex;

        // get cached info
        auto cacheData = GetCachedInfo(levelPath);
        if(!cacheData.has_value()) return std::nullopt;

        if (cacheData->sha1.has_value()) {
            SONG_TRACE("GetCustomLevelHash Stop Result {} from cache", *cacheData->sha1);
            return *cacheData->sha1;
        }

        auto infoPath = levelPath / "info.dat";
        if(!FastExists(infoPath)) {
            infoPath = levelPath / "Info.dat";
            if(!FastExists(infoPath)) return std::nullopt;
        }

        auto audioPath = levelPath / static_cast<std::string>(saveData->audio.audioDataFilename);
        if(!FastExists(audioPath)) {
            return std::nullopt;
        }

        SHA1 hashType;
        std::string hashResult;
        HashFilter hashFilter(hashType, new StringSink(hashResult));

        FileSource fs(infoPath.c_str(), false);
        fs.Attach(new Redirector(hashFilter));
        fs.Pump(LWORD_MAX);
        fs.Detach();

        FileSource fsAudio(audioPath.c_str(), false);
        fsAudio.Attach(new Redirector(hashFilter));
        fsAudio.Pump(LWORD_MAX);
        fsAudio.Detach();

        for(auto val : saveData->difficultyBeatmaps) {
            if (!val) continue;
            
            auto diffPath = levelPath / static_cast<std::string>(val->beatmapDataFilename);
            if(!FastExists(diffPath)) {
                ERROR("GetCustomLevelHash File {} did not exist", diffPath.string());
                continue;
            }
            FileSource fs(diffPath.c_str(), false);
            fs.Attach(new Redirector(hashFilter));
            fs.Pump(LWORD_MAX);
            fs.Detach();

            auto lightPath = levelPath / static_cast<std::string>(val->lightshowDataFilename);
            if(!FastExists(lightPath)) {
                ERROR("GetCustomLevelHash Lighting File {} did not exist", diffPath.string());
                continue;
            }
            FileSource fsLight(lightPath.c_str(), false);
            fsLight.Attach(new Redirector(hashFilter));
            fsLight.Pump(LWORD_MAX);
            fsLight.Detach();
        }

        hashFilter.MessageEnd();

        HexEncoder hexEncoder(new StringSink(hashHex));
        hexEncoder.Put((const byte*)hashResult.data(), hashResult.size());

        cacheData->sha1 = hashHex;
        SetCachedInfo(levelPath, *cacheData);

        std::chrono::milliseconds duration = duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start);
        SONG_TRACE("GetCustomLevelHash Stop Result {} Time {}", hashHex, duration.count());
        return hashHex;
    }

    // one stat() per file (instead of separate file_size + last_write_time calls, which each stat again)
    static void HashFile(std::filesystem::path const& file, int& hash, bool& hasFile) {
        struct stat st;
        if (::stat(file.c_str(), &st) != 0) return;
        if (S_ISDIR(st.st_mode)) return;

        hasFile = true;
        hash ^= static_cast<int>(static_cast<uintmax_t>(st.st_size) ^ static_cast<uintmax_t>(static_cast<int64_t>(st.st_mtime)));
    }

    std::optional<int> GetDirectoryHash(std::filesystem::path const& directoryPath) {
        // fast: the folder's modified time. if this song is being loaded with a stamp already taken by the folder scan, reuse it
        auto scope = SongDirScope::Current();
        if (scope && scope->Covers(directoryPath) && scope->Stamp()) return scope->Stamp();
        return DirectoryStamp(directoryPath);
    }

    std::optional<int> GetLegacyDirectoryHash(std::filesystem::path const& directoryPath) {
        // the old way of hashing a folder (sizes and times of every file in it). only used to recognise cache entries
        // written by older versions, so they don't all have to be recalculated once
        int hash = 0;
        bool hasFile = false;

        auto scope = SongDirScope::Current();
        if (scope && scope->Covers(directoryPath)) {
            for (auto const& file : scope->Files()) HashFile(file, hash, hasFile);
        } else {
            std::error_code error_code;
            if (!std::filesystem::is_directory(directoryPath, error_code)) return std::nullopt;

            auto dir_iter = std::filesystem::directory_iterator(directoryPath, error_code);
            if (error_code) return std::nullopt;

            for (auto const& entry : dir_iter) HashFile(entry.path(), hash, hasFile);
        }

        return hasFile ? std::optional<int>(hash) : std::nullopt;
    }
}
