Per-launch credential contract (real-audio SDK)
===============================================
The launcher can opt in using inherited process environment variables; no
credentials are passed on the command line or in the environment. If both
NCP_CONVERGENCE_MODE and NCP_CONVERGENCE_SESSION_FILE are absent, standalone
behavior remains unchanged, including its legacy cached ticket/key renewal.
MODE=disabled suppresses the relay and audio regardless of a stale file path
or legacy credentials. MODE=session requires SESSION_FILE to be a nonempty
absolute Unicode Windows path. A path without a mode, unknown mode, missing,
unreadable, corrupt, invalid or expired file disables voice with no legacy
fallback. SDK initialization still succeeds for these disabled/invalid modes.
Use the full variable names NCP_CONVERGENCE_MODE and
NCP_CONVERGENCE_SESSION_FILE (MODE and SESSION_FILE above are shorthand).

The file contains a single CurrentUser-scoped Windows DPAPI blob, with no
optional entropy. Decrypted plaintext is exactly 98 bytes: ASCII NCPVOICE
(8), format version 01 (1), encoded relay ticket (57: existing version,
account ID, big-endian expiry and signature), transport key (32). The SDK
checks structure and expiry; the relay verifies the ticket signature. The
launcher must publish the complete protected blob atomically to a unique
per-game file, using suitable user-only access controls. Same-user processes
are within DPAPI's trust boundary; this is not protection from malicious code
running as the same Windows account. The SDK reads once on the first credential check per DLL load (normally the
first real-audio SDK initialization, or an earlier test-only relay-connect
call), including across uninitialize/reinitialize, and retains that exact pair
for every reconnect. File changes are not picked
up until a DLL unload/reload or a new process. It never deletes the file.
The launcher must retain it through game exit, including delayed initialization
and possible DLL reload, and clean orphaned files only after expiry and after
confirming no live game can use them. Ticket expiry closes the active session
and prevents reconnect; renewal requires a new game process. Isolated mode
requires relay account authentication and rejects legacy unauthenticated relays.
This contract does not authenticate team or match membership. A launcher must
recognize a compatible DLL using an independently authenticated approved
release identity, not merely the environment or an untrusted capability claim.
Previously released DLLs must not be assumed to implement this contract.

Isolated Vivox SDK export stub
==============================

This directory builds vivoxsdk_x64.dll with the 35 static export names
listed in build\uev_imports.txt. It does not include the original SDK and does not
use Opus, WASAPI, Vivox services or UT4 APIs. Its test-only relay exports connect
only to 127.0.0.1 and must not be used for external networking.

In real-audio builds, voice colors use the explicit UT4 game mode to identify
free-for-all. Team Deathmatch uses DM-prefixed maps too, so the map name alone
is not enough to decide that a match is free-for-all. Duplicate map-load log
entries for the same map preserve the preceding mode and team classification.
The audio relay room is derived from the match server's address and port in the
UT4 travel log, not the locally generated Vivox session handle. Players must use
an updated client on both ends. If a match endpoint cannot be determined, the
bridge waits rather than routing voice into an unrelated room.

The first implementation is an isolated ABI surface test:
- vx_get_default_config3 supplies range-valid stub defaults and copies their
  byte prefix for short buffers; the complete original defaults are not mapped.
- vx_initialize3 requires a 0x218-byte readable buffer, checks the observed
  scalar ranges and paired pointers at +0x200/+0x208, and stores the context at
  +0x180 and notification callback at +0x190, not the logging slot at +0x188.
  The paired pointers are not otherwise used. Stub boundary acceptance and
  short-buffer rejection have not been verified against the original SDK.
  Notification runs synchronously after insertion and outside the queue lock.
  The stub rejects duplicate initialization with -1; original behavior is unknown.
- vx_issue_request3 accepts an optional pending-count output pointer; the legacy
  vx_issue_request export has the original one-argument ABI and does not accept a
  count pointer. Both reject null, wrong-kind and out-of-range requests before
  the initialization check, then create a kind-2 response with the submitted
  request at response +0x30. The stub calculates the vx_issue_request3 pending
  count at insertion, before notification; the original callback/dequeue ordering
  is not established. Unlike the observed original legacy vx_issue_request, the
  stub does not auto-initialize.
- vx_get_message dequeues messages and leaves the output unchanged when the
  queue is empty or the stub is uninitialized. vx_uninitialize returns 0x3F4
  when uninitialized. vx_destroy_message frees responses and attached requests.
  For mapped request types it frees the directly owned
  fields identified in vivox-abi-findings.txt, and for mapped responses it frees
  observed direct string fields and the stub's nested login allocation. Mapped
  event cleanup covers direct fields for subtypes 2, 20, 21, 26, 27, 28 and 41,
  plus the subtype-20 nested object's observed fields. Queued messages receive
  the same cleanup at shutdown. Accepted connector responses retain exact request
  pointer identity at +0x30. Subtype-41 nested +0x30 is not freed: its original
  sized-deallocation contract is unknown. Device ownership, other event fields,
  and allocator compatibility remain incomplete.
- Open question (not fixed, unlike the participant +0x38 case above): for
  media-stream-updated (subtype 20), vivox-abi-findings.txt describes the
  plugin handler as passing "non-null event +0x60" to a callback on one branch
  (when +0x48 == 7, or +0x48 == 1 with +0x38 == 0), but does not use the
  explicit "without a preceding null check" wording it uses for the participant
  +0x38 case. This stub's vx_stub_enqueue_event(20) currently leaves +0x60
  null. Whether that branch is reachable with a null +0x60 in the real plugin,
  and whether it would fault, is genuinely unresolved -- not confirmed safe,
  not confirmed unsafe. Do not assume either answer without further tracing;
  this is deliberately left undecided rather than guessed.
- By default all accepted SDK requests, including connector creation, return
  +0x1C = 1 and stub-specific error 0x7FFF0002 at +0x20, rather than pretending
  unimplemented operations succeeded. Device enumeration subtypes 87/88 instead
  use error 0x7FFF0001, with no device objects. Request submission still returns
  0 when a failure response is queued; that response owns the original request.
  The traced plugin can enter connector state 2 after synthetic connector success,
  and its teardown can wait indefinitely after a failed shutdown response. This
  conservative default avoids that particular synthetic-success transition; it
  does not prove that failure dispatch or teardown is safe. Neither error code nor
  failure path has been validated against the original SDK or plugin.
- Connector-shutdown (subtype 2) is an exception to the conservative default
  above: it always returns +0x1C = 0, unconditionally and regardless of
  STUB_SYNTHETIC_SUCCESS_RESPONSES. vivox-abi-findings.txt documents that the
  subtype-2 response handler (RVA 0x17810) only reads response +0x1C and the
  plugin's own state fields, never an SDK-populated response field, so this
  carries none of the +0x40-echo risk subtype 6 has. The findings also state
  that teardown repeatedly drains messages waiting for this response with "no
  timeout" in that loop, and that "missing or failing shutdown responses can
  leave this observed path waiting indefinitely" -- so failing it here would
  be strictly worse than the stub-specific-error policy is for other requests.
  Connector-create (subtype 1) still fails by design in the conservative
  default build, so the live plugin never reaches a state where it issues
  subtype 2 today; this change only de-risks a future step that lets
  connector-create succeed, by guaranteeing shutdown always completes first.
- STUB_CONNECTOR_CREATE_SUCCESS (default OFF; a separate option from
  STUB_SYNTHETIC_SUCCESS_RESPONSES) lets connector-create (subtype 1) report
  real success on its own, with everything else -- device enumeration policy,
  login (subtype 131), session-group create/add (subtypes 6/8) -- unchanged
  from the conservative default. vivox-abi-findings.txt documents the
  connector-create response handler (RVA 0x17700) only compares response +0x30
  (the original request, intact in this stub) against plugin state populated
  from that same request, so no fabricated field is required, unlike subtype
  6's +0x40 echo. This has been live-verified against the real UT4 plugin: a
  guarded manual playthrough reached the main menu and joined a match with
  connector-create issued exactly once and succeeding cleanly, no retry storm,
  and push-to-talk (subtype 61, connector_mute_local_mic) firing normally; that
  subtype's response is a documented no-op in the plugin's own dispatch table
  (RVAs 0x15624/0x155B4 route it straight to a bare return), so it carries no
  separate risk. Login (subtype 131) was observed to fire only after actually
  joining a match, not merely at the main menu, and still fails by design under
  this flag. Whether a failing subtype-131 response can cause a retry loop in
  the account-continuation path (RVA 0x1A5D0) is resolved by a direct reading:
  the failure path "clears both state fields [account +0xD0 and +0xA8]" before
  invoking continuation, and continuation only re-issues login "when account
  +0xD0 is 0 and +0xA8 is 2" -- clearing +0xA8 removes that condition, so a
  failing login response is self-terminating, not self-perpetuating. The live
  trace from this flag's own verification run independently confirms this:
  subtype 131 was issued exactly once, failed, and never repeated.
- STUB_LOGIN_SUCCESS (default OFF; requires STUB_CONNECTOR_CREATE_SUCCESS) lets
  anonymous-login (subtype 131) report real success on its own, with
  session-group create/add (subtypes 6/8) unchanged from the conservative
  default. vivox-abi-findings.txt documents the subtype-131 response handler
  (RVA 0x16BE0 -> 0x186D0) comparing response +0x30's own +0x78 string against
  plugin state populated from that same request, the same "plugin comparing
  its own data against itself" pattern as subtypes 1 and 2, so no fabricated
  field is required. This opened a genuinely new risk at design time: on
  success, "when +0xA8 and +0xD0 are both 2, continuation enters a separate
  later path that reaches group setup" -- i.e. the plugin can issue
  session-group-create (subtype 6) for the first time ever in this project,
  and that path's failure/retry behavior had not been read in enough detail
  to rule out a device-enumeration-style retry storm by static analysis
  alone. This risk is now resolved by live testing: an unattended
  CPU/retry-storm probe and a full 15-minute guarded manual playthrough (see
  the matching build-status.txt entries) both showed anonymous-login
  succeeding, followed by a single burst of session-group-create (subtype 6),
  session-add (subtype 8), connector_mute_local_mic (subtype 61), and
  transmit-all (subtype 14, sets the voice group's transmission mode to all
  channels right after group setup -- vivox-abi-findings.txt's "Transmit-all
  (14) and transmit-none (15)" paragraph) -- each firing exactly once and
  failing by the stub's existing generic default, with no retry and no crash
  observed afterward, including over a full real match playthrough. Subtype
  14's failure path only restores the previous transmission mode and calls an
  error callback with no request re-issue, the same safe shape as the other
  audio-control subtypes already documented below. Login-enabled builds also
  complete account logout (subtype 4) successfully. Without that paired
  lifecycle response, returning from one match leaves the plugin stuck in its
  logging-out state and all subsequent login/channel joins remain delayed. A
  successful logout also stops STUB_REAL_AUDIO so capture cannot remain joined
  to the previous relay room between matches.
- connector_mute_local_mic (subtype 61, push-to-talk) now always reports
  success, independent of every other flag above, including in the most
  conservative build. A live playthrough found that a PTT press immediately
  unwound the active match: the generic "request is not implemented" response
  this subtype previously fell through to trips the plugin's own failure path
  on the very first button press, not a benign retry. Per vivox-abi-findings.txt
  this response is dispatched straight to a bare return either way (the plugin
  never reads a payload field here), so unconditional success carries no
  additional risk over the already-safe not-implemented default it replaces.
- STUB_GROUP_CREATE_SUCCESS (default OFF; requires STUB_LOGIN_SUCCESS) lets
  session-group-create (subtype 6) report real success on its own, with
  session-add (subtype 8) deliberately left failing. vivox-abi-findings.txt's
  "Session-group creation and joining" section shows the plugin's own
  group-create request path (RVA 0x1AB41 -> 0x1B730) writes a generated
  string into both the request's own +0x58 field and the account's +0x120
  field before ever submitting the request, and the response handler
  (RVA 0x17BA0 -> 0x18B90) later compares response +0x40 against that same
  account +0x120 value. Since the stub already keeps the original request
  object at response+0x30, echoing request+0x58 into response+0x40 is
  literally returning data the plugin generated itself, not fabrication --
  the same technique the STUB_SYNTHETIC_SUCCESS_RESPONSES and relay-bridge
  code already use elsewhere in this file. A null request+0x58 (should not
  happen live, but is defensively handled) falls back to an empty-string
  allocation via duplicateString, because the comparison routine at
  RVA 0x1CF10 "immediately reads the first byte of its second argument" and
  would fault on a null value. This flag opens one genuinely new risk at
  design time: group reconciliation (RVA 0x19D80) can construct a subtype-9
  remove-session request when a session's own state pair is (+0x10==0,
  +0x14==1 or 2) per session reconciliation (RVA 0x192B0) -- a request type
  never yet seen live in this project, and only ever exercised so far with
  subtype 6 also failing (the already-tested, now live-verified-safe
  scenario). Making subtype 6 succeed while subtype 8 still fails is a
  materially different state combination. An unattended menu-level probe of
  this build (see build-status.txt) came back clean (CPU ratio 0.65, no
  crash, no runaway thread count) but -- consistent with the connector-only
  and login-only probes before it -- menu-level operation alone does not
  reach login, so it could not exercise subtype 6, 8, or 9 at all. This risk
  is now resolved by a full guarded manual playthrough with the user actually
  logging in and playing a match: subtype 6 succeeded live for the first time
  ever in this project, subtypes 8 and 14 each retried exactly once more than
  in the STUB_LOGIN_SUCCESS playthrough (twice total, ~5.4 seconds apart,
  then silence for the rest of the ~16-minute session) -- a new but bounded
  behavior, not a retry storm -- and subtype 9 never appeared at all. No new
  crash dumps and a verified-unchanged live DLL hash confirmed afterward.
- STUB_SESSION_ADD_SUCCESS (default OFF; requires STUB_GROUP_CREATE_SUCCESS)
  lets session-add (subtype 8) report real success on its own. Unlike subtype
  6, vivox-abi-findings.txt's session-add response handler (RVA 0x17A90 ->
  0x18110) has "no corresponding success-state update" on the non-failure
  branch -- the only branch it specially handles is response +0x1C == 1 with
  session state +0x10 == 2, which destroys the session; any other value just
  bypasses that branch. So success here needs no echoed/fabricated field at
  all, a lower-risk shape than subtype 6's +0x40 echo. It opens the same
  subtype-9 (remove-session) reconciliation risk already flagged on
  STUB_GROUP_CREATE_SUCCESS, since reconciliation triggers off session state
  (+0x10, +0x14), not this response directly, and +0x14 only ever advances
  from 1 to 2 via a later participant-added event (subtype 26) this stub does
  not synthesize. This is now live-verified: an unattended menu-level probe
  unexpectedly reached login, group-create, and session-add all succeeding in
  a single clean burst at the main menu (CPU ratio 0.878, no crash, no
  subtype 9), and a follow-up guarded manual playthrough (connector-create,
  login, group-create, session-add all succeeding; VIVOX_STUB_TRACE=1, user
  actually logged in and played) reproduced the same single clean burst
  (subtypes 1, 131, 6, 8 succeeding, subtype 14 failing once), followed by
  total silence -- no subtype 9 -- for the rest of the active-play period,
  ending in a clean subtype-2 (connector-shutdown) success when the user
  closed the game. The game exited with code 0 and no new crash dump; the
  user's game session hit a mid-match network timeout and a pre-existing,
  separate microphone device-ownership conflict around the same time, but
  neither is caused by this stub. See build-status.txt for the full trace
  and game-log analysis.
- STUB_TRANSMIT_ALL_SUCCESS (default OFF; requires STUB_SESSION_ADD_SUCCESS)
  lets transmit-all (subtype 14) report real success on its own. Per
  vivox-abi-findings.txt's "Transmit-all (14) and transmit-none (15)"
  section, the response handler's success subhandler reads ONLY response
  +0x1C; on zero it resets the group's own identity (+0x80) and sets its own
  mode (+0x184) -- writes into plugin-owned state found via the request, not
  reads of any response-provided field -- so success needs no echoed or
  fabricated field at all, the same low-risk shape as STUB_SESSION_ADD_SUCCESS.
  Crucially, the findings state BOTH the success and failure paths "clear the
  byte at group +0x290 and run group reconciliation" (RVA 0x19D80) -- the
  identical reconciliation function already exercised, with subtype 14
  actively firing and failing, across the STUB_SESSION_ADD_SUCCESS live
  playthrough. Making this response succeed instead of fail does not change
  which function runs afterward, only an internal mode value unrelated to the
  session-state fields reconciliation keys on, so this flag is expected to
  carry the same already-resolved subtype-9 risk profile. This is now
  live-verified: a guarded manual playthrough (user actually logged in and
  played a match, VIVOX_STUB_TRACE=1) showed the full chain succeeding in one
  clean burst at launch -- subtypes 1, 131, 6, 8, and now 14 all reporting
  status 0, the first time transmit-all has ever succeeded live in this
  project -- with subtype 9 never appearing. Mid-session the user reported a
  push-to-talk "connection crash," but the UE4 process was still running and
  responding (no crash dump), the Vivox trace showed zero new activity at
  that moment, and the UT4 game log instead showed unrelated network-
  replication warnings and a transient window destroy/recreate consistent
  with a killcam view. See build-status.txt for the full trace and log
  analysis.
- STUB_PARTICIPANT_ADDED_SUCCESS (default OFF; requires STUB_TRANSMIT_ALL_SUCCESS)
  queues a synthesized participant-added event (kind 3, subtype 26) right
  behind a real session-add (subtype 8) success response. Per
  vivox-abi-findings.txt, session state +0x14 only ever advances from 1
  (set during session-add's own request setup) to 2 via this event, when its
  +0x80 field is nonzero -- STUB_SESSION_ADD_SUCCESS alone can never reach
  that transition, since the session-add response handler itself "contains
  no corresponding success-state update." Unlike every other flag in this
  file, this synthesizes a brand-new unsolicited SDK event rather than
  completing an existing request/response round trip. Field choices are
  each tied to a specific finding: event +0x28 (group) and +0x30 (session)
  echo the session-add request's own +0x30 and +0x68 fields -- the same
  fields the test-only queueSyntheticContinuationEvents path already uses
  for this same subtype-8 case, and the findings confirm the session lookup
  this event triggers "compares its input with the stored string at session
  +0x158," itself "copie[d from] request +0x68" -- so this is the same
  "plugin comparing its own data against itself" class already used for
  every other echoed field in this file, not fabrication. If either lookup
  fails to match, the findings describe that path as simply "skipped," a
  safe no-op rather than a crash, so an imperfect key choice cannot be less
  safe than queuing no event at all. Event +0x38 (participant URI) is set to
  a short, non-null, "sip:"-prefixed placeholder: the URI parser "calls
  strstr on that pointer without a preceding null check," a confirmed crash
  for a null value, which createEvent()'s existing empty-string default
  already guarded against; this flag replaces that default with a
  recognized-prefix value instead. NOT YET LIVE-VERIFIED: the resulting
  vtable +0x58 callback and "account continuation RVA 0x1A5D0" call are new
  code paths this project has not yet exercised live, unlike the request/
  response completions every earlier flag enables. Requires its own
  automated probe and guarded manual playthrough before being trusted to the
  same standard as the flags above.
- STUB_REAL_AUDIO (default OFF; requires STUB_SESSION_ADD_SUCCESS) wires a
  real capture/encode/relay/decode/render path (stub_sdk::AudioBridge, in
  audio_bridge.h) into issue()'s production request handling, instead of
  only being reachable through the test-only vx_stub_relay_* exports. A
  dedicated worker starts on vx_initialize3 and maintains one relay connection
  independently of audio devices. A successful subtype-8 session-add enables
  match audio: the worker joins the match room and opens WasapiCapture,
  WasapiRender and an Opus encoder. Match departure, connector shutdown or
  logout disables audio without stopping the relay; vx_uninitialize stops the
  worker. Whether SDK initialization spans the entire real game session still
  needs live verification. Explicit UTDMGameMode matches use the free-for-all
  (yellow) route. Team modes retain team-scoped routing; PTT and player mute
  still apply. The relay server uses 127.0.0.1:52020 by default;
  VIVOX_RELAY_HOST and VIVOX_RELAY_PORT override the host and port. Setup
  failures are traced when VIVOX_STUB_TRACE=1; device failures do not close a
  healthy relay connection. See relay\README.txt for ticket and compatibility
  limitations. PTT/mute gating is implemented: subtype 61 (connector_mute_local_mic)'s
  request +0x38 (a 32-bit normalized bool) is read directly in issue() and
  forwarded to AudioBridge::set_muted(), which gates whether captured audio
  is encoded/sent (capture still drains so WASAPI/the accumulator never
  fall behind). When VIVOX_FORCE_OPEN_MIC=1 is set, the bridge deliberately
  ignores UT4's stale initial muted=true sync and remains unmuted; without
  that opt-in, subtype 61 retains its normal PTT behavior. The field's offset
  and the fact the response is fully ignored by the plugin were confirmed by
  direct disassembly of the installed plugin's own mute-setter function (plugin
  RVA 0x1B420, which constructs the request via the imported
  vx_req_connector_mute_local_mic_create and writes the bool at +0x38 right
  before calling vx_issue_request). See build-status.txt for the full
  disassembly trace, including the independent-confirmation sibling
  function for subtype 62 (connector_mute_local_speaker) found immediately
  afterward. Verified via a real-hardware, non-CTest manual test
  (stub_sdk/audio_bridge_test.cpp, its own stub_sdk\build-audio directory)
  that self-hosts an in-process relay server, confirms the bridge reaches
  and leaves an active state, and now also confirms set_muted()/muted()
  work and the pump loop stays healthy while muted; NOT YET exercised
  against the live UT4 install or a separately-run relay_server.exe. See
  build-status.txt for the full design rationale and verification trace,
  including a join-event-
  draining bug this test caught and fixed.
- Device enumeration subtypes 87/88 deliberately always fail, even under the
  opt-in synthetic-success build, and this is a verified safety requirement, not
  just unfinished work: vivox-abi-findings.txt states both render/capture device
  handlers check response +0x20 first and branch away from the enumeration loop
  when it is nonzero, but when +0x20 is zero (success), they "unconditionally
  dereference response +0x60" regardless of device count, and "a null +0x60, or
  null +0x08 string, would fault on this path." This stub has no modeled device
  list or +0x60 object, so a synthetic-success response for 87/88 would be a
  confirmed crash. Setting +0x20 to a nonzero stub-specific error code (rather
  than leaving it zero) is what keeps this path safe; do not add synthetic
  success for 87/88 without first modeling a valid +0x60 object and device array.
- Anonymous-login subtype 131 initializes the observed +0x50 pointer. Session-group
  create/add subtypes 6/8 and device enumeration subtypes 87/88 use their observed
  response sizes. These remain layout smoke cases, not functioning operations.
  Under the opt-in synthetic-success build, subtype-6 (session-group-create)
  responses also populate +0x40 with an owned empty string: vivox-abi-findings.txt
  documents the traced plugin's success handler (RVA 0x17BA0 -> 0x18B90) reading
  the first byte of response +0x40 unconditionally on the zero-status branch, so a
  null pointer there would fault. An empty string only prevents that fault; it is
  not expected to match the plugin's stored comparison value, so group-join
  reconciliation beyond the crash itself remains unverified.
- Audit note (2026-11-24): cross-checked every other response handler documented
  in vivox-abi-findings.txt (connector-create subtype 1 at RVA 0x17700, anonymous
  login subtype 131 at RVA 0x16BE0, session-group-add subtype 8 at RVA 0x17A90,
  account-logout subtype 4 at RVA 0x16C90, and subtype 136 at RVA 0x16C20) against
  this stub's synthetic-success behavior. In every one of those paths the fields
  the plugin dereferences through response +0x30 belong to the request object
  itself (e.g. request +0x38, +0x78, +0x30, +0x68), which the plugin populates
  before calling vx_issue_request3; this stub never clears or rewrites those
  fields, and response +0x30 is unconditionally set to the real request pointer
  for every subtype in issue(). No other handler was found to read an
  SDK-populated response field unconditionally on the success branch the way
  subtype 6 does at +0x40. This is not proof those handlers have no other
  requirements (ordering, event follow-up, exact string content are all still
  unverified) -- it only rules out this specific class of null-pointer crash
  for the handlers currently documented in vivox-abi-findings.txt.
- Audit note (2026-11-24, continued): cross-checked the remaining response
  handlers in vivox-abi-findings.txt not covered by the note above --
  "Audio control responses" (subtypes 23, 26, 27, 63, 64), "Other response
  dispatch" (subtypes 13, 14, 15, 18, 19, 61, 62, 114, 115), and "Device
  selection" (subtypes 89, 90). Conclusions:
    * Subtypes 18, 19, 61, 62, 114, 115 dispatch straight to a return
      instruction (RVA 0x155B1) per the findings; no field is read at all, so
      no crash risk exists regardless of response or request content.
    * Subtypes 63 and 64 only log the status and clear fixed plugin bytes;
      they never dereference any request/response field, so they carry no
      null-pointer risk either.
    * Subtype 23 reads request +0x38 as a plain 32-bit value (not a pointer)
      when a session is found; reading an uninitialized/zero 32-bit field
      cannot null-pointer-fault, so this is safe regardless of what the stub
      or caller put there.
    * Subtypes 26 and 27 (participant volume/mute) parse request +0x38 as a
      URI *pointer* to find the participant; findings state subtype 27 does
      this "without a null check" and this is not gated behind a success-only
      branch the way subtype 6's +0x40 is. However, +0x38 on these requests is
      never written by this stub (vx_req_session_set_participant_mute_for_me_create
      and vx_req_session_set_participant_volume_for_me_create only initialize
      the fixed +0x44 flag) -- by SDK contract the caller (the real plugin,
      mirroring its own internal reconciliation code) must write +0x38 itself
      between Create() and Issue(), the same way it supplies session-group
      -create's +0x58 group name. This stub's issue() never clears or
      overwrites that field and always threads the real request pointer
      through response +0x30, so it introduces no additional risk beyond what
      the original SDK would also face from the same caller omission; it is a
      caller contract, not a stub bug, and is not fixable by fabricating a
      value here.
    * Subtypes 13, 14, 15 (transmit session/all/none) read a session-identifier
      string that findings describe the *plugin itself* writing into the
      request object before issuing it (RVA 0x1B8E0 duplicates a plugin-side
      string into request +0x30) -- again caller(plugin)-supplied data this
      stub only needs to preserve, which it already does.
    * Subtypes 89/90 (device selection) are the strongest case found this pass:
      findings state the response handlers "unconditionally read request +0x28"
      regardless of status, and that this plugin-side object is written by the
      plugin's own reconciliation code (RVA 0x19720) before calling
      vx_issue_request3, with no null check in the handler if the plugin's own
      allocation there failed. This stub does not and cannot populate request
      +0x28 (it is plugin-internal, not mapped in this stub at all); if the
      real plugin's own allocation of that object fails, the crash is in the
      plugin's own code against any SDK, not introduced by this replacement.
    * All reviewed allocation sizes already match findings exactly (requests
      18/19/61/62/114/115/136, events, and 89/90's 0x38-vs-this-stub's-0x40,
      which is a safe oversized margin, not a mismatch bug).
  Net result: no new stub-introduced crash was found in these three sections;
  every unconditional dereference traced back to caller(plugin)-supplied data
  this stub already preserves rather than data this stub itself fabricates.
- Test coverage note: ownership_test.cpp's TestCase table previously covered
  24 of 26 imported request factories, omitting the two device-enumeration
  requests (subtypes 87/88, vx_req_aux_get_render_devices_create and
  vx_req_aux_get_capture_devices_create). Unlike every other mapped subtype,
  vivox-abi-findings.txt documents only their 0x30-byte constructor size and
  gives no destructor RVA or freed-field list for 87/88, so there is no
  evidence either confirming or ruling out that a real destructor frees
  additional fields. This stub's destroyRequest() falls through to
  default: break for 87/88 (frees nothing request-side, matching the fact
  that no factory populates any field on these requests). Added both
  subtypes to the test table with an empty requestFields list and the
  universal {0x28, 0x38} responseFields (the only fields the common response
  cleanup ever frees, since device enumeration always returns a failure
  response here and never populates its device-array fields). This pins the
  current, conservative, non-guessed behavior as a regression guard rather
  than asserting it matches the real SDK; completes factory coverage to
  26/26. All three CTest suites (default, synthetic, audio) still pass.
- Other imported request factories create kind-1 headers with observed subtypes;
  most payload sizes and defaults are not validated.
- Test-only exports vx_stub_enqueue_event, vx_stub_enqueued_count,
  vx_stub_attached_clean_count and vx_stub_owned_field_clean_count support queue
  and ownership probes. Synthetic event subtypes 2, 20, 21, 26, 27, 28, 33 and
  41 are supported. The media event sets +0x48 to 1 and hot-swap leaves +0x28
  at zero. These messages can trigger the configured notification, but are not
  dispatched through UT4. Participant events (26 add, 27 remove, 28 update) now
  always populate +0x38 with an owned empty string: vivox-abi-findings.txt
  states the add/remove/update handlers (RVA 0x15E80 and its reuse by the
  remove/update paths) pass +0x38 to the URI parser at RVA 0x10930, which calls
  strstr on it "without a preceding null check" -- an unconditional crash for a
  null value, not merely a suspected one, and reachable unconditionally since
  there is no status field gate for this read (unlike the subtype-6 response
  case above). An empty string only prevents the crash; the parser marks it an
  unrecognized prefix and stores an empty parsed value, which is not expected
  to match any real participant identifier, so add/remove/update semantics
  beyond the crash itself remain unverified. This fix applies unconditionally
  (not gated by STUB_SYNTHETIC_SUCCESS_RESPONSES), since vx_stub_enqueue_event
  is test-only instrumentation outside the normal request/response flow.
- vx_strdup uses the process allocator, and the DLL provides no third-party
  licensing or live-service authentication.
- Test-only vx_stub_relay_* exports connect/close the local relay session,
  join/leave channels, send opaque audio, tick the bridge, report errors/state,
  and enqueue synthetic join/leave responses. Successful responses have zero at
  +0x1C and +0x20; failures have the relay status at +0x1C and the stub-specific
  value 0x7FFF0100 + status at +0x20. Neither response layout nor status mapping
  is validated through plugin dispatch. vx_stub_relay_attach_request(request)
  lets a caller attach one real pending request (subtype 6, session-group
  create, for a join, or subtype 9, session-group remove-session, for a
  leave) ahead of a join/leave; vx_stub_relay_tick then
  consumes it (last one attached wins; any previously-unconsumed attached
  request is destroyed first) and sets the synthesized response's +0x30 to
  that request pointer for both subtypes, and, for a successful subtype-6
  join, additionally echoes the request's own +0x58 string into response
  +0x40 (vivox-abi-findings.txt: the plugin's RVA 0x18B90 compare against
  account +0x120 "was initialized from request +0x58", so echoing it back is
  the traced-correct content, not a guess). For subtype 9 (leave), findings
  trace the same unconditional-dereference shape through RVA 0x17C10 ->
  0x18210 (response +0x30 to request +0x38, then +0x30) on the response
  +0x1C == 0 branch, but document no equivalent +0x40 payload, so only +0x30
  is populated for that subtype; relay_bridge_test.cpp exercises both the
  subtype-6 and subtype-9 attach-then-dispatch paths end to end. Any request
  left attached but never consumed by a tick reply is freed by
  vx_stub_relay_close and vx_uninitialize so it cannot leak across
  shutdown/reinitialize; relay_bridge_test.cpp proves both of those cleanup
  paths run by attaching a request, never ticking a join/leave for it, and
  observing vx_stub_attached_clean_count() increment by one around each of
  vx_stub_relay_close and vx_uninitialize (the same counter already used for
  response-attached request cleanup). WARNING: if
  no request is attached before a join/leave, these synthetic subtype-6/9
  responses still leave +0x30 (request pointer) null, and a successful
  subtype-6 join still leaves +0x40 (channel string) null; vivox-abi-findings.txt
  documents that the traced plugin's session-group response handlers (RVA
  0x17BA0 -> 0x18B90) dereference both unconditionally on the success branch,
  so a real plugin would null-pointer-crash dispatching one of these responses
  in that no-request-attached case. vx_stub_relay_tick enqueues through the
  same queue vx_get_message drains, so these responses ARE visible to any
  attached real plugin. This path is test-only instrumentation for
  relay_bridge_test.cpp/stub_pipeline_test.cpp and must never be driven while a
  real Vivox plugin is attached unless vx_stub_relay_attach_request is used
  first for every join/leave. An asynchronous audio rejection makes
  tick return -1 with the relay status in vx_stub_relay_error, without an SDK
  response; subsequent ticks may process remaining events. A lost membership
  response due to allocation or enqueue failure closes the bridge. Incoming audio
  and departures are kept in an ordered 64-event FIFO exposed by
  vx_stub_relay_pop_media; they are not Vivox messages. relay_media_api.h defines
  the interface and result codes.
  A short buffer reports the required length without consuming the event; an empty
  queue leaves outputs unchanged. Each audio payload includes its relay sender ID.
  Successful channel changes, close, disconnect and protocol errors clear the FIFO.
  Overflow or invalid media closes the relay, clears queued events and reports an
  error. vx_stub_relay_media_generation changes whenever that happens. A serialized
  caller must compare it after each tick (including failures) and close, before
  draining or rendering, and reset its decoder/playout on change. It is a wrapping
  DLL-lifetime counter, not a thread synchronization primitive. Individual sender
  departures still require per-sender cleanup. There is no Opus decoder in this bridge;
  audio\stub_pipeline_test.cpp uses this interface with an external synthetic Opus
  pipeline. These controls use relay\Session and do not implement SDK authentication.

This is not a validated replacement SDK. It does not implement callback
signatures beyond the observed one-context argument, accepted-request semantics,
populated session/device objects, plugin events, text routing, audio capture,
playback, ownership for every field, or plugin teardown. The stub waits for
in-flight notification callbacks during shutdown and rejects callback-initiated
shutdown with -1; the original SDK's teardown behavior is not established.
Callbacks must return normally and must not wait for a separate thread performing
shutdown. Relay bridge operations and error storage are not thread-safe and must
be serialized with shutdown and reinitialization. Callers must stop all work,
close the relay and successfully uninitialize before unloading this DLL; DllMain
and SDK shutdown do not close the relay. The shutdown, login, group, and device
entries are layout smoke cases, not working voice chat. It must not be loaded by
UT4 or copied to the game installation.

For the default isolated build:

  cmake -S stub_sdk -B stub_sdk\build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
  cmake --build stub_sdk\build
  ctest --test-dir stub_sdk\build --output-on-failure

For isolated layout experiments only, a separate build can opt in to the old
synthetic-success responses for non-device requests, including connector creation,
with -DSTUB_SYNTHETIC_SUCCESS_RESPONSES=ON. The option is cached per build
directory; set it to OFF explicitly to restore the default. Neither mode is safe
for UT4.

A narrower, separately audited build opts in to only connector-create success,
leaving login and session-group requests unchanged, with
-DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_SYNTHETIC_SUCCESS_RESPONSES=OFF in its
own build directory (stub_sdk\build-connector). Unlike the synthetic-success
option above, this one has been live-verified against the real UT4 plugin (see
the STUB_CONNECTOR_CREATE_SUCCESS bullet earlier in this file) and is the
current basis for continued Phase 3 work; it is still experimental and should
only be swapped into the live install under the same guarded,
hash-verified-restore workflow used for every other live test in this project.

A further build adds login success on top, with -DSTUB_CONNECTOR_CREATE_SUCCESS=ON
-DSTUB_LOGIN_SUCCESS=ON -DSTUB_SYNTHETIC_SUCCESS_RESPONSES=OFF in its own build
directory (stub_sdk\build-login). Like STUB_CONNECTOR_CREATE_SUCCESS, this has now
been live-verified against the real UT4 plugin, including a full 15-minute guarded
manual playthrough that reached group setup (session-group-create/add, subtypes 6/8)
for the first time ever in this project with no retry storm and no crash (see the
STUB_LOGIN_SUCCESS bullet earlier in this file and the matching build-status.txt
entries for the full trace analysis). It is still experimental and should only be
swapped into the live install under the same guarded, hash-verified-restore workflow
used for every other live test in this project.

A further build adds session-group-create success on top, with
-DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_LOGIN_SUCCESS=ON
-DSTUB_GROUP_CREATE_SUCCESS=ON -DSTUB_SYNTHETIC_SUCCESS_RESPONSES=OFF in its own
build directory (stub_sdk\build-group). Session-add (subtype 8) is deliberately
left failing. See the STUB_GROUP_CREATE_SUCCESS bullet earlier in this file and
the matching build-status.txt entries for the audit rationale, the subtype-9
reconciliation risk this opened, and the guarded live playthrough that resolved
it. Like STUB_CONNECTOR_CREATE_SUCCESS and STUB_LOGIN_SUCCESS, this has now been
live-verified against the real UT4 plugin, including a full guarded manual
playthrough with the user actually logging in and playing a match; it is still
experimental and should only be swapped into the live install under the same
guarded, hash-verified-restore workflow used for every other live test in this
project.

A further build adds session-add success on top, with
-DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_LOGIN_SUCCESS=ON
-DSTUB_GROUP_CREATE_SUCCESS=ON -DSTUB_SESSION_ADD_SUCCESS=ON
-DSTUB_SYNTHETIC_SUCCESS_RESPONSES=OFF in its own build directory
(stub_sdk\build-session). See the STUB_SESSION_ADD_SUCCESS bullet earlier in
this file and the matching build-status.txt entries for the audit rationale
and both the automated-probe and guarded-playthrough results. Like the three
flags before it, this has now been live-verified against the real UT4
plugin, including a full guarded manual playthrough with the user actually
logging in and playing a match; it is still experimental and should only be
swapped into the live install under the same guarded, hash-verified-restore
workflow used for every other live test in this project.

A further build adds transmit-all success on top, with
-DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_LOGIN_SUCCESS=ON
-DSTUB_GROUP_CREATE_SUCCESS=ON -DSTUB_SESSION_ADD_SUCCESS=ON
-DSTUB_TRANSMIT_ALL_SUCCESS=ON -DSTUB_SYNTHETIC_SUCCESS_RESPONSES=OFF in its
own build directory (stub_sdk\build-transmit). See the
STUB_TRANSMIT_ALL_SUCCESS bullet earlier in this file and the matching
build-status.txt entries for the audit rationale and the guarded-playthrough
results. Like the four flags before it, this has now been live-verified
against the real UT4 plugin, including a full guarded manual playthrough with
the user actually logging in and playing a match; it is still experimental
and should only be swapped into the live install under the same guarded,
hash-verified-restore workflow used for every other live test in this
project.
Test-only relay-generated join/leave responses are a separate experimental path
and remain synthetic regardless of this option.

A further build adds the synthesized participant-added event on top, with
-DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_LOGIN_SUCCESS=ON
-DSTUB_GROUP_CREATE_SUCCESS=ON -DSTUB_SESSION_ADD_SUCCESS=ON
-DSTUB_TRANSMIT_ALL_SUCCESS=ON -DSTUB_PARTICIPANT_ADDED_SUCCESS=ON
-DSTUB_SYNTHETIC_SUCCESS_RESPONSES=OFF in its own build directory
(stub_sdk\build-participant). See the STUB_PARTICIPANT_ADDED_SUCCESS bullet
earlier in this file and the matching build-status.txt entries for the audit
rationale. The participant-added event has now been live-verified against the
real UT4 plugin: it was enqueued, dequeued and processed during an online match
without a crash. A real-audio build also emits participant-updated events for
the same local URI: one silent/current-user update immediately after join so
UT4 can create its baseline microphone indicator, followed by speaking/energy
transitions derived from captured microphone RMS level. The focused ABI test
checks subtype 28 fields +0x40, +0x44, +0x50, +0x58 and +0x90.

A further build adds the real audio bridge on top, with
-DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_LOGIN_SUCCESS=ON
-DSTUB_GROUP_CREATE_SUCCESS=ON -DSTUB_SESSION_ADD_SUCCESS=ON
-DSTUB_TRANSMIT_ALL_SUCCESS=ON -DSTUB_REAL_AUDIO=ON in its own build
directory (stub_sdk\build-audio). This also triggers a one-time FetchContent
build of Opus 1.5.2. See the STUB_REAL_AUDIO bullet earlier in this file and
the matching build-status.txt entries for the full design rationale and
verification trace. Unlike the flags above, this one is verified only via a
manual, real-hardware test (vivox_audio_bridge_test.exe, not part of CTest,
built only when STUB_REAL_AUDIO=ON) -- it has NOT been live-verified against
the actual UT4 install or a second real peer. PTT/mute gating (subtype 61)
is implemented and verified on the same real-hardware manual test.
The executables can also be run directly:

  stub_sdk\build\vivox_stub_test.exe stub_sdk\build\vivoxsdk_x64.dll
  stub_sdk\build\vivox_relay_bridge_test.exe stub_sdk\build\vivoxsdk_x64.dll
  stub_sdk\build\vivox_signature_test.exe stub_sdk\build\vivoxsdk_x64.dll
  stub_sdk\build\vivox_ownership_test.exe stub_sdk\build\vivoxsdk_x64.dll
  stub_sdk\build\vivox_config_test.exe stub_sdk\build\vivoxsdk_x64.dll
  stub_sdk\build\vivox_lifecycle_test.exe stub_sdk\build\vivoxsdk_x64.dll

  REM STUB_REAL_AUDIO=ON only, real hardware + sockets, not a CTest entry:
  stub_sdk\build-audio\vivox_audio_bridge_test.exe


Shutdown clears queued messages and submitted/dequeued counters. The test-only
cleanup counters are reset on initialization, not shutdown. Synthetic events and
bridge-generated responses do not reduce the count of submitted SDK requests.
The ownership test populates distinct vx_strdup strings in 24 mapped request
subtypes and checks the stub's cleanup counters after direct destruction,
response destruction and queued shutdown; it also checks that device-selection
request +0x28 is not freed. It tests each mapped direct event field separately
and together on dequeued synthetic events, and tests a synthetic media nested
object. It does not populate queued events before shutdown or test the hot-swap
nested object. AddressSanitizer tests cover invalid memory access, but the counters
are internal instrumentation, not independent leak detection. The lifecycle test
holds a callback open while another thread shuts down, tests rejection during
shutdown and checks callback-initiated shutdown and dequeue. These targeted tests
do not prove general leak freedom, plugin allocator compatibility, all concurrent
interleavings or compatibility with the SDK's teardown.

A no-load export-name test opens the locally built DLL with CreateFile only and
parses PE export names. It verifies all 35 plugin imports and selected test
controls; it does not verify ABI signatures or safely validate arbitrary PE files.

The smoke executable loads the DLL, verifies all 35 plugin imports, rejects null/short initialization and null dequeue inputs, rejects invalid request kind/subtype, checks uninitialized
request/dequeue behavior, initializes it, issues and destroys a connector request,
and checks all other imported request factory response statuses and an in-range
unsupported subtype, as well as synthetic account/media/text/participant/completion/hot-swap
event shapes. It also shuts down and does not load or modify the UT4 plugin.

The relay bridge executable starts an ephemeral loopback server, loads the DLL,
joins both sides, verifies exact opaque audio in both directions and checks ordered
incoming packets and sender departure. It checks sizing retries, invalid outputs,
overflow and queued-media clearing on leave. It does not decode Opus or load or
modify the UT4 plugin or process.
