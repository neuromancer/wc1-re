/* The launcher's [hotas] section, also used when starting a flight from the command line. */
#ifndef SDL_PORT_HOTAS_CONFIG_H
#define SDL_PORT_HOTAS_CONFIG_H

struct SdlHotasProfile;

#ifdef __cplusplus
#include <iosfwd>
#include <string>

std::string SdlLauncherSettingsPath();
void SdlReadHotasBinding(const std::string &line, SdlHotasProfile &profile);
void SdlReadHotasConfig(std::istream &input, SdlHotasProfile &profile);
void SdlWriteHotasConfig(std::ostream &output, const SdlHotasProfile &profile);

extern "C" {
#endif
void SdlLoadSavedHotasProfile(struct SdlHotasProfile *profile);
#ifdef __cplusplus
}
#endif

#endif
