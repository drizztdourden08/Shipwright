#pragma once

// The world entry of `hello`: the apworld the game ships in its archipelia/ folder (picked through the builds manifest
// oot_soh.apworld.json), its SHA-256, and the Sigstore bundle (named by the manifest, GitHub artifact attestation of
// the file) that proves the bytes come from our release workflow. The game name, the module and the world version are read from the apworld's own archipelago.json,
// so they cannot drift from the file that is uploaded. No bundle = no proof: the member is "unlisted" on the server.

#ifdef __cplusplus

#include <filesystem>
#include <string>

#include "LobbyMessages.h"
#include "LobbyUploads.h"

namespace Archipelia::Lobby {

struct LoadedWorld {
    bool found = false;
    std::string error;     // why the world cannot be used, empty when found
    std::string path;      // the apworld file, for messages
    WorldEntry entry;      // filled for hello (proofBundle null when hasProof is false)
    UploadFile file;       // the bytes to upload when the lobby asks for entry.sha256
    bool hasProof = false;
    std::string proofError; // a bundle was there but unusable (not JSON), empty otherwise
};

// Reads `archipeliaDir`/oot_soh.apworld.json (the client-kit builds manifest), takes the build whose archipelagoVersion
// is `archipelagoVersion`, loads its `file` and checks the file against the manifest's sha256, then loads its `bundle`
// when that file exists (else the world is unproven). Missing manifest, build or file set `error`.
LoadedWorld LoadBundledWorld(const std::filesystem::path& archipeliaDir, const std::string& archipelagoVersion);

// archipelago.json of an apworld held in memory. false (and `error`) when the zip or the manifest is unreadable.
struct WorldManifest {
    std::string game;
    std::string module; // the package folder inside the zip
    std::string worldVersion;
};
bool ReadWorldManifest(const std::string& zipBytes, WorldManifest* out, std::string* error);

} // namespace Archipelia::Lobby

#endif // __cplusplus
