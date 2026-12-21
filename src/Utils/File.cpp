#include "Utils/File.hpp"
#include "logging.hpp"

#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "paper2_scotland2/shared/utfcpp/source/utf8.h"

#include "Utils/SongDirScope.hpp"

namespace SongCore::Utils {
    namespace {
        // reads the whole file in one go and converts utf8 -> utf16 in one pass.
        // this is far quicker than pulling chars through istreambuf_iterator + codecvt one by one.
        // returns false if the file couldn't be read or isn't valid utf8 (caller falls back to the slow path)
        bool FastReadText(std::filesystem::path const& path, std::u16string& out) {
            std::ifstream file(path, std::ios::in | std::ios::binary | std::ios::ate);
            if (!file.is_open()) return false;
            auto size = file.tellg();
            if (size < 0) return false;
            file.seekg(0, std::ios::beg);

            std::string bytes(static_cast<size_t>(size), '\0');
            if (size > 0 && !file.read(bytes.data(), size)) return false;

            try {
                out.clear();
                out.reserve(bytes.size());
                utf8::utf8to16(bytes.begin(), bytes.end(), std::back_inserter(out));
            } catch (std::exception const&) {
                return false;
            }
            return true;
        }
    }

    std::vector<std::filesystem::path> GetFolders(std::filesystem::path path) {
        std::vector<std::filesystem::path> dirs;
        if (!std::filesystem::is_directory(path)) {
            return {};
        }

        std::error_code error;
        auto directory_iter = std::filesystem::directory_iterator(path, std::filesystem::directory_options::none, error);

        for (auto const& entry : directory_iter) {
            if (entry.is_directory()) {
                dirs.emplace_back(entry);
            }
        }

        return dirs;
    }

    std::vector<std::string> GetFolders(std::string_view path) {
        std::vector<std::string> dirs;
        if (!std::filesystem::is_directory(path)) {
            return dirs;
        }

        std::error_code error;
        auto directory_iter = std::filesystem::directory_iterator(path, std::filesystem::directory_options::none, error);

        for (auto const& entry : directory_iter) {
            if (entry.is_directory()) {
                dirs.push_back(entry.path().string());
            }
        }

        return dirs;
    }

    std::u16string ReadText(std::string_view path){
        return ReadText(std::filesystem::path(path));
    }

    std::u16string ReadText(std::filesystem::path path) {
        // info.dat gets read twice while loading a song (version check, then parsing), so the second read comes from memory
        auto scope = SongDirScope::Current();
        if (scope) {
            if (auto cached = scope->CachedInfoText(path)) return *cached;
        }

        if (std::u16string fast; FastReadText(path, fast)) {
            if (scope) scope->CacheInfoText(path, fast);
            return fast;
        }
        if(!std::filesystem::exists(path))
            return u"";
        std::basic_ifstream<char16_t> fileStream(path, std::ifstream::in);
        if(!fileStream.is_open())
            return u"";
        return std::u16string((std::istreambuf_iterator<char16_t>(fileStream)), std::istreambuf_iterator<char16_t>());
    }

    const char* ReadBytes(std::string_view path, size_t& size_out) {
        size_out = 0;
        if(!fileexists(path))
            return nullptr;
        std::ifstream fileStream(path.data(), std::ifstream::in | std::ios::binary | std::ifstream::ate);
        size_out = fileStream.tellg();
        if(!fileStream.is_open())
            return nullptr;
        char* data = new char[size_out];
        fileStream.seekg(fileStream.beg);
        fileStream.read(data, size_out);
        return data;
    }
}
