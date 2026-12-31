# Meo GUI counter

Run `meo run` here on Windows or macOS. On Linux run `./gui.sh run`.
The Linux launcher sets the SDL library directory for the child only.
It uses Meo on PATH or the absolute compiler path in MEO.

Edit the layout method in src/<project name>/main.meo. Click Add or press
Space with no focus to increment. Tab and Shift+Tab move between enabled
buttons. Space or Enter activates the focused button. Escape or closing
the window ends the session. Use `meo run -- --demo` for one frame.
On Linux substitute `./gui.sh` for `meo` when launching or debugging.

Keep the vendor folder, gui.lock and LICENSE together. Use the matching
Meo GUI kit with Python 3.9+ from the project root. Replace KIT.pyz
below with the path to that kit.

    python KIT.pyz restore
    python KIT.pyz deploy "../Counter release"

Restore checks the pinned files and replaces missing runtime copies
in the release and debug directories on Windows and macOS. Deploy
builds the release and creates a fresh folder with its required libraries
and notices. On Linux launch the deployed app through start.sh. Keep
the notices with the app. For upgrades, create a new project in a
separate parent folder and port your source. This example uses the
built-in bitmap font. It demonstrates the external desktop GUI packages.
