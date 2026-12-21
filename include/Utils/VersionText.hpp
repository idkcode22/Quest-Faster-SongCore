#pragma once

#include <algorithm>
#include <regex>
#include <string>
#include <string_view>

namespace SongCore::Utils {
    /// @brief reads just the major version out of the start of an info.dat's text, without allocating any managed objects.
    /// @return 0 if no version was found (same as an unversioned file, which is loaded as v3)
    inline int MajorVersionFromInfoText(std::u16string_view text) {
        if (text.empty()) return 0;

        // only the start of the file matters, and the version key is plain ascii
        std::string truncatedText;
        size_t len = std::min<size_t>(text.size(), 50);
        truncatedText.reserve(len);
        for (size_t i = 0; i < len; i++) truncatedText.push_back(text[i] < 128 ? static_cast<char>(text[i]) : '?');

        static const std::regex versionRegex(R"("_?version"\s*:\s*"([0-9]+)\.[0-9]+\.?[0-9]?")", std::regex_constants::optimize);
        std::smatch matches;
        if (std::regex_search(truncatedText, matches, versionRegex) && matches.size() > 1) {
            try {
                return std::stoi(matches[1].str());
            } catch (std::exception const&) {}
        }
        return 0;
    }
}
