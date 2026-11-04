#pragma once

#include "soh/cvar_prefixes.h"

// CVar names and runtime file locations shared by the Archipelia panels (the Options page, and the lobby and
// server panels that read the slot name). All CVars live under the settings prefix, so they follow the config
// profile.

// The player's slot name (the YAML "name"). String.
#define CVAR_ARCHIPELIA_SLOT_NAME CVAR_SETTING("Archipelia.SlotName")
#define CVAR_ARCHIPELIA_SLOT_NAME_DEFAULT "Link"

// The option values of the profile as JSON text ({key: value}, see OptionValues::ToJson). String.
#define CVAR_ARCHIPELIA_OPTION_VALUES CVAR_SETTING("Archipelia.OptionValues")

// The file path typed in the Options page for Import YAML / Export YAML. String.
#define CVAR_ARCHIPELIA_YAML_PATH CVAR_SETTING("Archipelia.YamlPath")

// Whether the "Archipelago options" section at the bottom of the Archipelia page is open (integer, 1 = open, default
// closed).
#define CVAR_ARCHIPELIA_OPTIONS_OPEN CVAR_SETTING("Archipelia.OptionsOpen")

// The schema files, relative to the folder holding the executable (Ship::Context::GetPathRelativeToAppBundle).
// If a file is not found there, the same relative path under the SoH user data folder is tried, so a newer
// schema can be dropped in without touching the install.
#define ARCHIPELIA_SCHEMA_OPTIONS_FILE "archipelia/options.json"
#define ARCHIPELIA_SCHEMA_META_FILE "archipelia/options.meta.json"
