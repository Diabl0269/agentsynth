# Accounts, Trial and Quota

Signing in, the per-install device id that identifies an anonymous caller, and what the UI does when
a trial or a plan allowance runs out.

## Sign-in surface

The AI panel's account UI is `Source/UI/Assistant/AccountRow.h/.cpp` — a slim status row showing
"Sign in", "Signing in..." or the email plus "Sign out" — and
`Source/UI/Assistant/SignInDialog.h/.cpp`, the modal device-code flow, launched the same way
`SettingsWindow` is, with its content handed to
`juce::DialogWindow::LaunchOptions::content.setOwned(...)` rather than subclassing `DialogWindow`.

`AIChatComponent` owns an `AccountRow` member unconditionally. With no `AccountService` attached —
`setAccountService()` never called — the row is invisible and contributes zero height to `resized()`,
so every caller and test that never attaches one sees byte-identical layout.

### Rotation before use

`AccountService::completeSignIn()` is the one funnel through which both sign-in flows pass once a
fresh access/refresh token pair is in hand, and it holds the invariant: **persist the rotated
refresh token, and confirm the save succeeded, before exposing the access token or notifying
listeners.** Every sign-in and every refresh returns a *new* refresh token, and the auth service
revokes the whole token family if a consumed one reappears; a crash between "use" and "persist"
would leave a dead token in the keychain and silently sign the user out on the next launch. A failed
save publishes a SignedOut snapshot with an error rather than continuing.

### Expiry and refresh

The access token is a one-hour bearer that cannot be revoked; the refresh token rotates on every redemption and the
auth service revokes the whole family if a consumed one is presented again. So `AccountService` keeps the session alive
without ever redeeming a refresh token twice:

- **One entry point, `refreshAccessToken(rejectedToken)`, behind one mutex (single-flight).** The first caller redeems
  the stored refresh token, persists the rotated one, then publishes the new access token (the rotation-before-use rule
  above). A caller that was waiting on the mutex sees an access token newer than the one it was refused with and
  returns it without a second call. It blocks for one round trip: call it from a background thread, never the message
  thread. It returns `Refreshed`, `SessionEnded` (the server answered `invalid_grant`, nothing is stored, or the new
  token could not be saved: the service is SignedOut with "Your session ended. Sign in again...", the dead token is
  cleared and listeners hear an empty access token) or `Unavailable` (offline or any other answer: the session is
  kept and the next call tries again). A `signOut()` during the round trip wins; the result is dropped.
- **Before expiry:** the service records `expires_in` with every token pair and a 30 s timer calls `refreshIfDue()`,
  which queues a `refreshSession` job on the worker (only when the worker is idle, so it never displaces a sign-in
  or another action) once the token is within five minutes of expiry. `ensureFreshToken()` does the same check
  synchronously for a background caller. The clock is injectable (`setClockForTesting`).
- **On a 401:** `RemoteProvider` asks its `AuthRefresher` (set through `AIIntegrationService::setAuthRefresher`,
  wired by `AIChatComponent::setAccountService` to `refreshAccessToken`) for a new token and sends the request once
  more, buffered or streamed (a stream only when no byte arrived yet). A refresh that returns nothing, or a retry
  refused again, ends as an `Auth` error reading "Your session ended. Sign in again to keep using the AI." (a 401
  only when an account token was sent; a 403 keeps the generic text). Never a second retry.
- **Callers that start a request from the message thread** use `accessTokenForRequest()` (the current token, after
  queueing a refresh when it is near expiry) instead of `getAccessToken()`: the Account tab's requests, feedback
  sync, message ratings and history. `CloudHistorySource` takes a token provider function and reads it per call, not a
  copy made at construction. These detached calls have no retry of their own: an hour-old token the timer could not
  refresh (a sleeping laptop) fails once and the next call carries the new one.

Guard for the bug kind (session-expiry): `Tests/Account/AccountServiceRefreshTests.cpp` (a fake token server issuing
numbered pairs, a test clock, two parallel 401s making one refresh call, `invalid_grant` ending SignedOut with the
message, the provider retrying once).

### Where the refresh token lives per platform

macOS: the Keychain. Windows: the Windows Credential Manager (a generic credential named after the
same service string, kept per machine for the signed-in user), so sign-in survives a restart. Linux:
in memory only, so the user signs in again on each launch. All three sit behind `KeychainTokenStore`.

### Keychain access and permission prompts

macOS pins a Keychain item to the code signature of the build that created it, so a build signed
differently (every ad-hoc build, a different identity) can be asked for permission on each access.
`KeychainTokenStore` therefore touches the Keychain as little as it can: it reads the item once per
process and serves later `load()` calls from memory, skips a `save()` of an unchanged token, and
updates the one item in place instead of deleting and re-adding it (a refused delete used to leave
the old item behind, so the add failed as a duplicate and sign-in could not persist its token). A
save also moves the item to `kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly` (not copied to other devices by a backup
or iCloud Keychain); reads match on service and account only, so an older item stays readable. A
refused delete on sign-out falls back to blanking the stored value, which `load()` reads as signed
out. The data-protection Keychain would avoid prompts entirely but needs a provisioned entitlement
that ad-hoc and Apple Development builds do not have (`errSecMissingEntitlement`, -34018); stable
signing, `scripts/dev-sign-app.sh` locally and Developer ID for releases, is what stops the prompt
after the first Always Allow.

Local dev builds keep their own sign-in. A non-CI Apple build defines `AGENTSYNTH_DEV_KEYCHAIN` (root
`CMakeLists.txt`, same condition as `cmake/DevSign.cmake`) and uses the service
`<bundle id>.dev.refreshtoken` instead of the release app's `<bundle id>.refreshtoken`, so it never
reads the item the installed app created (whose access list does not trust the dev signature, which
raises the login-keychain password prompt at startup). The dev build asks you to sign in once of its
own. `KeychainTokenStore::defaultServiceName()` makes the choice. A launch with `--no-audio-device`
(or `AGENTSYNTH_NO_AUDIO_DEVICE`) or `--no-keychain` (or `AGENTSYNTH_NO_KEYCHAIN=1`) never touches
the keychain at all: `Main.cpp` calls `applyKeychainPolicyForLaunch()` before any `AccountService`
exists, which switches every store to memory (signed out on each such launch).

The test binary never touches the real item: `Tests/TestMain.cpp` calls
`KeychainTokenStore::useInMemoryStoreForProcess(true)`, so every default-constructed store (the one
each `MainComponent`'s `AccountService` builds, whose `attemptSilentSignIn()` reads the token at
startup) keeps its token in memory. `KeychainTokenStoreIsolationTests.cpp` fails if that switch is
missing. `KeychainTokenStore` tests use an explicit per-test service name, never the production one.

`completeSignIn()` also re-checks for cancellation before persisting. Without that check, a
`cancelSignIn()` or `signOut()` landing in the window between "the round trip completed" and "the
tokens are persisted and published" would be silently overwritten, signing the user back in a moment
after they asked not to be.

### Listeners on AccountService

`AccountService` publishes two signals, each a real multicast list: state changes
(`addStateListener` / `removeStateListener`) and access-token changes (`addAccessTokenListener` /
`removeAccessTokenListener`). Each `add...` returns an id the subscriber keeps and passes back to
remove itself; listeners run in registration order. Any number of subscribers may register.

`AIChatComponent::setAccountService(AccountService*)` registers the chat's two listeners: the state
listener calls `accountRow.refresh()` and `pushUsageToTitleBar()`, the token listener calls
`aiService.setAuthToken(token)`. `AISettingsTab` registers its own state listener while the Settings
window is open. `AccountRow` and `SignInDialog` never subscribe themselves.

- `AccountRow::refresh()` re-reads the snapshot for its own UI, then forwards to a currently-open
  `SignInDialog`, tracked via a non-owning `juce::Component::SafePointer<SignInDialog>` so a dialog
  closed by any path (its own Cancel button, auto-close on success, or the native title bar) never
  leaves a dangling pointer.
- `SignInDialog::refresh()` re-reads the snapshot for its own UI: the code, the status text, and the
  one-time auto-open of the verification URL.

Every listener lambda captures a `juce::Component::SafePointer`, not `this`, and its owner removes
the listener in its destructor. Both are needed: `AccountService::publishSnapshot()` and
`setAccessTokenFromWorker()` copy the listeners out *before* dispatching them via
`MessageManager::callAsync()`, so a notification already queued when a subscriber is destroyed (or
removed) still runs once; the `SafePointer` is what makes that safe.

This is why `MainComponent.h` declares `accountService` **before** `aiChatComponent`: members are
destroyed in reverse declaration order, so `aiChatComponent`, which owns those two callback slots,
is torn down first, while `accountService` is still alive to have them cleared.

`MainComponent::initialiseCommon()` calls `aiChatComponent.setAccountService(&accountService)`
**before** `accountService.attemptSilentSignIn()`, so the wiring is live for any state changes the
silent sign-in attempt produces. `accountService` is default-constructed with the production host
and `KeychainTokenStore`; on a machine with no stored refresh token that attempt is a fast, silent
no-op, which is why every `MainComponent`-constructing test runs at its normal speed.

## Account tab

Settings > Account (`Source/UI/Settings/AccountSettingsTab`), next to the AI tab; it exists only when the
window was given an `AccountService`. Signed out it shows one line and a Sign in button (the same
`launchSignInDialog` the AI panel's row uses). Signed in it shows the email, the plan line
(`planUsageText`, `Source/AI/AccountUsage.h`, "Pro · 458 of 500 left this month"), "Renews <date>" or, once the
subscription is set to stop, "Ends <date>" (`planPeriodLine`, from the snapshot's
`periodEndIso` / `cancelAtPeriodEnd`), Sign out, and:

- **Manage subscription** (Pro) opens a popover (`AccountFlowPanel`, a call-out growing out of the button) with
  "Change payment or see invoices" (opens `kBillingPortalUrl`) and "Cancel my subscription" (also the
  portal: it asks no question of its own, because the portal asks why in its own cancellation survey). Free shows **Upgrade to Pro**, the existing checkout link.
- **Delete account…** opens a confirmation that lists what is removed, then the leaving question, then
  `DELETE /v1/account` (`AuthClient::deleteAccount`). 204 signs out locally (stored tokens cleared like Sign out)
  and the tab says "Your account was deleted."; 409 `SUBSCRIPTION_ACTIVE` says to cancel first and offers Manage
  subscription; any other error shows the server's message, or a network line, with Try again.
- **The leaving question** (`LeavingSurveyPanel`, delete only: the portal has no survey for deletion): eight reason toggles, an optional comment (2000 characters),
  Skip and Continue. Continue sends `POST /v1/exit-survey` `{kind: "delete", reasons, comment?}`
  (`AuthClient::submitExitSurvey`), Skip sends nothing, and neither blocks leaving: a failed post is ignored. The answer
  is posted first (the token dies with the account), then the delete follows regardless. The server still accepts
  `kind: "cancel"` (older app builds send it).

Requests run through `AccountRequests` (a detached worker with a copied `AuthClient`, the result handed back on the
message thread), like the Feedback tab's sync. Each reads its token through `accessTokenForRequest()`; there is no
retry of its own on a 401, so a session that really ended shows "sign in again". Esc closes a panel and focus returns to its button.
The tab watches the snapshot with a 250 ms timer that runs only while it is showing, because the AI chat owns
`onStateChanged`; the same timer re-fetches the plan when the app returns to the foreground (so "Renews" turns
into "Ends" after a cancel in the browser portal), via the injectable `setForegroundCheckForTesting`. Tests: `Tests/UI/Settings/Account*Tests.cpp`, `LeavingSurveyPanelTests.cpp`,
`Tests/Account/AuthClient/AuthClientExitSurveyTests.cpp`.

## Device id and anonymous trial

`Source/Auth/DeviceIdStore.h/.cpp` generates a stable per-install identifier (`juce::Uuid`, dashed
string form) the first time it runs and persists it under the app's standard settings folder
(`userApplicationDataDirectory/<kSettingsFolderName>/device_id`, the same
`getSpecialLocation`/`kSettingsFolderName` convention `ThemeManager` and `SnippetManager` use), then
reuses it for the lifetime of the install. If the file is missing, empty, or its contents do not
look like a plausible id, a fresh one is generated and written rather than crashing or leaving the
id blank — a lost or corrupted id just makes the backend see this install as new, which is harmless.

**Not a secret.** Unlike the refresh token, which is held by `KeychainTokenStore` (Keychain on macOS, Credential Manager on Windows), the
device id grants no account access by itself; it is only a "this install" signal, so it is
deliberately stored in a plain file. Both `AccountService`, for `AuthClient`, and `RemoteProvider`
construct their own `DeviceIdStore` in their production constructors and read the same persisted
value; their test constructors take an explicit `deviceId` string instead, defaulting to empty with
the field or header omitted, so unit tests never touch the real per-install file.

Where it is sent:

- `AuthClient::requestDeviceCode()`, `pollDeviceToken()` and `refreshToken()` — a `device_id` form
  field alongside `client_id`, whenever non-empty.
- `RemoteProvider` — an `X-Device-Id` header on every `/v1/capability/*` request, sent whether or
  not `Authorization` is also set: an anonymous free-request-tier signal when there is no bearer
  token, an anti-abuse signal once there is one.

**Trial exhausted.** When the free trial is used up the capability endpoint answers
`402 {"error":{"code":"TRIAL_EXHAUSTED","message":"..."}}`, which `RemoteProvider`
[maps](remote-provider.md#error-kind-mapping) to `AIErrorKind::TrialExhausted` with the server's
message carried through unchanged. That response reaches `AIChatComponent` through the same path
every other provider error does, appended to the conversation as an assistant bubble, so it needs no
new UI surface. **Why no upgrade button here:** the caller is not signed in yet, so "upgrade" is not
the right verb. The server's message invites signing in to continue, and the `AccountRow` "Sign in"
affordance is already visible immediately above the chat whenever an `AccountService` is attached,
so opening `SignInDialog` is one click away without this path auto-launching it.

A service-wide `503 {"error":{"code":"SERVICE_CAPACITY_EXCEEDED","message":"..."}}` is handled the
same way but mapped to the distinct `AIErrorKind::ServiceCapacityExceeded`: it is a cap on the
service as a whole, unrelated to the caller's own trial or quota, and gets its own message rather
than being confused with either.

## Quota and the upgrade path

Once a caller is signed in, the backend answers `429 {"error":{"code":"QUOTA_EXCEEDED","message":"..."}}`
when the monthly request quota is exhausted, mapped to `AIErrorKind::Quota` with the server's
message carried through unchanged. Unlike `TrialExhausted`, this *is* the "you are signed in, you
are over your plan, upgrading raises it" moment, so `AIChatComponent` gives it a distinct treatment
instead of the flat error bubble every other kind gets:

- The assistant bubble carries the server's message verbatim, with no `"Error: "` prefix, the same
  as `TrialExhausted` and `ServiceCapacityExceeded`, plus an **"Upgrade to Pro"** button opening
  `synth::branding::kUpgradeUrl` (`Source/Branding.h`, a static checkout link) via the injected
  `urlOpener`, with the signed-in account's email appended as `?customer_email=` by
  `buildUpgradeUrl()` (`Source/AI/UpgradeUrl.h`), because the server activates Pro by matching the
  Polar customer's email to the account's. The bare link is used when no email is known. `AIChatComponent::setUrlOpenerForTesting()` swaps that for a non-browser-launching
  fake in tests.
- The button is carried on `MessageData::showUpgradeAction`, which is deliberately **not**
  reconstructed by the history-replay loop in `AIChatComponent`'s constructor: a New Chat or an app
  restart drops it along with the rest of that turn's transient UI state, the same way Cancel-button
  and spinner state never survive a reload.
- A `Quota` error also triggers `AccountService::refreshEntitlement()`, a fire-and-forget re-fetch of
  `GET /v1/entitlement` that updates the account's cached plan, limit and usage without touching
  sign-in state, so a user who upgrades mid-session and immediately retries sees their new plan
  reflected without restarting the app.

**The usage widget** (`UsageWidget`, `Source/UI/Assistant/AIChatComponent/UsageWidget.h/.cpp`) is the one place the pane shows
the usage count, at the right end of the title bar's usage slot. Signed out it is a "Sign in" pill with a dashed empty
ring (a click starts the sign-in); signed in with a known entitlement it is a 16 px pie, the used part in the accent
(tooltip "7 of 30 uses used this month, 23 left"); at the limit (30/30 Free, 500/500 Pro) it is a full pie in the theme
`error` colour. Signed in with the entitlement not yet fetched it stays hidden. Click or Return opens `UsageCard`
(a popover growing out of the widget): "N of T uses left", "X used so far. <Plan> plan, refills on <date>." (the first of
the month after the server's `usage.period_start`, held in `AccountSnapshot::usagePeriodStartIso`), what a song and a
reply cost, and on Free a "Get Pro: 500 a month" link to the upgrade page. Space is left to the transport, so the
widget takes Return and a click only. The pill cross-fades into the pie in 200 ms and the slice eases to its size
(`synth::ui::motionMs`, 80 ms under Reduce Motion). `AIChatComponent::pushUsageToTitleBar()` gives it the summary on every
account change, including the re-read after each reply or build. The plan card, the message list and the pane bottom show
no usage count.

Every surface that shows the usage count reads one model, `UsageSummary` (`Source/AI/UsageSummary.h`, built from a snapshot by `usageSummaryOf` in `Source/AI/AccountUsage.h`): the widget, its card and the Account tab take their numbers and words from it, so they cannot disagree (`AIChatComponentTest.EveryUsageSurfaceReadsTheSameModel` holds one snapshot to all of them and walks the pane for any second count).

`entitlementKnown` is false until the first successful fetch, and a fetch failure is non-fatal — it
mirrors how a failed `fetchMe()` leaves `email` empty rather than failing sign-in — so callers must
check it before trusting `plan`, `monthlyRequestLimit` or `requestsUsed` rather than treating a
default-constructed plan as "Free". `AccountService::completeSignIn()` populates it alongside
`fetchMe()`, and `refreshEntitlement()` updates it on demand.
`AuthClient::fetchEntitlement()` degrades to `requestsUsed = 0` rather than failing the whole parse
if a server does not send that field.
