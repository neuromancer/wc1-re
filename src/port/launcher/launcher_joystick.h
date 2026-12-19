#ifndef WC1_SLINT_LAUNCHER_JOYSTICK_H
#define WC1_SLINT_LAUNCHER_JOYSTICK_H

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace wc1_launcher {

// j.cal's words, in src/port/input/joystick_calibration.h's order.
using JoystickCalibration = std::array<std::uint16_t, 7>;

// GAMEDAT/j.cal in an installation, matching an existing file's case;
// empty without GAMEDAT.
std::filesystem::path joystick_calibration_path(const std::filesystem::path &gameDirectory);
std::optional<JoystickCalibration> read_joystick_calibration(const std::filesystem::path &path);
bool write_joystick_calibration(const std::filesystem::path &path,
                                const JoystickCalibration &calibration, std::string &error);
bool remove_joystick_calibration(const std::filesystem::path &path, std::string &error);

} // namespace wc1_launcher

#endif
