# Version 0.2 - release notes (draft)

Text for the GitHub release. Asset: `Cruis'n Windows.zip` = the contents of `pc/release CLEAN` (the three programs,
README.txt, LICENSES.txt). No ROMs, no texture packs.

---

## Cruis'n USA and Cruis'n World for Windows 0.2 (work in progress)

**New: Cruis'n World.** The second game of the board runs in the same program: all seven ROM revisions boot, 2.4 is the
one that was tested - every track and the whole world tour to the ending. It has its own start button in the launcher
and its own program (`Cruis'n World.exe`). You need your own `crusnwld.zip`. World has been tested far less than USA:
reports are welcome.

**Faster.** The main processor's program is now translated to x86 code (about 96 % of the instructions a race
executes); the interpreter stays as the reference. The OpenGL renderer shades only what is seen, which removes the
stutter at the initials screen and at the start of the next track.

**Texture packs.** The games' pictures can be exported while playing and an upscaled set drawn in their place: one
pack file per game (BC7), with mipmaps and anisotropic filtering, following car colours, fades and animated palettes.
No pack is included - a pack consists of the games' own pictures. `pc/docs/TEXTURES.md` describes the export and the
tools.

**Picture options (Video)**

- Full detail at any distance: the games' level of detail can be turned off (far cars; in World also the far road)
- Modern shadows also for the HUD's dithered panels
- Clean sky pictures (World), clean edges of car parts (wing mirrors), car parts sorted by depth - corrections of
  faults the cabinet has as well, each with its own switch
- Texture packs: a picture the export only saw without the key (World's trophy girl) no longer brings a black block
  with it; packs built before 7 October need a rebuild with `mkpack.py`
- Widescreen for World: sky and sea over the whole width, garage and tour map in 4:3
- Cruis'n USA: no smeared sky picture in the widescreen margins
- The Video page of the launcher is sorted into groups

**Other**

- ROM check: the zip must contain exactly the files of the chosen revision; the program says what is missing or wrong
  (a split or mixed set was the cause of a report of missing force feedback)
- Force feedback (Modern): the length of the one-off effects - impact, kerb, bump, collision, object, landing - can be
  set in milliseconds
- Real display resolution on scaled displays; one monitor list for launcher and game
- Every revision has its own calibrated CMOS save

**Known problems**

- Cruis'n World with Fanatec wheels: one report of no force feedback where Cruis'n USA has it; not reproduced
- World: landscape cut off in the widescreen margins on some tracks (Japan); a dark dot in Hawaii's sky
- Texture packs: a few small rectangles are not replaced (World 2, USA 6, Hawaii 6); single dark pixels can remain
  right at the outline of a wing mirror
- "Sort car parts by depth" is off by default: thin slivers at part edges, and cars cut by the near edge of the view
  are not covered
- Link play is still missing; a race is drawn at the arcade's rate (no 60 fps mode)
- More in `pc/docs/WORLD_STATUS.md`

---

## Checklist

- [ ] all three programs built from the tagged commit, copied to `pc/release CLEAN`
- [ ] both games started from a fresh copy of that folder (no ini, no nvram), OpenGL and Vulkan
- [ ] zip made from `pc/release CLEAN`
- [ ] branch merged to `main` and pushed, tag `v0.2.0`
- [ ] GitHub release with the text above and the zip
