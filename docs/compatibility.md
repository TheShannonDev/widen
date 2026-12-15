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
| Angry Birds | Rovio | Game | 8.0.1 | libAngryBirdsClassic | armeabi-v7a, x86 | Verified | Untested |  |  | Same engine as the other Rovio titles. First target. |
| Angry Birds Epic | Rovio | Game | 1.2.10 | libunity | armeabi, armeabi-v7a, x86 | Verified | Untested |  |  | Unity game: the native library is the Unity runtime. |
| Angry Birds Friends | Rovio | Game |  |  |  | Unchecked | Untested |  |  | Delisted Rovio title. |
| Angry Birds Go! | Rovio | Game | 1.13.7, 2.9.1 | libABK | armeabi-v7a, x86 | Verified | Untested |  |  | Two builds checked. |
| Angry Birds Rio | Rovio | Game | 2.6.13 | libAngryBirdsRio | armeabi-v7a, x86 | Verified | Untested |  |  | Imports more libm functions than the others. |
| Angry Birds Seasons | Rovio | Game | 6.6.2 | libAngryBirdsSeasonsFull | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Angry Birds Space | Rovio | Game | 2.2.14 | libAngryBirdsSpace | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Angry Birds Star Wars | Rovio | Game | 1.5.13 | libAngryBirdsStarWars | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Angry Birds Star Wars II | Rovio | Game | 1.9.25 | libAngryBirdsStarWarsII | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Angry Birds Stella | Rovio | Game | 1.1.5 | libPurple | armeabi-v7a, x86 | Verified | Untested |  |  | Delisted Rovio title. |
| Angry Birds Transformers | Rovio | Game |  |  |  | Unchecked | Untested |  |  | Delisted Rovio title. |
| Asphalt 6: Adrenaline | Gameloft | Game | 1.0.4 | libgenerator | armeabi, armeabi-v7a, x86 | Verified | Untested |  |  | Largest native library listed. |
| Asphalt 7 | Gameloft | Game |  |  |  | Unchecked | Untested |  |  | Same as Asphalt 6. |
| Bad Piggies | Rovio | Game |  |  |  | Unchecked | Untested |  |  | Delisted Rovio title, likely the same engine family. |
| Bloons TD 5 | Ninja Kiwi | Game | 1.0 | libnative | armeabi | Verified | Untested |  |  | ARMv5/v6 code (armeabi only). |
| Chaos Rings (first game) | Square Enix | Game |  | none found |  | Unchecked | Untested |  |  | The APK tested had no armeabi-v7a library. Needs a different APK. |
| Chaos Rings II | Square Enix | Game | 2.0.0 | libchaosrings2 | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Chaos Rings III | Square Enix | Game |  |  |  | Unchecked | Untested |  |  | Same series as the scanned entries. |
| Chaos Rings Omega | Square Enix | Game | 1.1.6 | libchaosringsomega_native | armeabi-v7a | Verified | Untested |  |  | Mostly Thumb code, almost no instructions the translator lacks. |
| ChuChu Rocket! | Sega | Game | 1.14 | libccrjnil | armeabi | Verified | Untested |  |  | ARMv5/v6 code (armeabi only). |
| Dead Space | Electronic Arts | Game | 1.2.0 | libDeadSpace | armeabi | Verified | Untested |  |  | Heavy VFP use, almost no NEON. |
| Deus Ex: The Fall | Square Enix | Game | 0.0.36 | libunity | armeabi-v7a, x86 | Verified | Untested |  |  | Unity game: the native library is the Unity runtime. |
| Douyin | ByteDance | App | 16.8.0 | libeffect | armeabi-v7a | Verified | Untested |  |  | Not a game; large app, 32-bit libraries only. |
| Dungeon Hunter 2 HD | Gameloft | Game | 1.0.2 | libDungeonHunter2 | armeabi, armeabi-v7a | Verified | Untested |  |  |  |
| Dungeon Hunter 3 | Gameloft | Game | 1.5.2c | libDH3 | armeabi-v7a | Verified | Untested |  |  | |
| Dungeon Hunter 4 | Gameloft | Game | 2.0.0f | libDungeonHunter4HD | armeabi-v7a, x86 | Verified | Untested |  |  | |
| Flappy Bird | .GEARS Studios | Game | 1.3 | libandengine | armeabi, armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Geometry Dash | RobTop Games | Game | 1.0 | libgame | armeabi | Verified | Untested |  |  | ARMv5/v6 code. Includes an advertising SDK and an unused debug binary; targets API 16 (needs the retarget option). |
| Hero of Sparta HD | Gameloft | Game | 1.1.4 | libheroofsparta | armeabi | Verified | Untested |  |  | Free edition. |
| Jade Empire | Aspyr | Game | 1.0.0 | libJadeEmpireCore | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Joe Danger | Hello Games | Game | 0.0.33 | libunity | armeabi-v7a, x86 | Verified | Untested |  |  | Unity game: the native library is the Unity runtime. |
| Let's Golf! 3 | Gameloft | Game | 3.0.8, 1.0.5 (carrier build) | libletsgolf, libgolf3 | armeabi-v7a | Verified | Untested |  |  | Two builds checked. |
| Mass Effect: Infiltrator | Electronic Arts | Game | 1.0.58 | libMassEffect | armeabi | Verified | Untested |  |  |  |
| Mikey Boots | Noodlecake | Game | 1.0 | libApplication | armeabi-v7a, x86 | Verified | Untested |  |  | Bundles iOS compatibility libraries (largest instruction mix of the set). |
| Modern Combat 3 | Gameloft | Game |  |  |  | Unchecked | Untested |  |  | Same as Asphalt 6. |
| Need for Speed: Hot Pursuit | Electronic Arts | Game | 1.0.64 | libnfshp | armeabi-v7a | Verified | Untested |  |  |  |
| NOVA (series) | Gameloft | Game |  |  |  | Unchecked | Untested |  |  | Same as Asphalt 6. Split into one row per game once checked. |
| Other Humble Mobile Bundle games | Various | Game |  |  |  | Unchecked | Untested |  |  | Press says many were never updated to 64-bit. Split once checked. |
| Rabbids (Lapins Cretins), original | Ubisoft | Game |  |  |  | Unchecked | Untested |  |  | Named by a user looking for old games that no longer run. |
| Rabbids Runner | Ubisoft | Game | 1.3.6 | libTwelve | armeabi-v7a | Verified | Untested |  |  | Largest library tested so far. |
| Ridiculous Fishing | Vlambeer | Game | 1.2.2.4hb | libverde | armeabi-v7a | Verified | Untested |  |  | Embeds iOS compatibility libraries. |
| The Amazing Spider-Man 2 | Gameloft | Game | 1.2.8d | libtasm2 | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Tomb Raider | Square Enix | Game | 1.0.42RC | libmain | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Tomb Raider II | Square Enix | Game | 1.0.50RC | libmain | armeabi-v7a, x86 | Verified | Untested |  |  |  |
| Wayward Souls | Noodlecake | Game | 1.32.3 | libApplication | armeabi | Verified | Untested |  |  | ARMv5/v6 code (armeabi only). |
| Zenonia | Gamevil | Game | 1.2.0 | libmerkava | armeabi | Verified | Untested |  |  | Mostly plain integer code, little floating point. |
| Zenonia 2 | Gamevil | Game | 1.0.0 (free demo) | libzenonia2 | armeabi | Verified | Untested |  |  | Same profile as Zenonia. |
| Zenonia 3 | Gamevil | Game | 1.0.2 | libgameDSO | armeabi | Verified | Untested |  |  |  |
| Zenonia 3, 4 and 5 | Gamevil | Game |  |  |  | Unchecked | Untested |  |  | Same series as the scanned entries. Split once checked. |

## A note on where APKs come from

Many copies of old games that circulate online are repacked, re-signed or modified (removed licence checks, "ultra graphics" mods, bundled installers or overlays). A re-signed copy cannot be vouched for by its original signature, and static checks (signer, permissions, embedded code) can only raise red flags, never prove an APK is clean. Test only copies you trust and, if possible, compare against a copy you dumped from a device you own.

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
| Untested | 49 |
