# Cruis'n World draw distance

> **4 October 2026.** The patches described below are in use, together with three things they needed and did not have
> (details in [WORLD_STATUS.md](WORLD_STATUS.md)):
> 1. the game's code checksum guard is switched off (a patched program otherwise scrambles its own memory: that, not a
>    track crossing itself, was the "invisible wall" in Hawaii's tunnel);
> 2. the section loader stops at the end mark of the track's section list (with the longer look-ahead it ran past it and
>    used up every object 8 pieces before Hawaii's finish);
> 3. the CPU clock is raised above 100 %, as for USA (without it the race clock ran a third slower in England).
>
> The far part of the 1/z table is exactly 512 / (16 n), so the extension's formula is the table's own. Checked: Hawaii
> driven to the finish at 400 %; England at 100 % and 400 % in step (same lap time and speed), with the second bridge
> tower and more houses visible at 400 %. The text below is the record of the first attempt.

USA's draw-distance implementation is unchanged. World has separate ROM
locations, a different object record size (0x1c words), and a different
model-detail selector.

The first World experiment scaled the 80,000-unit clip and object activity
limits and extended the 5,000-entry 1/z projection table. It also forced the
nearest model detail level at 200% and above. That last change was wrong:
World 2.4 object `0x216` then continued reading polygon records from unrelated
ROM data, emitting random DMA modes and long lines. A host-side polygon filter
hid some lines but also removed cars; it has been removed. World now keeps its
original model-detail selector at draw distances above 100%.

World's object pool starts with 1,100 records. When draw distance is above
100%, the World OBJ_INIT hook links extra 0x1c-word records in unused RAM. This
uses World's own routine and free-count address; USA's 0x22-word implementation
is untouched.

On World 2.4, a 3,000-frame headless run at 400% emitted no extreme DMA quads
after the detail-level change. An OpenGL 8x frame at the start of the Hawaii
race showed the car and road intact, without the long lines seen before.
This checks that specific scenario, not all routes or revisions. The 400%
projection can draw more quads, but the test did not establish a proportional
increase in visible World scenery: at one comparable race frame, 100% and 400%
both had 348 objects on the active list. Paired World 2.4 screenshots at race
frame 3000 were visually almost identical at 100% and 400%. The 400% setting
therefore does not yet deliver the requested extra visibility. The World scene
activation path still needs to be identified before the slider can be called
true 400% visibility.

The World streamer was then traced at runtime. Its look-ahead is a road-piece
index, not the USA distance value: World 2.4 initializes 11 pieces at `0x7A97`,
and the watcher at `0x7B4C` promotes idle objects until the active road-piece
end. The World patch changes that 11-piece look-ahead to `11 * distance / 100`
and leaves the original model-detail selector intact. In a controlled England
run (same ROM, NVRAM, inputs and camera state), 400% showed an additional
bridge arch behind the second tower that was absent at 100%. The camera and
player position words were identical, and no long polygons or missing cars
were produced. This is a verified visibility improvement, although it is not a
claim that every route has four times the visible geometry.

The short ground gap during course entry also exists at 100%. A World 2.4
frame sequence showed the intro camera moving over the water before the road
extends to the bottom of the picture; the gap was present around frames
2,210–2,235 and gone by frame 2,240 of that scripted run. This is separate
from the far-distance patch and remains open for a later targeted fix.

## Hawaii: the world above the water and the one below (29 November 2026)

Reported by the user with the draw distance at 600 %: "man sieht aus der Entfernung Sachen, die eigentlich unter
Wasser gehören (Aqua Tunnel) und andersherum. Also man sieht im Tunnel dann Sachen, die über Wasser sein sollten."

Hawaii is two worlds on one road. Above the water the backdrop is sky and sea; in the tunnel the game shows an
under-water backdrop instead, and the scenery of each stretch is made for its own backdrop. The game's look-ahead
of 11 pieces is short enough that one never sees from one into the other. With 71 pieces (600 %) the tunnel's glass
tubes, corals and fish stood on the open sea long before the entrance, and inside the tunnel the cliffs and palms
of the coast stood in the water outside the windows.

Where the track changes the game says itself (`MidVUnit::world_zone_setup`, `world_zone_lookahead`): a race has a
list of events (2.4: sixteen words at the address in 7C57, the next one's number in D59F; an entry is
event << 16 | piece and comes into the list when its piece is loaded; the dispatcher at A224 runs the event's
routine when the player reaches the piece). Events 18 and 19 switch the under-water backdrop on and off (flag
0x200 in EBE3; Hawaii: pieces 175 and 311), events 44 and 45 the sound of the sea in the stretches of tunnel that
have windows (EE05; 180 to 235, 250 to 270, 291 to 306 - between 270 and 291 the road is in the open for a moment,
in a cove between cliffs).

So the look-ahead (2.4: D58C) is set every frame: as far as the next of these four events that is still to come
and no farther - before the entrance 24 pieces short of it (`kEnterMargin`: a rock of coral stands that far out) -
but never less than the game's own 11 pieces, and after the place is passed it opens again by one piece a frame.
Only while the word holds the value this program put there or the full one (the game's own changes of it are left
alone). The two events of the windows count only while the game's under-water flag is set: whatever another track
may use them for is no place to stop at (not looked at track by track; events 18 and 19 are the under-water
backdrop by what they do). The routines and addresses are found by their code in all seven versions (1.3 to 2.5;
`ROMPATCH_LOG=1` prints a "World zones:" line).

**The strip below the backdrop** was the second thing that belonged above the water. In a wide picture this
program lays a strip under every tile of the sky, down to the picture's bottom, in the texture of "the ground
beside the road" (`world_backdrop`, `m_gnd`: the largest coloured polygon low beside the road). In the tunnel
there is no such ground: the coast's stayed - under the sea's backdrop, outside the windows - until something
else had been the largest for half a second, and that was a car driving alongside: a band of orange paint and
wheels along the horizon (found in a picture at piece 222 with a yellow car beside the player; first taken for
far scenery - setting the activity distance and the far clip back changed nothing, a log of the polygons in those
rows named the fill). While the under-water flag is set there is no ground (`world_under_water`), and the strip is
a plain box in the colour of the backdrop's last row, as on tracks where no ground is known. The flag is found at
any draw distance. Not looked at: whether a car can be taken for ground on other tracks where nothing coloured is
beside the road (a tunnel, a town): the same rule would show the same band there.

Seen (2.4, 21:9, 600 % and 100 %, sheets of pictures along the approach and through the tunnel, the autopilot's
race): open sea up to the entrance, no coast in the windows, no band at the horizon. Not done: driven by hand;
other versions than 2.4 looked at; other places where a track shows two things that were not meant to be seen
together - none is known.
