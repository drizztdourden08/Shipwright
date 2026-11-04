#pragma once

#include "soh/cvar_prefixes.h"

// CVar names of the Archipelia lobby mode. All of them live under the settings prefix, so they follow the config
// profile (a profile keeps its own lobby seat).

// What the player typed in the Lobby panel. Strings.
#define CVAR_LOBBY_ADDRESS CVAR_SETTING("Archipelia.Lobby.Address")          // host[:port], default port 38290
#define CVAR_LOBBY_CODE CVAR_SETTING("Archipelia.Lobby.Code")                // the lobby code, as typed
#define CVAR_LOBBY_DISPLAY_NAME CVAR_SETTING("Archipelia.Lobby.DisplayName") // shown to the other members
#define CVAR_LOBBY_LOCATION CVAR_SETTING("Archipelia.Lobby.Location")        // Local, LAN or Remote (an integer, LobbyLocation)
#define CVAR_LOBBY_CONNECT_MODE CVAR_SETTING("Archipelia.Lobby.ConnectMode") // Auto or Manual (an integer, 0 = Auto)
#define CVAR_LOBBY_LOCAL_PORT CVAR_SETTING("Archipelia.Lobby.LocalPort")      // port of the Local list (integer, default 38290)

// The seat to resume after a restart: written when the lobby welcomes us, deleted on Leave or when the lobby
// refuses the token. Strings. The token is a secret: it is stored here and sent as hello.resume to the address
// it was issued for, and is never logged or shown.
#define CVAR_LOBBY_TOKEN CVAR_SETTING("Archipelia.Lobby.Token")
#define CVAR_LOBBY_MEMBER_ID CVAR_SETTING("Archipelia.Lobby.MemberId")
#define CVAR_LOBBY_SEAT_ADDRESS CVAR_SETTING("Archipelia.Lobby.SeatAddress") // the address the token belongs to
#define CVAR_LOBBY_SEAT_CODE CVAR_SETTING("Archipelia.Lobby.SeatCode")       // the normalized lobby code of the seat
