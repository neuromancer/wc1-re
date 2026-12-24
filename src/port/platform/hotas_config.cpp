#include "hotas_config.h"
#include "input/hotas.h"
#include <cstdio>
#include <sstream>

namespace {

bool validControl(int action, const SdlHotasBinding &binding)
{
    if (binding.index < 0 || binding.index > 255 || binding.occurrence < 0)
        return false;
    if (binding.kind == SDL_HOTAS_AXIS)
        return binding.direction == 1 || binding.direction == -1;
    if (action < SDL_HOTAS_FIRST_KEY)
        return false;
    if (binding.kind == SDL_HOTAS_BUTTON)
        return binding.direction == 0;
    return binding.kind == SDL_HOTAS_HAT &&
        (binding.direction == SDL_HAT_UP || binding.direction == SDL_HAT_DOWN ||
         binding.direction == SDL_HAT_LEFT || binding.direction == SDL_HAT_RIGHT);
}

} // namespace

void SdlReadHotasBinding(const std::string &line, SdlHotasProfile &profile)
{
    const auto equals = line.find('=');
    if (equals == std::string::npos || line.find_first_of("\r\0", 0, 2) != std::string::npos)
        return;
    const int action = SdlFindHotasAction(line.substr(0, equals).c_str());
    if (action < 0)
        return;
    std::istringstream input(line.substr(equals + 1));
    SdlHotasBinding binding {};
    std::string guid, name, serial, path;
    if (!(input >> binding.kind >> binding.index >> binding.direction >> binding.occurrence >> guid) ||
        !validControl(action, binding) || guid.size() != sizeof(binding.guid) - 1 ||
        guid.find_first_not_of("0123456789abcdef") != std::string::npos ||
        input.get() != '\t' || !std::getline(input, name, '\t') || input.eof() ||
        !std::getline(input, serial, '\t') || input.eof())
        return;
    std::getline(input, path);
    if (name.size() >= sizeof(binding.name) || serial.size() >= sizeof(binding.serial) ||
        path.size() >= sizeof(binding.path) || path.find('\t') != std::string::npos)
        return;
    char *utf8 = SDL_iconv_string("UTF-8", "UTF-8", name.c_str(), name.size() + 1);
    const bool validName = utf8 && name == utf8;
    SDL_free(utf8);
    if (!validName)
        return;
    SDL_strlcpy(binding.guid, guid.c_str(), sizeof(binding.guid));
    SDL_strlcpy(binding.name, name.c_str(), sizeof(binding.name));
    SDL_strlcpy(binding.serial, serial.c_str(), sizeof(binding.serial));
    SDL_strlcpy(binding.path, path.c_str(), sizeof(binding.path));
    profile.bindings[action] = binding;
}

std::string SdlLauncherSettingsPath()
{
    char *directory = SDL_GetPrefPath("Origin Systems", "WC Kilrathi Saga");
    if (!directory) {
        std::fprintf(stderr, "Cannot locate launcher settings: %s\n", SDL_GetError());
        return {};
    }
    std::string path(directory);
    SDL_free(directory);
    return path + "launcher.ini";
}

void SdlReadHotasConfig(std::istream &input, SdlHotasProfile &profile)
{
    profile = {};
    bool inSection = false;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty() && line.front() == '[')
            inSection = line == "[hotas]";
        else if (inSection)
            SdlReadHotasBinding(line, profile);
    }
}

void SdlWriteHotasConfig(std::ostream &output, const SdlHotasProfile &profile)
{
    bool header = false;
    for (int action = 0; action < SDL_HOTAS_ACTIONS; ++action) {
        const auto &binding = profile.bindings[action];
        if (!binding.kind)
            continue;
        if (!header) {
            output << "[hotas]\n";
            header = true;
        }
        output << SdlHotasActionId(action) << '=' << binding.kind << ' ' << binding.index << ' '
               << binding.direction << ' ' << binding.occurrence << ' ' << binding.guid << '\t'
               << binding.name << '\t' << binding.serial << '\t' << binding.path << '\n';
    }
}

void SdlLoadSavedHotasProfile(SdlHotasProfile *profile)
{
    size_t size;
    const auto path = SdlLauncherSettingsPath();
    if (path.empty())
        return;
    char *data = static_cast<char *>(SDL_LoadFile(path.c_str(), &size));
    if (data) {
        std::istringstream input(std::string(data, size));
        SDL_free(data);
        SdlReadHotasConfig(input, *profile);
    }
}
