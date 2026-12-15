# Widen compatibility list

Which 32-bit-only Android apps run on 64-bit-only phones through Widen, and how well.
This page is the source of truth for results. Link it from the README:

```
See the [compatibility list](docs/compatibility.md).
```

Nothing here is distributed: no APKs, no libraries, no assets, no links to APK download sites. Titles are listed as plain text for identification only. Trademarks belong to their owners. Widen only works on copies you already own.

## Status categories

Same idea as emulator compatibility lists. Pick the highest status that is true for a full test session.

| Status | Meaning |
|---|---|
| Perfect | Everything works. Menus, gameplay, audio, input, saves, pause and resume. No crashes in a 30 minute session. |
| Playable | Can be played from start to finish. Small issues only (minor glitches, rare crash, small slowdowns). |
| Ingame | Reaches gameplay, but with major problems (missing graphics or audio, frequent crashes, unplayable speed). |
| Menu | Reaches the main menu or intro, but cannot start real gameplay. |
| Boots | The app opens and runs some code, then crashes or shows a black screen before the menu. |
| Loads | The bridge loads the native library and starts it, but it stops early (missing import, unsupported instruction). |
| Nothing | Does not load at all (loader error, unsupported library, or the patcher refuses the APK). |
| Untested | Nobody has tested it with Widen yet. |

Extra stage used before any of the above: **Install**. The patched APK must install on the device. If it does not, the status is Nothing and the reason goes in Notes. Android 14 and newer refuse apps that target an old API level; note whether the retarget option (`--target-sdk`) was needed.

## How to test a game

1. Confirm it is 32-bit only (see the ABI check below).
2. Run the Widen patcher on your own APK and install the result.
3. Play with this checklist and record the highest stage reached:
   - Installs and opens
   - Reaches main menu
   - Starts a level or session
   - Touch input works (including multitouch if the game uses it)
   - Graphics look right (no missing textures, no black or garbled surfaces)
   - Audio and music play
   - Pause and resume (home button, then back)
   - Rotate the screen if the game allows it
   - Save and restore progress after closing the app
   - 30 minutes without a crash
4. Note the device, Android version and Widen version.
5. For failures, add the first missing import or unsupported instruction reported by the log (a short line, not the whole log).

## ABI check

Shows which native ABIs an APK contains. Replace the file name:

```
unzip -l game.apk | grep -oE 'lib/[a-z0-9_-]+/' | sort -u
```

- Has `armeabi-v7a` and no `arm64-v8a`: 32-bit only. This list is for these.
- Has `arm64-v8a`: already works on 64-bit phones, no need for Widen.
- No `lib/` folder: pure Java app, already works on 64-bit phones.

## How to add or update an entry

Open a pull request that edits the table below. Include: title, APK version, ABI check output, Widen version, device, status, notes. Do not attach or link to APK files.

---

## Compatibility table

One table for everything, sorted by title. **ABI check** says how sure we are that the app is 32-bit only:

- **Verified**: APK opened, `armeabi-v7a` present, no `arm64-v8a`.
- **Scan only**: our instruction scanner found an `armeabi-v7a` library, but the ABI check above was not run on the exact APK.
- **Unchecked**: candidate from articles or forums. Run the ABI check on a copy you own before testing.

Programs (non-game apps) go in the same table with Type set to `App`. Apps that depend on Google Play Services, online login or signature checks may not work even if the native code runs, because the patched APK has a different signature.

| Title | Publisher | Type | APK version | Main native lib | ABIs in APK | ABI check | Widen status | Widen version | Device | Notes |
|---|---|---|---|---|---|---|---|---|---|---|
| Angry Birds | Rovio | Game | 8.0.1 | libAngryBirdsClassic | armeabi-v7a, x86 | Verified | Untested | | | Same engine as the other Rovio titles. First target. |
| Angry Birds Epic | Rovio | Game |  |  |  | Unchecked | Untested | | | Delisted Rovio title. |
| Angry Birds Friends | Rovio | Game |  |  |  | Unchecked | Untested | | | Delisted Rovio title. |
| Angry Birds Go! | Rovio | Game |  |  |  | Unchecked | Untested | | | Delisted Rovio title. |
| Angry Birds Rio | Rovio | Game | 2.6.13 | libAngryBirdsRio | armeabi-v7a, x86 | Verified | Untested | | | Imports more libm functions than the others. |
| Angry Birds Seasons | Rovio | Game | 6.6.2 | libAngryBirdsSeasonsFull | armeabi-v7a, x86 | Verified | Untested | | |  |
| Angry Birds Space | Rovio | Game | 2.2.14 | libAngryBirdsSpace | armeabi-v7a, x86 | Verified | Untested | | |  |
| Angry Birds Star Wars | Rovio | Game | 1.5.13 | libAngryBirdsStarWars | armeabi-v7a, x86 | Verified | Untested | | |  |
| Angry Birds Star Wars II | Rovio | Game | 1.9.25 | libAngryBirdsStarWarsII | armeabi-v7a, x86 | Verified | Untested | | |  |
| Angry Birds Stella | Rovio | Game |  |  |  | Unchecked | Untested | | | Delisted Rovio title. |
| Angry Birds Transformers | Rovio | Game |  |  |  | Unchecked | Untested | | | Delisted Rovio title. |
| Asphalt 6 | Gameloft | Game |  |  |  | Unchecked | Untested | | | Old Gameloft titles often never got a 64-bit update. |
| Asphalt 7 | Gameloft | Game |  |  |  | Unchecked | Untested | | | Same as Asphalt 6. |
| Bad Piggies | Rovio | Game |  |  |  | Unchecked | Untested | | | Delisted Rovio title, likely the same engine family. |
| Chaos Rings (first game) | Square Enix | Game |  | none found |  | Unchecked | Untested | | | The APK tested had no armeabi-v7a library. Needs a different APK. |
| Chaos Rings II | Square Enix | Game |  | libchaosrings2 | armeabi-v7a | Scan only | Untested | | |  |
| Chaos Rings III | Square Enix | Game |  |  |  | Unchecked | Untested | | | Same series as the scanned entries. |
| Dead Space | Electronic Arts | Game |  | libDeadSpace | armeabi-v7a | Scan only | Untested | | | Heavy VFP use, almost no NEON. |
| Dungeon Hunter 3 | Gameloft | Game |  |  |  | Unchecked | Untested | | | Same as Asphalt 6. |
| Dungeon Hunter 4 | Gameloft | Game |  |  |  | Unchecked | Untested | | | Same as Asphalt 6. |
| Flappy Bird | .GEARS Studios | Game |  | libandengine | armeabi-v7a | Scan only | Untested | | |  |
| Mass Effect: Infiltrator | Electronic Arts | Game |  | libMassEffect | armeabi-v7a | Scan only | Untested | | |  |
| Modern Combat 3 | Gameloft | Game |  |  |  | Unchecked | Untested | | | Same as Asphalt 6. |
| NOVA (series) | Gameloft | Game |  |  |  | Unchecked | Untested | | | Same as Asphalt 6. Split into one row per game once checked. |
| Rabbids (Lapins Cretins), original | Ubisoft | Game |  |  |  | Unchecked | Untested | | | Named by a user looking for old games that no longer run. |
| Rabbids Runner | Ubisoft | Game |  | libTwelve | armeabi-v7a | Scan only | Untested | | | Largest library tested so far. |
| Ridiculous Fishing | Vlambeer | Game |  | libverde | armeabi-v7a | Scan only | Untested | | | Embeds iOS compatibility libraries. |
| Zenonia | Gamevil | Game |  | libmerkava | armeabi-v7a | Scan only | Untested | | | Mostly plain integer code, little floating point. |
| Zenonia 2 | Gamevil | Game |  | libzenonia2 | armeabi-v7a | Scan only | Untested | | | Same profile as Zenonia. |
| Zenonia 3, 4 and 5 | Gamevil | Game |  |  |  | Unchecked | Untested | | | Same series as the scanned entries. Split once checked. |
| Other Humble Mobile Bundle games | Various | Game |  |  |  | Unchecked | Untested | | | Press says many were never updated to 64-bit. Split once checked. |

## Reference devices

Tested devices are listed per entry. First reference device: Samsung Galaxy S26 (SM-S942B, Android 17, arm64-v8a only).

## Summary (update by hand until we generate it)

| Status | Count |
|---|---|
| Perfect | 0 |
| Playable | 0 |
| Ingame | 0 |
| Menu | 0 |
| Boots | 0 |
| Loads | 0 |
| Nothing | 0 |
| Untested | 31 |
