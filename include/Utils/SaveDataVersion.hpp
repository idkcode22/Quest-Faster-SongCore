#pragma once

#include <string_view>

#include "System/Version.hpp"

namespace SongCore {
    struct Version {
        int major, minor, patch;
        constexpr Version(int major = 0, int minor = 0, int patch = 0) noexcept : major(major), minor(minor), patch(patch) {}
        explicit Version(System::Version* ver) : major(ver->Major), minor(ver->Minor), patch(ver->Build) {}

        operator System::Version*() const {
            return System::Version::New_ctor(major, minor, patch);
        }

        bool operator <(Version const& rhs) const { 
            if (major < rhs.major) return true;
            if (major == rhs.major && minor < rhs.minor) return true;
            if (major == rhs.major && minor == rhs.minor && patch < rhs.patch) return true;
            return false;
        }
        bool operator <=(Version const& rhs) const {
            if (major == rhs.major && minor == rhs.minor && patch <= rhs.patch) return true;
            if (major == rhs.major && minor <= rhs.minor) return true;
            if (major <= rhs.major) return true;
            return false;
        }
        bool operator ==(Version const& rhs) const { 
            return major == rhs.major && minor == rhs.minor && patch == rhs.patch;
        }
        bool operator >(Version const& rhs) const { 
            if (major > rhs.major) return true;
            if (major == rhs.major && minor > rhs.minor) return true;
            if (major == rhs.major && minor == rhs.minor && patch > rhs.patch) return true;
            return false;
        }
        bool operator >=(Version const& rhs) const { 
            if (major == rhs.major && minor == rhs.minor && patch >= rhs.patch) return true;
            if (major == rhs.major && minor >= rhs.minor) return true;
            if (major >= rhs.major) return true;
            return false;
        }

        static Version noVersion;
    };

    /// @brief parses a version from the filepath that should be pointing to a json file
    /// @brief reads just the major version out of the start of an info.dat's text, without allocating any managed objects.
    /// @return 0 if no version was found (same as Version::noVersion)
    int MajorVersionFromText(std::u16string_view text);

    Version VersionFromFilePath(std::filesystem::path const& filePath);
    /// @brief parses a version from the data
    Version VersionFromFileData(std::string const& data);
}
