# Accessible Studio contributor instructions

## Working with the maintainer

Start responses and progress updates with a meaningful Markdown heading for screen-reader navigation. Describe keyboard actions, focus and spoken feedback when explaining interface changes.

## Supported behavior

- Keep Audible Meter as one windowless mode toggled with Ctrl+I. While active, I controls automatic warnings and H, J, K and L request measurements. Pass these letters through in editable controls. Keep the meter free of separate Simple or Diagnostic modes, history, reports and warning-delay settings. Sound Doctor has its own reports.
- Preserve the Volume Console announcement of the final dB value for JAWS and NVDA. It follows arrow processing, coalesces repeats and cancels pending speech when focus leaves the control.
- Preserve the explicit choice between a ChatGPT plan and an API key for online analysis. A failed plan connection must stop the request. Bind follow-up history to the selected account.
- The CEF restart helper and experimental browser-dock changes were abandoned. Keep them out of source changes and packages. The supported WebView2 result windows are a separate feature. See [Abandoned experiments](ABANDONED-EXPERIMENTS.md).

## Building and verifying changes

Use [BUILDING.md](BUILDING.md) for toolchain requirements, the release build and the documentation commands. The regression executable compiles plugin code against mocked OBS interfaces. Record automated results separately from observations made with live OBS and JAWS, especially focus placement and the timing of speech.

Edit the English manual in [PROJECT_README.md](PROJECT_README.md), translated manuals and audio FAQs in [docs](docs/), then regenerate HTML. Keep the six supported languages in sync when keyboard behavior changes.

For versioned builds, check the DLL resource, plugin manifest, installer identity, shortcut review build ID, release script and hardening assertions together. Use [release notes](RELEASE-NOTES.md) from the branch being tested.

## Studio Mode test branch

Read the [Studio Mode development handoff](development/studio-mode.md) before continuing staging, transition announcements or JAWS rehearsal work.
