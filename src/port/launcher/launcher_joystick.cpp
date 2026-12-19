#include "launcher_joystick.h"
#include "launcher_paths.h"

#include "../input/joystick_calibration.h"

#include <cerrno>
#include <fstream>
#include <system_error>

namespace wc1_launcher {

namespace fs = std::filesystem;

fs::path joystick_calibration_path(const fs::path &gameDirectory)
{
    const auto gameData = find_child_case_insensitive(gameDirectory, "GAMEDAT");
    if (!gameData)
        return {};
    if (const auto existing = find_child_case_insensitive(*gameData, SDL_JOYSTICK_CALIBRATION_FILE))
        return *existing;
    return *gameData / SDL_JOYSTICK_CALIBRATION_FILE;
}

std::optional<JoystickCalibration> read_joystick_calibration(const fs::path &path)
{
    JoystickCalibration calibration;
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char *>(calibration.data()),
                    static_cast<std::streamsize>(sizeof(calibration))))
        return std::nullopt;
    return calibration;
}

bool write_joystick_calibration(const fs::path &path, const JoystickCalibration &calibration,
                                std::string &error)
{
    errno = 0;
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (output)
        output.write(reinterpret_cast<const char *>(calibration.data()),
                     static_cast<std::streamsize>(sizeof(calibration)));
    output.close();
    if (output)
        return true;
    error = std::generic_category().message(errno != 0 ? errno : EIO);
    return false;
}

bool remove_joystick_calibration(const fs::path &path, std::string &error)
{
    std::error_code code;
    fs::remove(path, code);
    if (!code)
        return true;
    error = code.message();
    return false;
}

} // namespace wc1_launcher
