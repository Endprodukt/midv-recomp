# Recompilation: status and how to continue

State of 26 November 2026. The programs of both processors are **recompiled from the ROMs when the package is built**,
as the Namco System 22 recompilations do it: the code is read from the ROM sets, written as C++, compiled by Zig into
one module per version, and the package brings the modules. A game loads its module when it starts
([tools/recomp/README.md](../tools/recomp/README.md), the chapter "The recompilation from the ROMs" below). With a
module, the translator has nothing left to do in a race: of the blocks the main CPU enters, none is translated while
the game runs (counted, see the chapter). The translator remains for what no module covers - code the game changes
while it runs, a version without a module - and runs it as x86-64 code made from the ROMs when they are loaded. The
game programs (`Cruis'n USA.exe`, `Cruis'n World.exe`) have no switch back to an interpreter. Measurements: [PERFORMANCE.md](PERFORMANCE.md), last chapter.

## What runs how

| Part | How it runs | Where |
| --- | --- | --- |
| Game program (TMS320C31) | recompiled: C++ from the ROMs, one function per block (about 34,000 per version), compiled by Zig into `modules\<version>.dll`, which comes with the package. Each block has a second function for a run of its instructions (one step, the rest of a block, a cut block), and blocks the settings' patches change are made for each of them: nothing of a race is left to the translator | `tms320c3x_recomp.cpp`, `platform/recomp_make.cpp`, `platform/recomp_build.cpp` |
| Sound program (ADSP-2105) | recompiled the same way (about 2,800 blocks, each with its second function); the translator made one block in five test races | `adsp2100_recomp.cpp` |
| Game program (TMS320C31) | translated to x86 code: the whole program when it is in memory (about 33,000 blocks, 30 ms), anything found later (jumps through registers, the routines the game copies into the CPU's own RAM at 809800h) when first reached | `src/cpu/tms320c3x/tms320c3x_jit.cpp`, the run loop in `tms320c3x.cpp` |
| Sound program (ADSP-2105, DCS) | translated to x86 code block by block when first reached (the DCS boot code loads it into program RAM while it runs) | `src/cpu/adsp2100/adsp2100_jit.hxx` |
| Arithmetic of the two processors | the TMS320's float format written out as x86 code (MPYF, ADDF, SUBF, FLOAT, FIX: the usual case; the rare ones call the interpreter's routine); the ADSP's ALU / multiplier / shifter and its address generators called. Bit-exact | `tms320c3x_jit.cpp`, `320c3x_ops.ipp`, `2100ops.hxx` |
| Time | the native schedule (both games): no time slices while the game's main loop runs; from each vblank to the game's next wait, emulated time standing still meanwhile | `MidVUnit::run_to_hold`, `run_frame` |
| Board: video, I/O, sound converter, CMOS | native code, reached by the translated programs through the board's registers. Not a program, so nothing to translate | `src/machine/midvunit.cpp`, `src/audio/dcs.cpp` |
| Interpreters | the reference of the test tool (`cruisn_headless` with `JIT=0`, `DCSJIT=0`); not selectable in the game programs | `tms320c3x.cpp`, `adsp2100.cpp` |

Changes to the game (draw distance, widescreen, fixes: `rom_patches.cpp`) are made in the program image before it is
translated, and the hooks (`MidVUnit::setup_idle_hooks`) are addresses a block never contains except as its first
instruction - so every patch and hook works as before, for every revision.

## What "100 % translated" means, and how it is counted

The headless tool counts the instructions the interpreter still executes while the translation is on (`JITSTAT=1
CPUTIME=1`: line `interpreted: ...`, and `DCS translated: ... instructions interpreted`). Both are 0 for all 14 revisions.
Before this work the main CPU's interpreter still ran about 10 % of a race's instructions (code outside the first 128K
words, the three instructions after a delayed branch, the last instructions of every time slice) and the sound CPU all
of them.

What made the main CPU complete (`tms320c3x_jit.cpp`):
- blocks for any address with host memory (a table of block indices per page, `jit_slot`), not only the program RAM;
- every delayed branch (also through a register, also with status-changing instructions among its three) is one step of
  a block; the three may lie in the next page;
- one-step blocks for the end of a time slice, so that a slice ends at the same instruction as in the interpreter;
- a block that is found changed is translated again at once.

Of the instructions executed, 94.6 % (USA race) are written out as x86 code; the rest are rare forms done by calling
the core's routine for that one instruction with the opcode as a constant (no fetch, no decoding at run time).

## Block linking

A block's end jumps straight to the next block through a table of entries by address (`m_jit_entry`), instead of
returning to the run loop. The entry of a block tests what the run loop tests: room in the time slice for the whole
block, no repeat block ending inside it, memory unchanged since the block was last compared (the page's write count
against the block's own, which lies in front of its code). In repeat mode (RPTB / RPTS) the end of a block does what the
run loop does between two instructions: decrement the counter and go back, or end the mode. A hooked address has no
entry in the table, so hooks are still called from the run loop. Run loop entries per 6000 frames of a USA race:
330 million before, 42 million with linking. `NOLINK=1` (headless) switches it off.

## The sound CPU's translator

Each instruction is decoded when its block is made. Written out: program counter, the end of a DO UNTIL loop,
conditions, jumps, calls, returns, IDLE, constants, register reads and writes without side effects. Called with the
decoded operands as constants: ALU, multiplier, shifter, the address generators with their memory access, registers
with side effects. Three things had to be right for an identical sound output:
- The board reads the CPU's cycle count (`Dcs1::total_cycles`: its timer and the sample clock). A block counts its
  instructions at its end, so every routine that can reach the board is told how many are not counted yet.
- The board can restart the CPU from a write (the DCS program's reboot through SYSCONTROL): `reset()` sets
  `m_jit_break`, and a block looks at it after a data memory write.
- A loop's end is tested only at addresses a DO UNTIL instruction names (`m_jit_loopend`); writing an interrupt register
  or popping the status stack can take an interrupt in the middle of a block, which then leaves.

Program RAM is also data, so a block is compared with memory every time it is entered.

## Tests

`tools/ident/identity.sh [frames] [rom directory]` runs nine cases of both games (the machine's own timing, the steady
cadence and the native schedule, draw distance 100 and 400 %, 4:3 and 21:9) interpreted and translated and compares
the main CPU's RAM at the end, the audio checksum and every telemetry line; it also fails when a single instruction was interpreted.
`identity.sh revisions` does the same for all 14 ROM revisions. Both pass. In the game programs: USA (OpenGL, 21:9,
400 %) and World (Vulkan, 16:9, sound on its own thread) driven by the autopilot into a race.

Headless switches for this work: `JIT=0` / `DCSJIT=0` the interpreters, `JITSTAT=1` counts (and switches the linking off
while it counts), `NOLINK=1`, `LINKSTAT=1` why blocks were entered from the run loop, `NOAHEAD=1` no translation ahead.

ROM sets: merged (one zip, clones in subdirectories), non-merged (a zip per revision, everything at its root) and split
(a clone's zip with its four program ROMs, the parent's zip beside it) load for both games; a set that holds another
revision is refused with a message that names it (`MidVUnit::load_roms`, CRCs in `rom_crcs.h`).

## Limits, plainly

- The interpreter's loop is still compiled into the programs and is the fallback for four cases that the tests never
  reach (counted): a program counter beyond 24 bits, code at an address without host memory, the CPU's low-power mode,
  and no executable memory from Windows. Removing it would mean ending the game there instead.
- The sound CPU's translated code is about as fast as the interpreter was (most of its time is the arithmetic and
  memory routines, which are calls in both). It is correct, not yet quick: 0.54 ms per frame.
- The board is modelled after MAME's driver; its accuracy is MAME's, as before.
- Nothing is cached on disk: the translation takes 30 ms at every start.
- The native schedule's waits: by the source's labels for USA 4.4 / 4.5, by pattern for World (World 2.5, 2.4, 2.0,
  1.7 and 1.3 driven into a race on it; the identity test runs it for 2.4). USA 1.1 - 4.1 keep the steady cadence.
- Boot and the test screens run outside the main loop and keep time with the instructions (a vblank's worth per vblank).

## The original source as the map for a native recompilation (26 November 2026)

The repository's root is the game's own source: 65 linked modules of TMS320C3x assembly, `VERSION  4.4`, stamped
15 March 1995 - the date of the 4.4 ROM. `tools/srcmap/srcmap.py <source dir> <romdis output> [symbols]` expands its
macros and conditional assembly and finds every module in a program ROM by its sequence of operations. Result for
4.4 and 4.5 alike:

- 41,312 of the source's 41,532 instructions are found in the ROM (99.5 %); 43,838 of the 45,168 words of the program
  image (40h-B0AFh) and the code in ROM (C10000h, 595 instructions) carry a name from the source - 4,116 labels. Not
  named: the padding of `.align`, modules that are only tables (they have no instructions to find them by), and data
  from palette files (`*.pal`) that are not in the repository.
- 4.5 differs from 4.4 in 319 words of the program image, none of them another operation: pointers into ROM data
  that moved by one word (diagnostics, the motion program). The source is 4.5's code.
- Jumps and calls through a register: 85 in 44,092 words, each inside a named routine, their tables in the source.
- The process system (`MPROC.ASM`) is a clean yield: `SLEEP` pops its return address into the process block and
  resets the stack, so nothing but the process's saved registers lives across it. 261 `SLEEP` sites, 131 `CREATE`s:
  every one a known entry point.
- Every access to the board has a name (`VUNIT.EQU`, `SYS.EQU`), the main loop is `CUSA.ASM`, the interrupts are
  `DIRQ.ASM`.

So a recompilation by routine - functions with their control flow instead of blocks, the main loop, the process
dispatcher and the interrupts as host code, the board's routines replaced at their names instead of at registers,
no time slices - can be generated from the user's ROM with this map. What the source does not give: it is assembly,
so the result is still a translation of C3x operations (its float format stays unless bit identity with the
machine is given up); there is no source for the DCS sound program and none for Cruis'n World.

Open in the mapper: a handful of places where its conditional assembly differs from the build (COIN, CMOS, MOTION,
DIAG: source lines the ROM does not have), table-only modules, and operands are not compared yet (only operations).

## The native schedule (26 November 2026; `steady_cadence` 3)

The first part of the machine that is no longer emulated in time: the program is not run in slices of a scanline's
cycles. Once per vblank the interrupt is raised, and the program then runs on until it waits for the next one
(`MidVUnit::run_to_hold`, `sync_governor` in `midvunit.cpp`). The waits are the game's own, by their names in the
source: the frame governor `MWAIT0`, `MWAIT` and `C_WAIT` (until the interrupt has swapped the pages), the poll loops
and the sorting wait the idle hooks already knew, the link's poll in `COMM_MASTER` (`WTLPMI`, one pass per vblank).
The labels come from `machine/usa_labels.inc` (`tools/srcmap/mklabels.py`), valid for ROM 4.4 and 4.5.

What the CPU's speed decided on the machine is decided by counting. A governed game frame (races, the attract
drive) takes the vblanks the game asks for (FRAMRATE + 1): no slowdowns. A frame without a governor (selection
screens, logos, whose sequences are counted in game frames) takes as many vblanks as the machine's CPU would have
needed for the instructions it executed, so those screens keep their pace.

Time is driven by events, not by instructions. While the main loop runs, emulated time stands still during the
program's run: nothing the program reads depends on how far into the vblank it is. The interrupts the board raises
are the vblank and the A-D converter's "conversion done"; the converter's results are delivered at the program's
waits, one conversion after the other, and the poll `COMM_HOLDFORA2D` (until the wheel and the pedals are read) is a
wait like the others. The CPU's own timer is read only for the game's profiling (`TIMEREC`, `FRAMETIME` is stored and
never used), the scanline counter only by the link. So a run is one piece, from the interrupt to a wait, and no longer
cut into chunks of instructions. Outside the main loop (boot, the tests) time still goes with the instructions, so
that their delay loops see the devices answer.

**Cruis'n World** runs on the same schedule. Its main loop is USA's; without a source its waits are found by pattern
(`setup_world_feedback_hooks`): the governor with a constant rate (World 2.4: 5576 `LDI (vblanks),R0 / CMPI 1,R0 /
BLT`), the swap wait at 557C and the two other polls of the same word (4A1F, 5590), the sorting wait, and the A-D poll
(7776 `LDI (state),R1 / CMPI 3,R1 / BNE`, USA's `COMM_HOLDFORA2D`). Measured, World 2.4, Hawaii: the race starts 10
vblanks earlier than with the machine's timing, same speeds; 1,543 of 9,001 vblanks end on the budget, all in the
boot and the CPU's own RAM routines before the main loop runs.

Measured, 4.5, autopilot: the way into the race takes the same vblanks as on the machine (mode changes at the same
frames), every race frame is two vblanks, whole races are driven to the finish. Interpreter and translated code are
bit-identical under this schedule (`identity.sh`, three cases). In the game programs it is the default for USA 4.4 /
4.5 and for World when `steady_cadence` is on (World had no steady cadence before: it ran with the machine's timing);
`steady_cadence = false` is the machine with its own timing, `--steady 1` the earlier steady cadence (USA).

Not the machine's order of events: the interrupt always falls into a wait, never into the frame's work, so what it
reads (switches, wheel) is seen by the whole of the next frame's work instead of by its second half; and the pedals'
conversions are read at the waits instead of 40 microseconds after they were started.

### The translator, 26 November 2026

ADDF and SUBF (in all forms: two and three operands, with a parallel MPYF or a parallel store), FLOAT and FIX are now
written out as x86 code like MPYF was: the interpreter's algorithm for the usual case, the routine for the rare ones
(a zero operand, exponents 32 or more apart, a zero result, under- or overflow), decided before anything is stored.
A parallel store to the board's registers (the polygon FIFO: `FIX ... || STI R6,*AR7` in the drawing loop) is no
longer the handler's case: the operation runs as written-out code and the store goes through `WMEM`. The frame of the
translated code is 80 bytes; a parallel store's value no longer shares a slot with a delayed branch's target. USA,
San Francisco at 400 %, native schedule: main CPU 1.65 -> 1.47 ms per frame. Identity: all eight cases and all 14
revisions.

`PROFILE=1` (headless) now names translated code by its block's address (`JIT 001A0`), so the profile can be grouped
by the source's labels: the vertex loop `VTL2` is 11 % of the process, `DIRQ.ASM` as a whole most of the translated
code.

Looked at: namco22-decompile (Namco System 21/22/23 on PC). Its main CPU's program is decompiled and edited by hand,
the C is in its repository; its DSP and sound programs are translated at build time from the user's ROMs into one C
`switch` over the program counter with a case per instruction that calls the interpreter's semantics - the same
structure as these blocks, in C and compiled by gcc. Its timing is per frame, like the native schedule.

### What is still translated while the game runs

Every code label of the source is a block start in the translation ahead (`tms320c3x_device::jit_leaders`, filled from
the label table). The headless tool's `JITSTAT=1` now says why blocks were made later (`jit_late`). 9000 frames of a
race under the native schedule: 33,158 blocks ahead, then 5,162 in the program RAM, 39 outside it, 6,210 one-step
blocks, 187 made again for a repeat block. The 5,162 are not places the translation ahead missed: they begin in the
middle of a block, where the program was stopped (the end of a run of 5000 instructions, an interrupt's return
address) and goes on. They and the one-step blocks exist because a run ends at the same instruction as in the
interpreter - the price of the bit-for-bit comparison with it.

### The next step is a decision

Blocks of at most 24 instructions with the CPU's registers in memory are what the present generator makes. A
translation by routine that deserves the name (registers in host registers, flags only where they are read, the
control flow of a routine as one piece) is a new code generator. Two ways:
- our own generator, by routine, in `tms320c3x_jit.cpp`'s place: no dependency, translation stays a matter of
  milliseconds at the start, the optimising has to be written;
- C source per routine with the source's names (`PRC_CREATE()`, ...), compiled on the user's machine by a compiler
  that is shipped with the program (Zig / clang; TinyCC makes slower code than the present blocks) and cached: the
  compiler does the optimising and the result can be read, at the price of a large download and a first start that
  takes its time.

## The recompilation from the ROMs (26 November 2026)

How the Namco System 22 recompilations work (namco22-decompile): the translated game code is compiled into the
programs their author hands out, and the first start on the player's PC only unpacks the ROM chips. The same here, for
both processors. Everything about how it is made, used and tested is in
[tools/recomp/README.md](../tools/recomp/README.md); this chapter is what was decided and measured.

**The modules come with the package** (the user's decision of 26 November 2026). The build
(`-DCRUISN_ROMS=<folder>`, Zig in `third_party/zig`) makes `modules\<version>.dll` for Off Road Challenge 1.63, Cruis'n USA 4.5 and Cruis'n
World 2.4 and 2.5 and puts them beside the programs. A game loads its module when it starts: no waiting. So the
package now contains the games' programs in recompiled form; the ROM sets (graphics, sound, data) are still the
player's, and a block is only used where the player's ROM holds the same words. Before that decision a game program
made its module itself on its first start, with Zig shipped beside it (320 MB): two and a half minutes the very first
time, about a minute and a half for the next game. That way is still in the program (`-DCRUISN_BUNDLE_COMPILER=ON`)
for a version without a module; it was too slow to be the way players get the code.

**The versions.** The game programs offer Cruis'n USA 4.5, Cruis'n World 2.4 and 2.5 and Off Road Challenge 1.63 (the launcher's Home page; a
configuration that names another revision gets the default). The machine still loads the other eleven revisions for
the test tool.

**Nothing translated while the game runs.** Three things were still translated in a race: the single instructions at
the end of every time slice, the blocks that begin where a slice ended or that a repeat block cuts short, and the
blocks a patch of the settings replaces an instruction in. Now every block has a second function that runs its
instructions from any one of them up to any other, and the program is recompiled for the settings' patches too.
Counted with `JITSTAT=1 CPUTIME=1` in five races of 3000 frames with different settings: the main CPU entered 0
translated blocks out of 47 to 58 million; the sound CPU's translator made one block in one of the five runs.

**Tested.** With the modules of the build, against the interpreter, over 5000 frames: the three versions and the nine
cases of the identity test are identical in RAM, sound and telemetry, and a case fails when the main CPU enters a
block the translator made. Both games were started from a copy of the package: the module is loaded at once
(`recomp.log`), and the picture of a race is byte for byte the one the translated program gives.

**Speed** (USA 4.5, San Francisco at 400 %, native schedule, 3000 frames, host time of the processors):

| | main CPU | sound CPU |
| --- | --- | --- |
| translated when loaded | 0.858 ms per frame | 1300 ms |
| recompiled module | 0.858 ms per frame | 824 ms |

**Tried and taken out.**
- The CPU's state as a local object of each block, so that the compiler keeps the registers in host registers: the
  same results, 53 % slower (1.31 ms per frame), 41 minutes to compile, a 252 MB module. The state has to be loaded and
  stored at every block's ends.
- The generated C++ compiled by MSVC into the programs themselves: 6 % slower than the translator's code (0.912 ms),
  and a second way to make the same thing. The modules replaced it.
- A sampled profile of a module shows why joining blocks differently cannot gain much: three quarters of the time in
  recompiled code is in the floating point instructions, which compute the TMS320's number format bit for bit with
  integers.

## Next, and what is not done, plainly

What still separates this from a port whose game logic is native source (the way namco22-decompile's main CPU or
the decompilation projects work): the game's routines are not C or C++ of their own. They are the original
instructions, translated block by block with the CPU's registers and status in memory. Writing them as source - by
hand from the original assembly, which is in this repository - would put the game's code into the program, against
the rule that the game comes only from the ROMs the user brings. So the work goes on in the translator:

0. The recompilation from the ROMs (above) is in place. Open there:
   - what real play translates: counted in autopilot races and the attract mode only. The game should write at its end
     how many blocks the translator made, so that a session of play shows it (`recomp.log`);
   - Cruis'n World 2.5 has been through the identity test and an autopilot race from the package, not through play by hand;
   - the one block the sound CPU's translator made in one of five test races has not been looked into;
   - a module is about 45 MB. Three quarters of the first modules (58 to 88 MB) were data: the search ahead reads
     every word of the program RAM, and a word of a table that reads as a branch gave blocks. `recomp_write` now writes
     only the blocks of the part of the RAM that is shown to be code (what ran, what that leads to, and the gaps of
     less than 4096 words between: Cruis'n World 2.5 runs a routine at 0x3600 that nothing but a pointer leads to).
1. A translation by routine with registers in host registers (a new code generator). Measured on the way there: longer
   blocks (48 instead of 24 instructions) gave nothing; leaving out status flags that are overwritten before they are
   read gave nothing measurable and was taken out again. The time is in the instructions themselves (memory operands
   through the page table, the float arithmetic), not in the transitions between blocks.
2. The sound CPU: the address generators with their memory access written out, ALU / MAC by operation. It runs on its
   own thread in the game programs, so this matters only on hosts with few cores.
3. USA revisions other than 4.4 / 4.5 on the native schedule (their waits found by pattern, as World's are).
4. The pictures' input lag: the frame's work could start at the last vblank before its picture instead of the first
   (inputs read a vblank later, the picture at the same time). A change of the game's timing; not tried.

