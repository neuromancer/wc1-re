#include "launcher_config.h"
#include "launcher_paths.h"
#include "../platform/options.h"

#include <SDL_error.h>
#include <SDL_filesystem.h>

#include <charconv>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace wc1_launcher {
namespace {

std::string_view trim_setting(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    const auto last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

/* A name in the settings: lowercase letters, digits and dashes. */
bool valid_name(std::string_view name)
{
    for (const char character : name) {
        if (!((character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9') || character == '-'))
            return false;
    }
    return true;
}

/* A [keys] line: an action name and its bindings, both plain ASCII with
 * other bytes percent-encoded (see src/port/input/keymap.c). */
bool valid_key_binding(std::string_view action, std::string_view bindings)
{
    if (action.empty())
        return false;
    for (const char character : action) {
        if (!((character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9') || character == '-'))
            return false;
    }
    for (const char character : bindings) {
        if (!((character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9') ||
              character == '-' || character == '%' || character == '+' || character == ','))
            return false;
    }
    return true;
}

bool valid_setting_utf8(std::string_view text)
{
    /* Slint rejects invalid UTF-8. SDL may skip or replace bad bytes, so a
     * conversion must reproduce the complete value before it reaches the GUI. */
    char *converted = SDL_iconv_string("UTF-8", "UTF-8", text.data(), text.size());
    if (converted == nullptr)
        return false;
    const bool valid = text == std::string_view(converted);
    SDL_free(converted);
    return valid;
}

/* A quoted absolute path setting, such as the game or ROM folder. */
bool read_path_setting(std::string_view value, char *target, size_t capacity)
{
    /* Only the surrounding quotes have syntax; backslashes and punctuation
     * inside the path are literal, including on Windows. */
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        value = value.substr(1, value.size() - 2);
    if (value.empty() || value.size() >= capacity ||
        value.find_first_of("\r\n") != std::string_view::npos ||
        !valid_setting_utf8(value) || !path_from_utf8(value).is_absolute())
        return false;
    std::memcpy(target, value.data(), value.size());
    target[value.size()] = '\0';
    return true;
}

/* A line of text the player typed, such as a room code or callsign. */
bool valid_text_setting(std::string_view value)
{
    for (const char character : value) {
        if (static_cast<unsigned char>(character) < ' ' || character == '\x7f')
            return false;
    }
    return !value.empty() && valid_setting_utf8(value);
}

bool read_text_setting(std::string_view value, char *target, size_t capacity)
{
    if (value.size() >= capacity || !valid_text_setting(value))
        return false;
    std::memcpy(target, value.data(), value.size());
    target[value.size()] = '\0';
    return true;
}

/* A libmt32emu machine id: lowercase letters, digits and underscores. */
bool valid_machine_id(std::string_view value, size_t capacity)
{
    if (value.empty() || value.size() >= capacity)
        return false;
    for (const char character : value) {
        if (!((character >= 'a' && character <= 'z') ||
              (character >= '0' && character <= '9') || character == '_'))
            return false;
    }
    return true;
}

void read_option(SdlLauncherOptions &options, const SdlOption &option, std::string_view value)
{
    char *field = reinterpret_cast<char *>(&options) + option.offset;

    switch (option.kind) {
    case SDL_OPTION_NUMBER: {
        int number;
        const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
        if (result.ec == std::errc() && result.ptr == value.data() + value.size() &&
            number >= 0 && number <= option.maximum)
            std::memcpy(field, &number, sizeof(number));
        break;
    }
    case SDL_OPTION_FRAME_RATE:
        if (value.size() < 8) {
            const int halves = SdlParseFlightFps(std::string(value).c_str());
            if (halves > 0)
                std::memcpy(field, &halves, sizeof(halves));
        }
        break;
    case SDL_OPTION_PATH:
        read_path_setting(value, field, option.size);
        break;
    case SDL_OPTION_NAME:
        if (valid_machine_id(value, option.size)) {
            std::memcpy(field, value.data(), value.size());
            field[value.size()] = '\0';
        }
        break;
    case SDL_OPTION_TEXT:
        read_text_setting(value, field, option.size);
        break;
    }
}

void write_option(std::ostream &output, const SdlLauncherOptions &options, const SdlOption &option)
{
    const char *field = reinterpret_cast<const char *>(&options) + option.offset;
    int number;

    switch (option.kind) {
    case SDL_OPTION_NUMBER:
        /* An unset Sound (-1) stays unset. */
        std::memcpy(&number, field, sizeof(number));
        if (number >= 0 && number <= option.maximum)
            output << option.key << '=' << number << '\n';
        break;
    case SDL_OPTION_FRAME_RATE:
        std::memcpy(&number, field, sizeof(number));
        output << option.key << '=' << flight_fps_text(number) << '\n';
        break;
    case SDL_OPTION_PATH:
        if (field[0] != '\0')
            output << option.key << "=\"" << field << "\"\n";
        break;
    case SDL_OPTION_NAME:
        if (valid_machine_id(field, option.size))
            output << option.key << '=' << field << '\n';
        break;
    case SDL_OPTION_TEXT:
        if (valid_text_setting(std::string_view(field, strnlen(field, option.size))))
            output << option.key << '=' << field << '\n';
        break;
    }
}

} // namespace

std::filesystem::path launcher_config_path()
{
    /* Share the existing SDL registry emulation's preference directory. */
    char *directory = SDL_GetPrefPath("Origin Systems", "WC Kilrathi Saga");
    if (directory == nullptr) {
        std::fprintf(stderr, "Cannot locate launcher settings: %s\n", SDL_GetError());
        return {};
    }
    const auto path = path_from_utf8(directory) / "launcher.ini";
    SDL_free(directory);
    return path;
}

bool load_launcher_config(const std::filesystem::path &path,
                          SdlLauncherOptions &options)
{
    if (path.empty())
        return false;
    std::ifstream input(path, std::ios::binary);
    std::string line;
    bool hasLauncherSection = false;
    bool inLauncherSection = false;
    bool inKeysSection = false;
    bool inPadSection = false;
    bool firstLine = true;
    std::string keyBindings;
    std::string padBindings;

    while (std::getline(input, line)) {
        std::string_view text(line);
        if (firstLine && text.starts_with("\xef\xbb\xbf"))
            text.remove_prefix(3);
        firstLine = false;
        if (text.find('\0') != std::string_view::npos)
            continue;
        text = trim_setting(text);
        if (text.empty() || text.front() == ';' || text.front() == '#')
            continue;
        if (text.front() == '[') {
            inLauncherSection = text == "[launcher]";
            hasLauncherSection |= inLauncherSection;
            inKeysSection = text == "[keys]";
            inPadSection = text == "[pad]";
            continue;
        }
        const auto separator = text.find('=');
        if ((!inLauncherSection && !inKeysSection && !inPadSection) ||
            separator == std::string_view::npos)
            continue;
        const auto key = trim_setting(text.substr(0, separator));
        auto value = trim_setting(text.substr(separator + 1));
        if (inKeysSection) {
            /* An empty value is an action with no keys left. */
            if (valid_key_binding(key, value) &&
                keyBindings.size() + key.size() + value.size() + 2 < sizeof(options.keyBindings))
                keyBindings.append(key).append("=").append(value).append("\n");
            continue;
        }
        if (inPadSection) {
            /* A game controller input and its function (src/port/input/pad_bindings.h);
               an empty value leaves the input unbound. */
            if (!key.empty() && valid_name(key) && valid_name(value) &&
                padBindings.size() + key.size() + value.size() + 2 < sizeof(options.padBindings))
                padBindings.append(key).append("=").append(value).append("\n");
            continue;
        }
        if (value.empty())
            continue;
        if (key == "game_directory") {
            read_path_setting(value, options.gameDirectory, sizeof(options.gameDirectory));
            continue;
        }
        const SdlOption *option = SdlFindOption(std::string(key).c_str());
        if (option != nullptr && !SdlOptionGiven(&options, option->offset))
            read_option(options, *option, value);
    }
    std::memcpy(options.keyBindings, keyBindings.c_str(), keyBindings.size() + 1);
    std::memcpy(options.padBindings, padBindings.c_str(), padBindings.size() + 1);
    return hasLauncherSection;
}

bool save_launcher_config(const std::filesystem::path &path,
                          const SdlLauncherOptions &options)
{
    if (path.empty() || std::strpbrk(options.gameDirectory, "\r\n") != nullptr)
        return false;
    for (size_t index = 0; index < g_nSdlOptionCount; index++) {
        if (g_aSdlOptions[index].kind == SDL_OPTION_PATH &&
            std::strpbrk(reinterpret_cast<const char *>(&options) + g_aSdlOptions[index].offset,
                         "\r\n") != nullptr)
            return false;
    }
    auto temporaryPath = path;
    temporaryPath += ".tmp";
    std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
    if (!output)
        return false;
    output << "[launcher]\n"
           << "game_directory=\"" << options.gameDirectory << "\"\n";
    for (size_t index = 0; index < g_nSdlOptionCount; index++)
        write_option(output, options, g_aSdlOptions[index]);
    const std::string_view keyBindings(options.keyBindings,
                                       strnlen(options.keyBindings, sizeof(options.keyBindings)));
    if (!keyBindings.empty()) {
        output << "[keys]\n" << keyBindings;
        if (keyBindings.back() != '\n')
            output << '\n';
    }
    const std::string_view padBindings(options.padBindings,
                                       strnlen(options.padBindings, sizeof(options.padBindings)));
    if (!padBindings.empty()) {
        output << "[pad]\n" << padBindings;
        if (padBindings.back() != '\n')
            output << '\n';
    }
    output.close();

    std::error_code error;
    if (output) {
        std::filesystem::rename(temporaryPath, path, error);
        if (!error)
            return true;
    }
    std::filesystem::remove(temporaryPath, error);
    return false;
}

std::string flight_fps_text(int halves)
{
    return std::to_string(halves / 2) + (halves % 2 != 0 ? ".5" : "");
}

bool save_launcher_flight_fps(const std::filesystem::path &path, int halves)
{
    SdlLauncherOptions options;

    if (halves < SDL_LAUNCHER_FLIGHT_FPS_MINIMUM || halves > SDL_LAUNCHER_FLIGHT_FPS_MAXIMUM)
        return false;
    SdlSetDefaultOptions(&options);
    if (!load_launcher_config(path, options))
        return false;
    options.flightFpsHalves = halves;
    return save_launcher_config(path, options);
}

} // namespace wc1_launcher
