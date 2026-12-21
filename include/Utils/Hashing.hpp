#pragma once

#include "CustomJSONData.hpp"

namespace SongCore::Utils {
    std::optional<std::string> GetCustomLevelHash(std::filesystem::path const& levelPath, SongCore::CustomJSONData::CustomLevelInfoSaveDataV2* saveData);
    std::optional<std::string> GetCustomLevelHash(std::filesystem::path const& levelPath, SongCore::CustomJSONData::CustomBeatmapLevelSaveDataV4* saveData);
    /// @brief value that changes when the folder's contents change (its modified time)
    std::optional<int> GetDirectoryHash(std::filesystem::path const& directoryPath);
    /// @brief the hash older versions of SongCore stored in the cache (sizes and times of every file), used to migrate old cache entries
    std::optional<int> GetLegacyDirectoryHash(std::filesystem::path const& directoryPath);
}
