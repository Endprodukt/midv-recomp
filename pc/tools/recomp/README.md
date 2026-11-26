# The recompilation of the game programs

The programs of both processors are recompiled from the ROMs: the main CPU (TMS320C31) and the DCS sound board's
ADSP-2105. It works like the Namco System 22 recompilations: the code is read from the ROM sets, written as C++ and
compiled when the package is built, and the package brings the result. A game loads it when it starts.

The repository holds no game code. The package does: the `modules` folder is the games' programs in recompiled form.
The ROM sets themselves (graphics, sound, data) are not in it; players bring them.

## For players

1. Choose `crusnusa.zip` / `crusnwld.zip` / `offroadc.zip` in the launcher, as always. MAME sets work merged, non-merged or split. The
   program runs Cruis'n USA 4.5, Cruis'n World 2.4 or 2.5 (the launcher's choice) and Off Road Challenge 1.63.
2. The game loads `modules\<version>.dll` when it starts. There is nothing to wait for.

`recomp.log` beside the programs gets a line at every start: `recompiled: loaded ...` or `translated: ...` with the
reason. Without a version's module the game still runs; its code is then translated when the ROMs are loaded, the way
the program always ran.

A recompiled block is only used where the ROM in the player's set has the same words as the block was made from. A
module therefore fits every ROM set of its version, and a set with other code simply gets its code translated.

## Building the package

```
cmake -S pc -B pc/build -DCRUISN_ROMS=D:/Mame/roms
cmake --build pc/build --config Release
```

`CRUISN_ROMS` is the folder with `crusnusa.zip`, `crusnwld.zip` and `offroadc.zip`. Zig 0.17.1 has to be in `pc/third_party/zig/` (not
in git: unpack `zig-x86_64-windows-0.17.1.zip` from ziglang.org there). The build then makes
`build/modules/<version>.dll` for the versions in `CRUISN_MODULES` (default `4.5;world-2.4;world-2.5;offroad-1.63`; the list is kept in the build's cache: an older build folder needs
`-DCRUISN_MODULES=...` once) and copies them
to `release\modules\` and `release CLEAN\modules\` (`recompile.cmake`, `bundle.cmake`). Measured here: about one
minute for each. Without `CRUISN_ROMS` or without Zig no module is made.

A module is made again whenever the headless tool or the processor cores change, because it belongs to one build of
the program (see "A module belongs to one build" below).

What `cruisn_mkmodule` does for a version (`src/platform/recomp_make.cpp`):

1. The headless tool (`cruisn_headless`) loads the ROMs and runs the game for 4000 frames (attract mode, a race by
   autopilot). The translator makes every block of the program on the way: the whole program found ahead of the run
   (every place a branch, a call, an interrupt vector or a label of the original source leads to), plus what the run
   reaches through jump tables, and the sound program as its boot code loads it. Blocks of data that the search took
   for code are left out: only the part of the RAM that is shown to be code is written (what ran in this run, what
   that leads to, and gaps of less than 4096 words between; the log says `recompiler: code at 0-B4FF`). Before that
   three quarters of a module were such blocks. The tool writes each block as a C++
   function (`tms320c3x_recomp.cpp` and `adsp2100_recomp.cpp`, `recomp_write`): as many files for the main program as
   the PC has cores (8 to 24), each with about the same number of instructions, and 2 for the sound program. This
   takes about 9 seconds.
2. Zig compiles the files side by side, `-O2`, for the MinGW ABI, and links them with `compat/cruisn_rc_module.cpp`
   into a DLL of about 45 MB. The recompiler and the compilers run in one job of the system, so they end with the
   tool however it ends.

**A game program can do the same itself.** With `-DCRUISN_BUNDLE_COMPILER=ON` the build also puts the headless tool,
the cores' sources and Zig beside the programs (`compiler\`, about 320 MB). A game that finds no module for its version
then makes one behind the loading picture ("Recompiling the game from your ROMs" / "compiling, 3 of 20"), keeps it in
`recomp\` and loads it at later starts (`src/platform/recomp_build.cpp`). That took one and a half to two and a half
minutes here, which is why the package brings the modules instead. Closing the window ends the attempt with everything
it started.

## What a recompiled block is

One function per block: a run of instructions from one address up to a branch, a call, a return, or the end of a delayed
branch's three instructions. Its words are the instructions' handlers, called by name with the opcode as a constant:

```cpp
// 000065: 0820C8F7 ldi_dir
ic -= 1; pc = 0x000066;
c->ldi_dir(0x0820C8F7u);
if (ic <= 0) return nullptr;
```

Each generated file includes the processor core a second time, under a name of its own (`c3x_core_<hash>`). The
compiler therefore builds the handlers into the blocks with the opcode as a constant: they are forced inline, the
address modes go through a switch instead of a table of member pointers, and the float routines are inlined too. The
decoding is thus done at compile time. Around the instructions the function does what the translator does around them:

- it updates the cycle count and the program counter before an instruction that can see them;
- after an instruction that may end the time slice, take an interrupt or start a repeat block, it returns;
- it decides a delayed branch before its three instructions and takes it after them;
- in repeat mode it takes the repeat block's step at its end;
- it goes on to the next recompiled block where the run loop would.

**The layout of the program's objects.** The copy of the core works on the program's own objects, but it is compiled by
another compiler (Zig, MinGW ABI) than the program (MSVC). Plain members are laid out the same way by both. Library
types are not: `std::function` and `std::vector` are 64 and 24 bytes in MSVC's library and differ in libc++. In a copy
(`CRUISN_RC_COPY`, `emu_compat.h`) those members are therefore storage of the program's sizes, which the generated file
states. A `std::function` is called through the program (`compat/cruisn_rc_host.h`), which calls the real one at that
place. Each generated file checks the places of the members it uses (`static_assert(offsetof(...))`) against the
program that wrote it. If they do not match, it does not compile.

**A module belongs to one build of the program.** Its blocks reach the members of the program's CPU objects at fixed
places. Each set of blocks carries a number made of those places (`recomp_layout`), and the program refuses a module
whose number is not its own. That is why the build makes the modules together with the programs.

## Settings

The settings' patches (draw distance, widescreen, rubber band and the others in `rom_patches.cpp`) change words of the
program. One module serves every setting, in two ways:

- **A constant or a direct address** (only the low 16 bits of a word change). The recompiler asks the machine for every
  word any setting puts at an address (`MidVUnit::patch_sites`). Where two of them differ in the low 16 bits only, the
  block reads those bits from memory.
- **A replaced instruction** (the draw distance turns a conditional load into a NOP, the widescreen a NOP into an ADDF).
  The machine gives the program as other settings patch it (`MidVUnit::patch_images`: draw distance below and above the
  original, full models, widescreen, each with and without the others, and the single switches). Each of these programs
  goes through the translator's own search for blocks, and what differs is recompiled too. That is about 60 more blocks
  for Cruis'n USA and 40 for Cruis'n World.

## When a block is used

Wherever the translator would make a block, it first looks for a recompiled one:

1. **The whole block**: a recompiled block at that address with the same length and the same words. For the sound CPU
   the ends of DO UNTIL loops in it must match as well.
2. **A run of a block's instructions**. Every block has a second function, `<name>_p(core, from, to)`, which runs its
   instructions from any one of them up to any other. It serves where no whole block fits:
   - the single instruction at the end of a time slice (the one-step block);
   - the rest of a block, when the last slice ended inside it;
   - a block cut short by a repeat block's end or by a hook of other settings.

   The second function is rarely run and made to be small: it calls the handlers instead of building them in, and
   counts the instructions as it goes. A delayed branch and its three instructions are entered at the branch only and
   never cut.
3. **The translator**, for what neither covers: code the game changes while it runs, and code no run of the recompiler
   and no branch or label led to.

With a module, the headless tool counts what the run loop entered (`JITSTAT=1 CPUTIME=1`: `JIT blocks entered that the
translator made at run time`). In five races of 3000 frames with different settings (both games, draw distance 100 to
400 %, widescreen margins 0 to 160, both schedules) the main CPU entered **0** translated blocks out of 47 to 58
million, and the sound CPU's translator made one block in one of the five runs. The identity test fails a case in
which the main CPU enters a translated block.

Other switches of the headless tool: `JIT blocks from the recompiled program` and `DCS blocks from the recompiled
program` count the blocks taken from the module and the runs of their instructions. `RECOMPMISS=1` lists the addresses
where the translator made a block (an `s` marks a one-step block; most are data words the search ahead takes for
code and nothing runs). `RECOMP=0` turns the recompiled program off, and `RECOMP_DLL=<module>` loads a module the way
the game does.

## Speed

USA 4.5, San Francisco at 400 %, native schedule, 3000 frames, host time of the processors:

| | main CPU | sound CPU |
| --- | --- | --- |
| translated when loaded | 0.858 ms per frame | 1300 ms |
| recompiled module (Zig / clang) | 0.858 ms per frame | 824 ms |

Measured on the module, each against the same run translated (two runs each; the noise is about 1 %):

| Variant | main CPU | Result |
| --- | --- | --- |
| `-O3` instead of `-O2` | the same | no gain |
| `-march=native` | about 1.5 % faster | not used: a module has to run on any PC |
| float routines not forced inline | 5 % slower | stays forced inline |
| memory words typed so they cannot alias the CPU's registers | the same | no gain (clang keeps the registers already) |
| the CPU's state as a local object of each block, loaded at its start and stored at its ends | 53 % slower (1.31 ms) | taken out: 41 minutes to compile, a 252 MB module |
| the same code compiled by MSVC into the program | 6 % slower (0.912 ms) | taken out with the modules: one way to make them |

Where the time goes (a module with debug information, sampled; `_NT_SYMBOL_PATH` set to the module's folder so that
the profile finds its PDB): about three quarters of the time in recompiled code is in the floating point instructions
(MPYF, ADDF, SUBF and the parallel forms with them), which compute the TMS320's number format bit for bit with
integers. The bookkeeping between instructions is a few percent. So the main program runs as fast as the translator's
code, whose float routines are written by hand, and no change to how blocks are joined makes it much faster.

## Testing

```
VERSIONS="4.5 world-2.4 world-2.5" RECOMP_DLL=<absolute path>/pc/build/modules/%v.dll bash pc/tools/ident/identity.sh revisions 5000
```

This runs the three versions with the modules of the build (`%v` stands for the version) and compares each with the
interpreter. A case passes when the main CPU's RAM, the audio and every telemetry line are identical, blocks of the
module ran for both processors, and the main CPU entered no block the translator made. All three pass. Without `revisions` the same
line runs the nine cases of `identity.sh` (tracks, schedules, settings; Cruis'n USA 4.5 and Cruis'n World 2.4) with
the modules; they pass the same way.

## Files

| File | |
|---|---|
| `recompile.cmake` | the build step: which modules, made by `cruisn_mkmodule` |
| `mkmodule.cpp` | the tool that makes one module |
| `bundle.cmake` | puts the modules (and, on request, the compiler) beside the programs |
| `opnames.py` | writes `src/cpu/tms320c3x/c3x_opnames.inc`, the handlers' names in the order of the opcode table |
| `src/platform/recomp_make.cpp` | making a module: run the recompiler, compile, link |
| `src/platform/recomp_build.cpp` | a game program's side: load the module that came with it, or make one |
| `src/machine/recomp_module.cpp` | loading a module and registering its blocks |
| `src/compat/cruisn_rc_module.cpp` | the runtime compiled into each module |
| `src/compat/cruisn_rc_host.h`, `.cpp`, `emu_compat.h` | the copy's layout and its calls back into the program |
| `src/cpu/tms320c3x/tms320c3x_recomp.cpp` | the generator (`recomp_write`) and the lookup at run time (`recomp_find`) |
| `src/cpu/adsp2100/adsp2100_recomp.cpp` | the same for the sound program |
| `src/cpu/*/..._recomp_registry.h` | what a generated file registers |
| `MidVUnit::patch_sites`, `patch_images` (`src/machine/midvunit.cpp`) | the words the settings' patches can change |
