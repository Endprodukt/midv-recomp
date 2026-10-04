#pragma once

#include <string>

struct Settings;

// Creates or updates one version's calibrated CMOS before that version is launched.
// The path is absolute; settings contain operator overrides shared across revisions.
bool prepare_version_nvram(const Settings &settings, const std::string &version, const std::string &path);
