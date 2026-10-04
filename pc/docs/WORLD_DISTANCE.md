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
