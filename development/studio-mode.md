# Studio Mode development handoff

The 2.1 beta adds an offline keyboard workflow for preparing a shot while another scene is on Program. The baseline for a rehearsal is commit `551f58e` on `test/2.1-studio-mode`, based on version 2.0.1. The installer built from that commit identifies itself as `2.1.0-beta.1`.

## Design decisions

- **Stage by number.** Alt+1 through Alt+0 address the first ten scenes. In Studio Mode the command calls the dedicated OBS Preview setter. This preserves Program until the operator chooses Transition. In ordinary mode the same shortcut selects the output scene. See [scene navigation](../src/focus_navigation.cpp).
- **Use OBS's Transition command.** The suggested Alt+F9 binding goes through shortcut conflict review and preserves existing assignments. Listening to frontend events also covers transitions initiated from OBS controls. This keeps keyboard and mouse operation consistent.
- **Speak the state OBS reports.** A transition can swap Preview and Program. Read back their actual names after completion, coalesce rapid Preview changes and leave keyboard focus in place. Alt+F2 provides an on-demand check of both roles, the selected transition and its configured duration. Scene overrides and quick transitions may use a different duration. See [frontend announcements](../src/accessibility_alerts.cpp).
- **Distinguish scene identity from image inspection.** Canvas analysis reads the main output and labels its Studio Mode results as Program. Describing the staged picture would require capturing Preview explicitly. Shared sources and their audio controls can still affect Program during staging. See [canvas capture](../src/canvas_openai.cpp).

## Validation and next session

The beta build passed 91 automated checks, source hardening, documentation validation and installer compilation. The staging regression in [reliability tests](../tests/reliability_tests.cpp) checks the selected role in each mode and the order of the spoken scene names. Live OBS 33 and JAWS validation remains pending.

Follow the [two-scene rehearsal](../RELEASE-NOTES.md) before tuning announcement timing or choosing a different default chord. Record the OBS and JAWS versions, trigger used, swap setting, exact speech and final focus. In particular, check whether rapid selection queues stale names, whether a fade announces completion twice, and whether a pre-existing Transition binding survives the upgrade. These are rehearsal questions, not confirmed defects.

Use [BUILDING.md](../BUILDING.md) to reproduce the installer from a checkout. The six [user guides](../docs/) describe the operator workflow.
