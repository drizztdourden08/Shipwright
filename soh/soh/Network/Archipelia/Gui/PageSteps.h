#pragma once

#ifdef __cplusplus

namespace Archipelia {

// The steps of the Archipelia page (1-based, as the stepper numbers them).
//   Lobby:  1 Options, 2 Join lobby, 3 Host approval, 4 Ready, 5 Playing
//   Server: 1 Options, 2 Connect, 3 Playing
// Steps 1 and 2 are the ones the player picks by clicking, before a join; from the join on the step follows the session
// (LobbyMode / ApClient) and the earlier ones are not clickable.
constexpr int kStepOptions = 1;
constexpr int kStepJoin = 2; // Join lobby, or Connect in server mode

// The step the player picked before a join (Options or Join / Connect). Starts on Options.
int PreJoinStep();
void SetPreJoinStep(int step);

// The autotest captures show a step whatever the session says; 0 clears it. Only a step the page can draw
// (Options or Join / Connect, and only Options while a session runs).
void ForcePageStep(int step);
int ForcedPageStep();

} // namespace Archipelia

#endif // __cplusplus
