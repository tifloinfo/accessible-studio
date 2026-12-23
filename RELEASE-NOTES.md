# Accessible Studio 2.0.1

This release adds Sign in with ChatGPT as an alternative to an OpenAI API key. It targets 64-bit Windows 10/11 and OBS Studio 33.x; earlier and later OBS major versions are not supported.

## ChatGPT subscription authentication

- Adds **Sign in with ChatGPT** for eligible ChatGPT Plus and Pro subscribers. The existing OpenAI API-key option remains available and unchanged.
- Supports connecting and managing multiple ChatGPT accounts, choosing a model, refreshing sessions, and revoking a connection.
- Protects locally stored ChatGPT credentials with Windows Data Protection and uses browser-based OAuth with PKCE, state, nonce, and signed-token validation.
- Sends ChatGPT-plan requests as streamed Responses API requests with storage disabled. Canvas Description and Visual Checker continue to preserve their local result history.
- Adds localized menu text and updated user manuals for the new authentication choice in English, German, Spanish, French, Russian, and Ukrainian.

## Maintenance fixes

- Canvas follow-ups check the selected account. Fit quality checks run independently of the open conversation.
- Selecting a ChatGPT plan requires that connection to succeed. Failed sign-in preserves the previous account selection.
- Online operations offer cancellation and have overall time limits.
- Settings saves restore earlier values on failure. Sound Doctor tracks the filters it added across undo and redo. Audible Meter respects fractional correction limits and reports stop-list save failures.
- Setup checks that OBS is closed again after installing prerequisites. The build uses a checked-in dependency lockfile and packages the manifest and translations directly from the source tree.

## OBS Studio 33 migration

- Uses the OBS 33 boolean audio-monitoring API and keeps monitoring independent from output muting.
- Uses the OBS application-configuration API instead of the deprecated global-configuration alias.
- Reports the OBS 33 module ABI and includes OBS 33 plugin metadata.
- Installs the DLL in the OBS 33 third-party plugin layout. An upgrade removes the version 1 DLL from its legacy `bin\64bit` location while preserving Accessible Studio settings, shortcuts, and the stored API key.
- Disables the experimental compatibility-analysis workflow. Accessible Studio 2.0 loads only in OBS Studio 33.x.

## Changes

- The Accessible Volume Console announces the final dB value after Up or Down, including at the limits. Rapid adjustments use the latest pending value, and moving focus away cancels pending speech.
- Console focus is preserved more reliably when sources change. Restarting Audible Meter retains the open console and selected source. Its letter commands respect editable and embedded-browser controls.
- Audio meter callbacks start only after initialization. Sound Doctor corrects RMS measurements for fader gain, avoids adding compressors when a compressor or limiter already exists, and places new processing in the intended order.
- The shortcut editor detects changes to profiles, scenes, commands, and assignments before saving. Output shortcut persistence resolves a live output reference.
- Fit-to-canvas recovery checks that the scene and transforms remain unchanged before restoring them and centering. It no longer invokes general Undo after an online check. The quality check is skipped in Studio Mode, where Preview and Program can differ.
- WebView2 result actions are queued safely outside callbacks. Outdated actions and duplicate Sound Doctor application are guarded.
- Incomplete online responses are rejected. A redundant second Visual Checker action audit has been removed.
- Installation checks prerequisites before removing a legacy installation. Uninstalling requires OBS to close. The abandoned CEF restart experiment is excluded, and obsolete experiment files are removed during upgrade.
- User guides and audio FAQs have been rewritten in English, German, Spanish, French, Russian, and Ukrainian. HTML manuals include linked contents, clearer headings, and improved reading layout. Measurement announcements are available in all six languages.

## Install or upgrade

Close OBS and run **AccessibleStudio-2.0.1-Setup.exe**. Clean installation and in-place upgrades from Accessible Studio 1.x are supported. Upgrades preserve Accessible Studio settings, shortcuts, the stored API key, and connected ChatGPT accounts. Migration from the separate Accessible OBS Studio 1.0 product removes that older plugin's settings, shortcuts, cache, and key after the installer notice; unrelated OBS content is preserved.

The installer includes the updated manuals. Open them from Tools > Accessible Studio > Open User Manual. The separate DLL asset is supplied for manual deployment; the installer is recommended for ordinary upgrades. SHA256SUMS.txt identifies both assets.

## Known limitations

- JAWS may announce the old slider number before the plugin's correct value with “dB.” The volume itself changes correctly. In user testing, Insert+3 followed by the arrow eliminated the stale announcement, isolating it to JAWS keyboard handling. The issue is being referred to Vispero. Explicit final-value feedback remains enabled for JAWS and NVDA.
- ChatGPT subscription authentication is available only when the signed-in account and plan are eligible for third-party application access. API billing and ChatGPT subscriptions remain separate authentication choices.
- Independent fluent-speaker review of the rewritten translations remains useful.
- The installer and DLL are unsigned.

## Validation

Release packaging rebuilds the DLL and regression executable with MSVC warnings treated as errors, runs the executable regression suite and source hardening checks, verifies all 12 HTML documents and 193 local links/anchors, and compiles the multilingual installer. Regression tests use mocked OBS interfaces and Qt's offscreen platform; they do not simulate screen readers. Live ChatGPT sign-in, inference, installation into OBS, and JAWS speech testing were not performed for this build.
