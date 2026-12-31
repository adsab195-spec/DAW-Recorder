# DAW Recorder
Tiny screen recorder + "Recorder Send" plugin (VST3, AU) for the DAW master track.

## Install
Run the installer from Releases (ffmpeg and the plugin are included), rescan plugins,
put Recorder Send last on the master, open DAW Recorder and press Record.

**Select window / area**: hover to auto-detect a window and click, or drag a rectangle.
Primary display only. The area stays fixed if the window moves.

macOS: the app is not notarized (right-click > Open) and needs Screen Recording permission.
If audio and video drift apart, adjust the "ms sync" slider (higher = audio plays earlier).

Records the primary display on macOS and the whole desktop on Windows.
Uses JUCE (AGPLv3 or commercial license).

The installers include GPL builds of ffmpeg; follow the GPL if you share them.
