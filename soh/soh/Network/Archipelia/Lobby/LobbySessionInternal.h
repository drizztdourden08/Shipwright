#pragma once

// Shared by LobbySession.cpp (lifecycle, dispatch), LobbySessionMessages.cpp (connection and lobby messages) and
// LobbySessionUploads.cpp (upload messages). Not for other code.

#ifdef __cplusplus

#include <string>
#include <vector>

#include "LobbySession.h"

namespace Archipelia::Lobby::Detail {

inline constexpr int kUploadRetries = 1; // hash mismatch: send the file once more

bool IsTerminal(LobbyPhase phase);
void Emit(Step& s, nlohmann::json frame);
void Order(Step& s, Effect::Kind kind, int delaySec = 0);
int Seq(LobbyState& st);
Problem ProblemOf(const ErrorMsg& m);
// Ends the session. forget = the stored token is useless from now on. leave = tell the server first.
void Fail(Step& s, Problem problem, bool forget, bool leave);
// Phase follows from the facts: what is left to upload, then the admission.
void Settle(LobbyState& st);
void SendHello(Step& s);
// `ready` is advisory: sent once per connection, when there is nothing left to wait for on our side.
void MaybeReady(Step& s);

// A client uploads exactly the hashes of the last `need`, in that order. A hash we never declared is skipped.
void QueueUploads(LobbyState& st, const std::vector<std::string>& need);
void StartUploads(Step& s);
// An error that belongs to the file in flight (its upload.begin seq, or a hash mismatch): true when it was handled.
bool HandleUploadError(Step& s, const ErrorMsg& m);

// One transition per server message type (Reduce in LobbySession.cpp dispatches to them).
void OnInfoReply(Step& s, const InfoReply& m);
void OnWelcome(Step& s, const Welcome& m);
void OnError(Step& s, const ErrorMsg& m);
void OnAdmission(Step& s, const AdmissionMsg& m);
void OnLobbyState(Step& s, const LobbyStateMsg& m);
void OnProgress(Step& s, const ProgressMsg& m);
void OnStarted(Step& s, const StartedMsg& m);
void OnLobbyFailed(Step& s, const FailedMsg& m);
void OnRoomStatus(Step& s, const RoomStatusMsg& m);
void OnSlotsOk(Step& s, const SlotsOkMsg& m);
void OnUploadReady(Step& s, const UploadReadyMsg& m);
void OnUploadDone(Step& s, const UploadDoneMsg& m);

} // namespace Archipelia::Lobby::Detail

#endif // __cplusplus
