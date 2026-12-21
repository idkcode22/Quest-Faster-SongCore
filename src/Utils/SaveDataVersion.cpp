#include "Utils/SaveDataVersion.hpp"
#include "logging.hpp"
#include <regex>
#include <fstream>

namespace SongCore {
    Version Version::noVersion(0, 0, 0);

    Version GetVersion(std::string const& data) {
        if (data.empty()) return Version::noVersion;

        std::string truncatedText(data.substr(0, 50));
        static const std::regex versionRegex (R"("_?version"\s*:\s*"[0-9]+\.[0-9]+\.?[0-9]?")", std::regex_constants::optimize);
        std::smatch matches;
        if (std::regex_search(truncatedText, matches, versionRegex)) {
            if (!matches.empty()) {
                auto version = matches[0].str();
                version = version.substr(0, version.length()-1);
                version = version.substr(version.find_last_of('\"')+1, version.length());
                try {
                    // horrible I know, unless I find a way to split the version back into 3 nums there's not a lot to do
                    return Version(System::Version::New_ctor(version));
                } catch(const std::runtime_error& e) {
                    ERROR("BeatmapSaveDataHelpers_GetVersion Invalid version: '{}'!", version);
                }
            }
        }

        return Version::noVersion;
    }

    int MajorVersionFromText(std::u16string_view text) {
        if (text.empty()) return 0;

        // only the start of the file matters, and the version key is plain ascii
        std::string truncatedText;
        size_t len = std::min<size_t>(text.size(), 50);
        truncatedText.reserve(len);
        for (size_t i = 0; i < len; i++) truncatedText.push_back(text[i] < 128 ? static_cast<char>(text[i]) : '?');

        static const std::regex versionRegex (R"("_?version"\s*:\s*"([0-9]+)\.[0-9]+\.?[0-9]?")", std::regex_constants::optimize);
        std::smatch matches;
        if (std::regex_search(truncatedText, matches, versionRegex) && matches.size() > 1) {
            try {
                return std::stoi(matches[1].str());
            } catch (std::exception const&) {
                ERROR("MajorVersionFromText Invalid version: '{}'!", matches[0].str());
            }
        }
        return 0;
    }

    Version VersionFromFilePath(std::filesystem::path const& filePath) {
        // no separate exists() check, a failed open is handled below (saves a stat per song)
        std::ifstream file(filePath, std::ios::ate);
        if (!file.is_open()) return Version::noVersion;
        auto end = file.tellg();
        if (end < 0) return Version::noVersion;
        auto len = std::min<std::size_t>(static_cast<std::size_t>(end), 50);
        file.seekg(0, std::ios::beg);
        std::string startOfFile(len, 0);
        file.read(startOfFile.data(), len);
        return GetVersion(startOfFile);
    }

    Version VersionFromFileData(std::string const& data) {
        return GetVersion(data);
    }
}
