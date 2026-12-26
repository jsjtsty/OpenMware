# Android and iOS

The apps contain no game data. See [launchers.md](launchers.md) for the launcher features.

* **Android shared library**. Put folders with `script.npk` and the other archives under `/storage/emulated/0/OpenMware`. In the library menu choose **Shared game library** and grant storage access. Games play from these folders in place. Put `keys.txt` in the game folder or at the library root. Keys edited in the launcher, saves, and logs are stored privately by the app.
* **Android import**. With **Add game**, pick the source folder and import or paste its keys. The importer copies the archives into the private library. To share a ZIP of the game's saves, use **Export saves** on its page.
* **iOS**: there is no Add button. With the Files app, put the game folder into *On My iPad/iPhone › OpenMware* (the app's Documents folder); the library lists every folder there that holds `script.npk`, and drops it again when the folder is gone (its saves are kept and come back with a folder of the same name). Keys are pasted on the game's page; a `keys.txt` inside the game folder, or one in the OpenMware folder for all games, is read automatically. The system folder picker is not used because with some re-signing tools it never hands the chosen folder to the app.

The command-line engine (`OpenMware GAME_DIR --keys FILE --data-dir DIR`) is what the Android activity and the macOS app run underneath; on iOS the same code runs in the app's process through libmware.

On Android, iOS, and macOS, open a game's menu and choose **View last run log** to read or copy the latest output.

The iOS package requires signing before installation. The default Android build uses the local debug signing key.

## Controls on a touch screen

The game's own scripts already contain the phone controls; the engine feeds them the touch state (`getTouchState`, `getTouchTime`, `isTouchMoving`, ...):

* **Tap**: click (SDL turns a tap into a left click): advance the text, press buttons, pick a choice.
* **Press and hold (about 0.5 s, finger not moving)**: open the system menu (the right-click menu on a PC); do the same to close it. The menu has skip, auto, backlog, save/load and config.
* **Two-finger tap** (a second finger touching while one is down): right click, which opens the system menu at once and closes it again.
* **Backlog**: drag down to see older lines or up to see newer lines. The standard Backlog coasts after a swipe. The third-route Backlog stops on release.
* **Android back button**: Esc (asks whether to quit).

Test without a device: `openmware-player ... --touch FRAME:X:Y:FRAMES` (repeatable, each one is its own finger) holds a finger at game position (X, Y) for FRAMES frames.

To test scrolling with Backlog open, use `--touch 100:500:160:31:500:460 --touch 240:500:455:31:500:245` and adjust the start frames as needed. The optional last two values specify the final position before release. At 60 Hz these drags move 10 and −7 game pixels per frame, giving vertical velocities of 0.60 and −0.42 pixels/ms. Check that the text follows each drag and that lifting and touching elsewhere causes no jump.
