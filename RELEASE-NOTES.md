# Accessible Studio 2.1 Studio Mode test build 1

This prerelease targets 64-bit OBS Studio 33.x on Windows. Close OBS and run AccessibleStudio-2.1.0-beta.1-Setup.exe. Setup updates the existing plugin installation. To return to the stable version, close OBS and run the 2.0.1 installer.

## Rehearse with two scenes

1. Leave streaming and recording stopped. Set a scene named Host as the current output, then enable Studio Mode. Listen for both scene names.
2. Stage Guest with its Alt+number shortcut. Check Alt+F2. Program should still be Host and Preview should be Guest. Repeat using the native Scenes list.
3. Trigger the OBS Transition command. The suggested key is Alt+F9. Check the shortcut editor if an existing binding or conflict changes the assignment. The plugin should announce Program and Preview after the transition and leave focus where it was.
4. Repeat with a fade, a cut, and preview swapping both on and off. Check transitions initiated from the OBS button as well as the hotkey.
5. Turn Studio Mode off. Numbered scene shortcuts should once again change the output immediately.

The Studio Mode event review also corrected recording pause/resume and virtual camera announcements to match the OBS 33 event identifiers. Changing the transition duration should no longer announce a recording resume.

Canvas analysis captures Program. Shared audio and source settings can affect Program during staging. The displayed duration is the configured transition duration. This test build is unsigned. Live OBS and JAWS validation remains part of the rehearsal.
