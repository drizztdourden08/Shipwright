#pragma once

// Archipelia: CVar names for the Archipelago server mode. They live under gRemote.Archipelia.* in
// shipofharkinian.json. The GUI (Gui/ApServerPanel) binds widgets to these names, ArchipeliaService and ApClient read
// them. Status is never stored in a CVar: it lives in ApClient memory.

#include "soh/cvar_prefixes.h"

#define CVAR_ARCHIPELIA(var) CVAR_REMOTE("Archipelia." var)

// Connection fields (strings). The slot name is not here: it is the player's option, CVAR_ARCHIPELIA_SLOT_NAME in
// Options/OptionsCVars.h, shared by the Options page, the server panel and the lobby panel.
#define CVAR_AP_SERVER_ADDRESS CVAR_ARCHIPELIA("ServerAddress") // "host:port", default archipelago.gg:38281
#define CVAR_AP_PASSWORD CVAR_ARCHIPELIA("Password")

// Options (integers, 0 or 1)
#define CVAR_AP_DEATH_LINK CVAR_ARCHIPELIA("DeathLink")
#define CVAR_AP_INSTANT_RECEIVE CVAR_ARCHIPELIA("InstantReceive")           // skip the get-item animation
#define CVAR_AP_LIMIT_CONSOLE CVAR_ARCHIPELIA("LimitConsoleToPlayer")       // console shows only our own events
#define CVAR_AP_AUTO_CONNECT CVAR_ARCHIPELIA("AutoConnect")                 // reconnect when a bound save loads

// Window visibility (integers, 0 or 1), used by Gui/Ap*Window
#define CVAR_AP_WINDOW_CONSOLE CVAR_WINDOW("ArchipeliaConsole")
#define CVAR_AP_WINDOW_HINTS CVAR_WINDOW("ArchipeliaHints")
#define CVAR_AP_WINDOW_STATUS CVAR_WINDOW("ArchipeliaStatus")

#define AP_DEFAULT_SERVER_ADDRESS "archipelago.gg:38281"
