# Pull Request

## Description
<!-- What does this change, and why? A few sentences is plenty. -->

## Related Issue
<!--
Please write "Addresses #123" rather than "Fixes #123" for an issue someone
else reported. "Fixes" closes it automatically on merge, and the reporter is the
one who can confirm the fix works on their panel.
-->
Addresses #

## Type of Change
<!-- Mark the relevant option with an "x" -->
- [ ] Bug fix (non-breaking change which fixes an issue)
- [ ] New feature (non-breaking change which adds functionality)
- [ ] Breaking change (fix or feature that would cause existing functionality to not work as expected)
- [ ] Documentation update
- [ ] Performance improvement
- [ ] Code refactoring

## Changes Made
<!-- List the changes you've made -->
-
-
-

## Checks
<!-- See "Before you open a PR" in .github/CONTRIBUTING.md. CI runs the builds and the ISR check on every PR, and the lint and unit tests on any PR that touches code. -->
- [ ] `pio run` builds for `esp32_4inch` and `esp32_7inch` (CI also builds the two `_r3` envs)
- [ ] `python tools/ui_lint.py --strict` passes
- [ ] `python tools/check_isr_placement.py -e <env>` passes, if I touched display or interrupt code
- [ ] `pio test -e native` passes (or I left it to CI because I have no host compiler)

## Testing
<!-- Describe the tests you ran to verify your changes -->

### Hardware Testing
<!-- Untested on a panel you don't own is fine; just say so. -->
- [ ] Tested on the 4-inch (GUITION JC4880P443C), chip revision: ____
- [ ] Tested on the 7-inch (GUITION JC1060P470C), board sticker V1 / V2 / V3: ____
- [ ] Not tested on hardware (docs or CI-only change)

### Functionality Testing
- [ ] Speaker discovery works
- [ ] Playback control works (play/pause/skip)
- [ ] Volume control works
- [ ] Album art loads correctly
- [ ] No crashes during normal use
- [ ] Tested for at least 30 minutes

### Edge Cases
- [ ] Source switching (music → radio → TV)
- [ ] Wi-Fi reconnection
- [ ] Rapid track skipping
- [ ] Memory leak check (monitored free heap)

## Serial Logs
<!--
Include relevant serial output showing your changes work.
Before sharing, remove private details such as Wi-Fi names, IP addresses,
room names, RINCON IDs, location coordinates and private URLs.
-->
```
Paste serial logs here
```

## Screenshots
<!-- If applicable. tools/screenshot.py grabs a real screenshot over serial from a dev build; see docs/SCREENSHOT.md -->

## Memory Impact
<!-- If you modified code that affects memory usage. `pio run` prints RAM and Flash usage at the end of a build. -->
- **Before**: RAM: X%, Flash: Y%
- **After**: RAM: X%, Flash: Y%
- **Change**: +/- X bytes

## Checklist
- [ ] My code follows the project's code style
- [ ] I have performed a self-review of my code
- [ ] I have commented my code, particularly in hard-to-understand areas
- [ ] I have made corresponding changes to the documentation
- [ ] My changes generate no new compiler warnings
- [ ] I have checked for memory leaks
- [ ] I have added CRITICAL comments for SDIO/mutex/memory-sensitive code
- [ ] I have verified no SDIO crashes occur with my changes

## Additional Notes
<!-- Any additional information that reviewers should know -->
