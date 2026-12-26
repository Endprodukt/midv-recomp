# The picture: what is added to the arcade board's

State of 29 November 2026. The options are in the launcher under Video and in `cruisn.ini` (`[video]`); all are on by
default except the picture tube. Two buttons at the top of the Video page set all of them at once ("Presets", below). What the board itself draws is described in `src/video/video_backend.h` and `shader_src.h`.

| Option | ini key | What it does | Games |
| --- | --- | --- | --- |
| Supersampling | `supersampling = 2` (off, `1`, by default and in no preset since 25 December 2026) | renders finer than the internal resolution asks for, up to twice the window's resolution, and averages down | all |
| Perspective-correct textures | `perspective` | the texture follows the polygon's depth | all |
| Fade in at the draw distance | `distance_fade` | what comes into view beyond the set draw distance fades in | all, with a draw distance above 100 % |
| Picture: Picture tube | `look = 2`, `look_strength` | the cabinet's monitor; off by default | all |
| Pictures in between | `interpolate` | **switched off since 11 December 2026** (below). A picture for every refresh between the game's own, drawn from its polygons: 60 a second instead of 30 | none at present |
| Exact polygon corners | `subpixel` | a polygon's corners where the game computed them, not on whole pixels of the 512x400 | all, OpenGL and Vulkan |
| Smooth camera behind the car | `smooth_camera` | views 2 and 3 turn by the exact angle, not in steps of 0.35 degrees | Cruis'n USA, Cruis'n World |
| Hide cars behind ground and scenery | `scene_depth` | a car's pixels are tested against the depth of what was painted before it | all, OpenGL and Vulkan |

Command line of a game program: `--perspective 0`, `--distance-fade 0`, `--look 0|2`, `--supersampling 1|2`,
`--interpolate 0|1`, `--subpixel 0`, `--smooth-camera 0`, `--scene-depth 0`, `--preset original|modern`.

## The depth of a polygon (`MidVUnit::quad_z`)

The board gets polygons as four screen points; there is no depth in what it is sent. The games have it: their object
loop projects an object's points into a list of x, y, z and plots each polygon from four of them. When a polygon
arrives, the four points the loop's registers name are read from that list; if they are the polygon's corners, their
z is its depth (the mechanism `car_depth` already used for cars only).

- Cruis'n USA, Cruis'n World (PLTPOLY): AR4, AR5, AR2, AR3 index the list at IR0; floats. 95 to 99 % of the polygons of
  the 3D world have a depth this way (`DEPTHSTAT=1` of the headless tool). The polygons the game has cut at the edge
  of what the camera sees (AR0 is the clip buffer then) are not named by those registers, but their corners - the old
  ones and those where the cut fell - are in the same list, behind the object's own: each corner is looked up there
  by its place on the screen (since 28 November 2026, below). Without a depth now: the sky.
- Off Road Challenge (1.63, the loops at 1F80 and 1FC0): AR3 to AR6 point at x, y and the depth in the CPU's own RAM.
  Three of its seven projection loops did not store the depth (the word kept an earlier object's); a patch of the
  program makes them (`offroad_depth_points`, docs/OFFROAD_STATUS.md). 87.5 % of its polygons have a depth.

The depth goes to the renderer in `GpuQuad::zp`: nearest depth / depth of each corner, times the fade.

## Perspective-correct textures

The board steps through a texture evenly along the screen (along the edges, then along the row). On a polygon that
leads away from the camera the texture bends at the diagonal and swims as it moves. With the depth, the fragment
shader steps through coordinate / depth and 1 / depth instead and divides at the pixel (`scan` in `kQuadFrag`).
Seen in San Francisco's house fronts: the windows get narrower towards the far end, as they should. Polygons without a
depth are drawn as before.

**The ground and the walls right at the camera** (28 November 2026). The user, with screenshots: "insgesamt sieht man
eben so 'ne Art Warping, wie man es auch von PlayStation kennt ... waere schoen, wenn man es raus bekommt und
modernisiert" - a lane line with a kink at a seam, a cliff made of panels whose pictures do not meet, the ground under
the car changing its texture from one picture to the next. Those were the polygons without a depth: exactly the
ones nearest to the camera, where a texture stepped through evenly is bent the most, and bent differently with every
picture as the cut falls elsewhere. Measured in a race (one picture, the user's settings): Cruis'n World 95 cut
polygons without a depth, Cruis'n USA 10 to 22; now none in either.

*What "depth" is near the camera* (found on the way, and it matters for exactly these polygons). The Cruis'n games do
not divide by z: a point is put on the screen with a factor from a table, table[z / 16] (USA 4.5: ROM F00050 and a
copy in RAM at B2B3, World 2.4 the same table at B66F). From z = 1008 on the factor is 512 / (z + 1); nearer it is
1.5 * 3 ^ (-z / 1008), and behind the camera's plane 1.5 - 0.03 * z / 16, down to z = -1024 - what comes close does
not grow without bound, and a corner beside or behind the camera still has a place on the screen (which is why the
cut polygons reach thousands of pixels out of the picture). The depth that counts for the texture and for the way of
a point between two pictures is 512 / factor: z itself far away, 341 at z = 0. `eff_depth` in `midvunit.cpp`; before,
a corner with z below 1 made its polygon one without a depth. Off Road Challenge 1.63 has such a table too (CB0FC7:
504 / z from z = 504 on, 2 - z / 504 nearer and behind): `offroad_depth`.

*Off Road Challenge: the nearest ground* (29 November 2026; the first try of the 28th, which took the pieces for
parts of a triangle and worked out their texture places anew, changed nothing and was taken out). There the faulty
polygons are of another kind (1.63, sent from 29A2; their points are pairs x, y one after the other in the game's
RAM near 17CC5, AR3 to AR6 two words apart, with no depth). They are not cut at a plane: a polygon of the ground
with a corner beside or behind the camera - thousands of pixels off the screen, depth 200 to 300 - is halved again
and again ON THE SCREEN, each edge at its middle, the new corner taking the middle of the two places in the texture,
and the parts that touch the picture are sent. That is the hardware's even stepping, in pieces. `pieces_flush` in
`midvunit.cpp` puts the depth back and leaves the places on the screen and in the texture as the game made them: a
corner the polygon already had is among the object's projected points in the CPU's own RAM (x, y, depth); a point
on an edge from such a corner - a half, a quarter of the way - has the edge's other end at corner + 2, 4, 8, 16
times the way to it, among the projected points too, and its depth is that fraction between the two; the middle of
two known points has the middle of their depths; a fourth corner the depth that goes evenly with the place in the
texture. Pieces that meet in a corner have the same depth there. Seen: the faceted patches of ground beside the
truck are gone (El Paso, before and after). What it does not change: the large off-track polygons have a coarse
texture of their own - 114 texels over 1,700 pixels - and stay streaky next to the track's finer one; that is the
game's content.

## The fade at the draw distance

**It costs no draw distance.** With a draw distance above the original the game is made to draw 12 % beyond the
setting (`main_win.cpp`), and only that extra part fades (`MidVUnit::distance_fade_band`): at the set distance
everything is drawn whole, as without the option. At 100 % the game is left as it is and nothing fades. At the largest
setting, 600 %, the extra part is what is left up to the patches' limit of 650 % (8 % instead of 12 %).

**How far.** The setting went to 400 %; that was a bound in this program (the patches clamped it), not in the games.
The Cruis'n games project with a 1/z table whose last index is a 16-bit number in the instructions that test it
(4999 times the factor: 32,493 at 650 %, 32,767 is the most), so 650 % is their limit with these patches; Off Road
Challenge has no such bound and takes the same limit (`kMaxDrawDistance`, rom_patches.h). At 650 % the farthest
polygon is at 500,000 to 530,000 in the Cruis'n games (325,000 at 400 %), and 14 tracks of Cruis'n USA, 14 of
Cruis'n World and the 6 of Off Road Challenge were driven for 14,000 frames each by the test tool without a reset, a
crash or a full palette queue. Not played by hand at that distance; the CPU headroom the game programs give
(`MidVUnit`: four times the board's above 500 %) was not measured against a slow PC.

The games leave out an object whose nearest point is beyond a limit (80,000 in the Cruis'n games, 47,296 in Off Road
Challenge, times the draw distance; `MidVUnit::depth_far`). In the Cruis'n games a polygon is faded by its nearest
corner; in Off Road Challenge all polygons of an object by the object's nearest point, because what stands at its
limit is large (mountains) and must not be drawn in part. Faded means fewer of the polygon's pixels, in a 4 x 4
pattern of rendered pixels, which scaled down is a transparency; at 1x it appears at half the way instead.
In the Cruis'n games the effect is small: what lies at the limit is a few pixels large.

**San Francisco Rush, The Rock, Rush 2049** (25 December 2026). Here each object has a draw distance of its own, times
the setting, and nothing more is drawn for the fade (at 400 % Rush is near what a PC does): the last 15 % of the set
distance fade, at most what the setting adds to the object's own - within the cabinet's distance everything is whole,
and at 100 % nothing fades. (Tried at 100 % first: a row of houses across the road stood half see-through, because the
distance goes by the object's middle.) `Seattle::fade_object`, from the games' one drawing function (`hook_rush_draw`,
DrawObject; `hook_r49_draw`), which draws the directly drawn objects and those of the sorted list alike. The game
writes an object's triangles into the Voodoo's FIFO and they are drawn later: the object's fade goes with them as a
mark of five bits (`voodoo1_device::set_draw_mark`) - in free bits of the FIFO's register entries, beside the words of
the Voodoo 3's command FIFO - and arrives with the triangle (`voodoo_triangle_setup::mark`, word 62 of the GPU's
triangle, kVoodooFrag). Only the GPU renderer looks at it. Checked: the machine's memory is the same to the byte with
the fade and without after 2,300 to 3,700 frames in all four programs.

**California Speed has nothing to fade in**, so the switch is not shown there. Measured in four races (25 December
2026): the world has no draw distance; the track comes in sections, and in the pictures around the one change looked at
(`loading_sector`, 804918AC, on the bridge) no scenery appears; the cars are drawn at any distance, and a new one in
the traffic was put on the road at a depth of 7,700 to 15,000, where a car (some 20 wide) is less than one arcade
pixel.

**Off Road Challenge: the scenery is there up to the draw distance** (28 November 2026, evening). The user, with the
fade on: background objects "shoot in" - and, after a fade by time had been laid over that the same morning: these
are objects that should be there entirely and belong to the 600 %. Both were right. Measured (`--interp-new 1`, El
Paso at 600 %): the scenery of a whole piece of track - 60 to 120 objects - appeared in one picture, at 60,000 to
90,000 units, where the game draws up to 307,000. Two things in the game kept it out, and neither went with the
setting (OFFROAD_STATUS.md, "Draw distance"):

- the distance at which an object is switched on is kept as a square, and had been multiplied by the setting instead
  of its square: at 600 % the scenery came on at 2.45 times the original distance;
- the scenery of a piece of track exists only while the piece is in a window of a few pieces around the player (two
  ahead in most of El Paso), whatever the distances are. The window now goes by distance (`MidVUnit::offroad_window`),
  and the pool the objects' records come from is six times as long.

The fade by time (`offroad_fade_in`) is withdrawn: what comes into view at the draw distance fades in by its distance
as in the other games, and nothing appears in the middle of the picture any more (numbers in OFFROAD_STATUS.md).

## Supersampling

With an internal resolution above 1x, `render_scale` (main_win.cpp) raises it to twice the window's height, at most
twice the setting and at most 16x; a page stays one texture (16,384 pixels wide at most). The present pass averages all
rendered pixels that fall into a window pixel (`page()` in `kPresentFrag`, up to 4 x 4 reads) - before, one read picked
a few of them, which is why a high internal resolution on a smaller window still crawled. `--shot` saves the rendered
picture, so its size shows the scale in use (4x in a 960-row window: 2560 x 2000, 5x).

## Pictures in between (`MidVUnit::interpolate`, `src/machine/vunit_interp.cpp`)

**SWITCHED OFF since 11 December 2026.** The user: "wir haben Probleme mit den 60-Hz-Geschichten gehabt. Vielleicht
muessen wir das erstmal rausnehmen ... nichts loeschen, aber deaktivieren." One constant does it,
`VideoSettings::kInterpolateAvailable = false` (`config/settings.h`): the ini's `interpolate` is not taken, "Modern"
leaves it off, the launcher's box is grey and says so, the README says so. All the code below - the 2D pairing,
`interp3d`, the tween - is untouched and compiled; `--interpolate 1` on a game program still turns it on for work
on it, and setting the constant to true brings the option back as it was. Everything else stays (widescreen, full
models, draw distance, exact corners, depth test, shadows). The sections on the pictures in between describe the
state of 30 November 2026.

**Why.** In a race the games draw a new picture every second vblank: 29 pictures a second (30 with display sync at
60 Hz). The car stands still in the picture, the scenery moves in steps - in Cruis'n USA three to four times as far
per picture as in Off Road Challenge (a tester, 28 November 2026: "stuttering in the scenery", a headache; see
PERFORMANCE.md). The game cannot simply run at twice the rate: its sequences are counted in pictures ("Smooth frames"
in PERFORMANCE.md, withdrawn).

**What.** For each vblank between two pictures of the game a picture is drawn from the new picture's own polygons,
each corner part of the way from where it was in the picture before to where it is now. The game is not touched, no
pixels are invented, and the picture in between is rendered like any other. With s vblanks from one picture to the
next (2 in a race, up to 4) the display gets 1/s, 2/s ... of the way and then the picture itself: a new picture every
vblank, the newest s - 1 vblanks later than without (17 ms at 60 Hz in a race). Pictures that come every vblank, 2D
screens, cuts and pauses are shown as before.

**The first version (28 November, morning) was not good enough**, and the user said so after playing it: gaps that
pop up in all three games, blue lines, the opponents' wheels torn in Off Road Challenge, textures that warp, objects
at the roadside that wobble, hills one can see through, and Cruis'n World at 48.7 frames a second in fullscreen. My
tests had not found these: they compared pictures scaled down, and never with the user's settings. What follows is
the second version, built against two tests that do find them (below).

**How a polygon is known again.** By the CPU's registers when it arrives (`quad_tag`): the object and the polygon's
place in its model - Cruis'n USA and Cruis'n World AR0 and AR1 (in the loops for near objects the object lies on the
stack), Off Road Challenge the top of the stack and AR0 - with the texture's place; 2D pictures by routine, texture,
palette and texture corners. It is the same polygon only if as many polygons have that key as in the picture before
and its texture corners are the same. The sky's panels in Cruis'n World come from one place in the program for all of
them: a large polygon that is not found gets a second chance by its picture alone. `QUADDUMP=<file>` of the headless
tool writes every polygon with the registers; that is what the keys were chosen from.

**What is done with a polygon** (`interp_match`):

- *Found, and moving as a polygon moves*: each corner goes its own way. With the corners' depth known in both
  pictures (`quad_z`) it is the way of a point that moves evenly in space, not on the screen - half of the way a near
  corner has covered less than half of its distance on the screen. A corner at the place of a neighbour's corner with
  the same depth takes the neighbour's way, so the two stay joined.
- *A piece of a polygon the game has cut* at the near plane or the screen's edge: piece to piece, corners and places
  in the texture alike, while the game cuts it the same way in both pictures.
- *Turning* (a truck's wheel: its tread's polygons go round the axle, and half of the way straight across lies inside
  the wheel): the polygon keeps the shape it has now and is moved with its object's outline. Whether an object turns
  is decided for the object - most of its polygons turn on the screen, or it is as small as a wheel and its corners
  miss the places the outline's move would give them; a turning part inside an object that does not (a truck further
  away is one object, wheels and all) is found by its polygons' places in the outline.
- *Not found* (new in the picture, cut differently now, or one of the finer polygons the game draws a piece of road
  with once it is near): corners shared with neighbours go the neighbours' way; the others as the object's found
  corners nearest to them do, or as those shared corners do, or - at the picture's edge - as the found corners of
  anything nearest there do.
- *Gone* (in the picture before, not in this one: the ground that slid off the bottom edge, the wall that went out at
  the side): large polygons that reached beyond the edge are taken along, on from where they were, at their place in
  the drawing order.
- *What is laid under all of it* (28 November, evening; `interp_match`: `m_ip_mask`, `m_ip_under`; the backends'
  `draw_where`): whatever the rules above get wrong leaves a gap between polygons, and in the gap the backdrop
  showed - in Cruis'n World a band of sea right across the road in front of the car (the piece of road under the
  camera comes cut differently from picture to picture and was taken for new: it stood where the new picture has it
  while the piece before it was half way there), wedges of blue at the roadside, a strip of sky along the bottom edge
  in Off Road Challenge (the user: "blaue Sachen auf Hoehe des Autos, am unteren Bildschirmrand, in allen drei
  Spielen. Das muss unbedingt weg"). So: where the picture before had a solid polygon of the 3D world AND the new
  picture has one, the picture in between has no business showing the backdrop. There the new picture's solid
  polygons are painted first, where the new picture has them, and the whole scene over them: they show in gaps and
  nowhere else. Not where only one of the two pictures has something - that is an object's outline against the sky
  on its way, and filling it would make the outline jump ahead.
  The renderer does it with the depth buffer it already keeps for the drawing order (`occlude`): the picture
  before's polygons write a place there (the mask), the moved polygons of the picture in between another over it
  (the cover: what they hide need not be shaded), and the new picture's polygons pass where the mask is left. One
  more pipeline state in each backend, no shader. The backdrop itself is no part of mask or fill: the Cruis'n games
  lay it with rectangles along the screen's sides (`screen_rect`), Off Road Challenge with its 2D routine.
  Before this there was a narrower rule (large polygons at the picture's edge or placed by estimate, laid under
  everything wherever nothing covers them): enough for the bottom edge, not for a gap in the middle of the road.

**How it is drawn.** Everything sent to the renderer for a page since the game began to draw on it is recorded (the
polygons in their batches, the CPU-drawn rows, the cleared margins). The picture in between goes on a third page of
the renderer (`VideoOptions::interpolate`): the record again with the corners moved, and with the palette and textures
the picture was drawn with (the game changes them from picture to picture - Off Road Challenge's opponents flickered
between two looks).

**When.** The game sends a picture and then waits for its turn. The polygons are found and the first picture in
between is drawn a vblank ahead (`run_frame`, at the line the picture is taken at, right before the game swaps the
pages), while the renderer has nothing else to do and before the game computes the next picture. If the game then
does not swap, adds to the picture or changes its pace, the work is done again at the swap (`interp_flip`). Before,
the matching, the game's own work and the drawing of two scenes all fell into one sixtieth of a second and the next
had none: with 8x, 21:9 and 600 % draw distance that did not fit. The matching's maps are flat tables that keep
their memory (`IpMap`): 4.9 ms a picture with `std::unordered_map`, 2.0 ms now in Cruis'n World at 600 %.

**The two tests** (switches of a game program; pictures by `--shot-seq`, compared by script):

- `--interp-t 1`: every picture in between drawn at the end of its way must be the game's picture
  (`--interpolate 0`).
- `--interp-t 0.001`: every picture in between drawn at the start of its way should be the picture before. What
  differs is what the matching gets wrong, at twice the size it has on the display - a hole, a polygon in the wrong
  place, a part painted over. This is the test the first version never had.
- `--interp-log <frame>` writes every polygon with where it comes from, `--interp-new 1` every object new in a
  picture; `recomp.log` gets the share of polygons found and this thread's time for matching and drawing.
- `--interp-fill 0`: without what is laid under the moved polygons. The same run with and without, picture by
  picture: where the two differ, the picture in between had a gap - that is the measure of how much the matching
  leaves open (results below), and with it on, nothing of it shows.

**Results** (28 November 2026, the user's own video settings from `D:\MidwayVUnit\cruisn.ini` - OpenGL, 21:9,
draw distance 600 %, fade, perspective, soft shadows, car depth, HUD at the edges - in a window, at 4x for the picture
comparisons and at 8x with supersampling for the timing):

- *End of the way = the game's picture*: 12 consecutive frames per scene. Differing pixels per picture in between, of
  5.7 million: Cruis'n USA race 6,900 to 11,100, attract 3,700 to 6,100; Cruis'n World 4,500 to 7,000; Off Road
  Challenge Mojave 70 to 350, El Paso 10 to 31. Not zero; what the remainder in the Cruis'n games is was not found.
- *Start of the way = the picture before*, pixels that differ strongly (by more than 96 of 255 in a channel):

  | | first version | now |
  |---|---|---|
  | Off Road Challenge, Mojave, start (8 pairs) | 2.67 % | 0.26 % |
  | Off Road Challenge, El Paso (7 pairs) | 5.16 % | 0.23 % |
  | Cruis'n USA, attract (7 pairs) | 9.65 % | 3.04 % |
  | Cruis'n USA, race (8 pairs; first number: half way through the work) | 1.59 % | 0.70 % |
  | Cruis'n World, race (7 pairs; likewise) | 1.51 % | 0.93 % |

  Over 100 frames of a race each (49 pairs): Off Road Challenge, El Paso 0.14 % on average and 0.40 % at most;
  Cruis'n World 0.81 % and 2.8 %; Cruis'n USA 0.48 % and 3.3 %. The worst pairs were looked at, enlarged: in
  Off Road Challenge what is left is the ground's texture and the clock's digit; in the Cruis'n games the cases
  under "still wrong" below, and a waving flag (its picture changes).
- *By eye*: enlarged sheets of consecutive frames - the opponents' trucks at Mojave's start (the wheels are whole
  and on the trucks), El Paso's ground, Cruis'n World's road in front of the car, Cruis'n USA's attract drive: no
  blue lines or areas in the last ones.
- *Timing at 8x with supersampling, 45 seconds of a race each, in a window on this PC (RTX 3060, 60 Hz)*:

  | | frames over 1.25 x the median time | presented frames shown for exactly one refresh | matching, ms a picture | drawing, ms |
  |---|---|---|---|---|
  | Cruis'n World, first version's schedule | 1,269 of 3,353 (frames of 9 and 24 ms in turn) | not recorded | 4.9 | 1.3 |
  | Cruis'n World, now | 209 of 2,458 | 2,455 of 2,458 | 2.2 (1,197 of 1,355 a vblank ahead) | 1.2 |
  | Cruis'n USA, now | 0 of 2,460 | 2,459 of 2,460 | 1.5 | 0.3 |
  | Off Road Challenge, El Paso, now | 0 of 2,447 | 2,446 of 2,447 | 0.5 | 0.1 |

  In Cruis'n World the frame times still vary (99 % below 24.5 ms: the program waits for the renderer in turn), but
  the display got a new frame at all but three refreshes. Whether that holds in fullscreen at 3440 x 1440, where the
  user saw 48.7 frames a second with the first version, is not measured.
- *Vulkan*: Cruis'n USA and Off Road Challenge run with it; of 8 consecutive frames the 4 game pictures are those of
  OpenGL, the 4 in between differ in 180 to 1,260 of 5.7 million pixels. Its timing was not measured.
- *After the user's second report (28 November, evening: blue at the bottom edge beside the car in all three
  games), the final package, same settings*:
  - Gaps in the pictures in between, measured as described above (120 frames of a race, 5.7 million pixels a frame),
    without what is laid under them:

    | | gap pixels a frame, mean | frames with 500 or more | worst frame |
    |---|---|---|---|
    | Cruis'n World | 3,046 | 49 of 120 | 191,237 (the band of sea across the road) |
    | Off Road Challenge, Mojave | 2,616 | 17 of 120 | 152,492 (sky along the bottom edge) |
    | Off Road Challenge, El Paso | 50 | 5 of 120 | 1,551 (a seam) |
    | Cruis'n USA | 67 | 5 of 120 | 892 |

    With it, every one of these pixels shows the new picture's polygon instead of the backdrop. Looked at, enlarged,
    for the worst frames of each game: the band, the wedges at the roadside, the hole in a hedge, the strip of sky
    and the seams are gone. A search for backdrop colour that is in one frame and not in its neighbours then finds, in
    Cruis'n World, one guard rail's segment missing from one picture in between (below) and posts passing in front of
    the sea; in Cruis'n USA nothing but a purple car.
  - Cruis'n USA's own pictures had the same blue without any picture in between - the verge beside the road missing
    in the margins: see "The wide picture's sides" below. Before: 7 of 58 consecutive pictures of a drive with a hole
    of 3,900 to 23,800 pixels (at 4x); after: none.
  - Start of the way = the picture before, strong pixels: Cruis'n USA race 0.33 % (0.70 % in the morning), Cruis'n
    World 0.94 % (0.93 %), Cruis'n USA attract 2.68 % (3.04 %); Off Road Challenge Mojave 0.40 % and El Paso 0.32 %
    with four to ten times the polygons of the morning (0.26 % and 0.23 % then) - the largest block is the truck's
    shadow, which changes its shape from picture to picture when the truck is in the air.
  - End of the way = the game's picture: as in the morning (Cruis'n USA 6,900 to 11,100 pixels, Cruis'n World 4,500
    to 7,000, Mojave 84 to 296, El Paso 11 to 34).
  - Timing at 8x with supersampling, 27 seconds of a race each: a new frame at every refresh in all four runs
    (Cruis'n World 2,457 of 2,457 presented frames shown for one refresh, Cruis'n USA 2,458 of 2,458, El Paso 2,449
    of 2,449, Mojave 2,446 of 2,448). Frames over 1.25 x the median time: Cruis'n World 248 of 1,598 (99 % below
    24.5 ms, as before), the others none. Matching 2.3 / 1.6 / 1.1 / 1.0 ms a picture, drawing 1.2 / 0.3 / 0.1 / 0.1.
  - Vulkan: Cruis'n World and Off Road Challenge (Mojave), 12 frames each that include the worst gaps: the game's
    pictures are OpenGL's, the pictures in between differ in 21 to 197 pixels; with and without what is laid under
    they differ in the same 191,237 and 152,492 pixels as OpenGL's.
- **Not tested:** fullscreen (the user's report was about fullscreen), any display, a played race.

**Third pass: under the car** (28 November, night). The user, with the gaps filled: "Deine Methode ist offensichtlich
nicht sicher. Es gibt immer noch jede Menge Glitches unter dem Auto hauptsaechlich (also unterer Bildschirmrand)." My
measure had been whether the backdrop shows - not whether what is drawn there is in the right place. Looked at for
the lower 40 % of the picture alone with the start-of-the-way test (`--interp-t 0.001`), five faults, all of the
method, none of the games:

- *The road's pieces under the car* (Cruis'n games). The ground near the camera is cut into pieces by the games, in
  another way in every picture. Piece to piece only fits while the cut stays the same; otherwise the pieces were
  placed by estimate, and the lane's lines stood 40 pixels off in every other picture. Now a piece's corners are
  looked up by their places in the polygon's texture in the picture before's pieces of the same polygon (step 0 of
  `interp_match`): exact however it was cut.
- *The tyres* (all cars, Cruis'n games). A car's wheels turn by the tread's polygons moving a step round the tyre;
  some are known again by their names (and were moved back along the tyre), some are not (and stood where the new
  picture has them): the lower part of the tyres was open, the road showing through. An object no larger than a car
  whose found corners go one common way now moves as a whole (`Obj::solid`); what does not go that way keeps its new
  shape and goes with the car.
- *The car ahead cut off at the bottom.* The games paint back to front by object, and the order of a car and the
  piece of road it stands on changes between two pictures; half of the way back the road still reaches the car and,
  painted after it, lay over its lower half. A solid polygon that comes after an object now, came before it in the
  picture before and does not touch it in the new picture is painted before the object where it touches it on the
  way (`m_ip_pull`, the backends' `draw_over`; the painting order per quad is `m_ip_rank`).
- *The shadow under the truck gone in every other picture* (Off Road Challenge; shadows and cars in the others).
  Ground that had left the picture is taken along at its place in the order - but that place was counted in the
  record's order, in which shadows and cars lie behind their batch's quads: the piece of ground came after the
  shadow it had lain under. Now before every shadow and car that was painted after it in the picture before.
- *Objects at the roadside a few pixels off* (barriers, barrels: the "wobble"). Near the camera at speed they go
  more than 100 pixels a picture, farther than a found polygon was believed to go, and were placed by estimate. A
  polygon found by its name but too far away is believed after all if it went as the found polygons around it did;
  an object none of whose polygons was found is looked for by its model (the same pictures on its polygons) near
  where it should have been; and what leaves the picture within 160 pixels of its edge is taken along like the
  ground (it was missing half a step early).

  | start of the way = the picture before, strong pixels | whole picture: before | now | lower 40 %: before | now |
  |---|---|---|---|---|
  | Cruis'n USA, race | 0.33 % | 0.13 % | 0.76 % | 0.22 % |
  | Cruis'n World, race | 0.94 % | 0.55 % | 2.87 % | 2.07 % |
  | Off Road Challenge, Mojave | 0.40 % | 0.30 % | 0.45 % | 0.18 % |
  | Off Road Challenge, El Paso | 0.32 % | 0.16 % | 0.80 % | 0.29 % |

  What is left in Cruis'n World's lower part, looked at pair by pair: the tread of the player's tyres and the exhaust
  flames (their pictures change with every picture of the game: no fault), and at the right edge a barrier or barrel
  that is missing or a few pixels off in three of six pairs, and the guard rail's picture slid along the rail in two.
  The end of the way is still the game's picture (the same numbers as before).

**Which build the reports were about, and a fault of the third pass** (28 November, late). The user's reports of the
evening - blue stripes below the car, the bridge of Cruis'n USA's first track "copied once more" - were made with the
package of 14:17 (the program files in `D:\MidwayVUnit`; nothing had been started from `RELEASE`): the version
before the gaps were filled. Run here on that bridge (0:45 into the race, 100 pairs at the start of the way): a
rectangle of sea under the car where the road is, 1.24 % strong pixels on average and 7.0 % at most; the final
package 0.61 % and 3.7 %, no backdrop under the car.
The third pass had a fault of its own, found by the search for backdrop colour and not by the short tests: a
triangle of ground that reaches 2,500 pixels beyond the picture got that corner's way from a plane continued out
there, and swept across the picture as streaks in two frames of 120. A corner outside the picture now goes as the
picture's edge nearest to it does, and no estimate may carry a corner farther than half the picture is wide.
Since then the start-of-the-way test runs over 120 frames a scene, not 16: Cruis'n World 0.47 % strong pixels on
average (0.81 % in the morning), Cruis'n USA 0.38 % (0.48 %), Off Road Challenge El Paso 0.11 % (0.14 %), Mojave
0.46 %. The worst pairs, looked at: a car right beside the player that changes its pose (Cruis'n USA), a slab of
pavement across a car in one pair of 60 (Cruis'n USA; the rule for the order did not take it), a banner at the
picture's edge that is very near (Off Road Challenge), a waving flag (its picture changes), and on the bridge the
railing next to the car, bent for one picture in between - what is that near goes 300 pixels a picture.

**Frame by frame** (`main_win.cpp`, Exotica `main_zeus2_win.cpp`; the user asked for it to photograph faults): Pause holds the game and lets it go
on, F10 shows the next frame - the game's or one in between - and holds, F12 writes the frame on display to
`screenshots\frame_0001.png` ... beside the program. Tried in Cruis'n World with the keys sent as window messages.

**The user's screenshots of 28 November, evening** (the new build, fullscreen, 8x with supersampling; F12 pictures in
`D:\MidwayVUnit\screenshots`). What each showed and what became of it:

- Cruis'n World, a lane line with a kink and a seam at the bottom right; the cliff beside the road made of panels
  whose pictures do not meet (during a spin); a strip of the verge's picture in the road at the bottom edge: the cut
  polygons' textures without their depth - "The ground and the walls right at the camera" above. A piece of a cut
  polygon now also has its depth in the pictures in between (`quad_tag`). Not reproduced by me scene for scene (the
  user drove; the autopilot does not spin): the same race frames before and after show the lane lines straight where
  they were bent, and the start-of-the-way test is unchanged (whole picture: World 0.49 % against 0.48 %, USA 0.43 %
  both, El Paso 0.11 % against 0.14 %; lower 40 %: World 1.47 % against 1.42 %, USA 1.32 % against 1.33 %). The small
  rise in World's lower part: a piece in between is drawn with the new picture's depths at the old picture's corners.
- A piece missing in the mountain at the top left during the spin: reproduced in kind on 29 November with the
  wheel thrown from side to side (`--swerve`), fifth pass below - large things right at the camera that were not
  known again. A gate that shows no picture in between when too much of the picture is unknown was measured and
  dropped: the area that is not found or lost is as large in ordinary driving (up to 0.4 of the picture in the
  Cruis'n games, 0.98 in Off Road Challenge) as in the faulty pairs (0.3).
- Off Road Challenge, the ground at the bottom right changing its texture from one picture to the next: the halved
  polygons above. Their depth is put back since 29 November; the coarse texture of the off-track ground stays.
- Off Road Challenge, a truck seen through a hill at the horizon: FIXED on 29 November 2026, and it was a fault of
  the port. I had first put it down to the game ("paints back to front by object, no depth buffer") without
  running the scene with the original's settings; the user said the original does not do it, and the measurement
  agreed with them. The game sorts its pieces of ground by distance and paints a truck after an anchor among them,
  chosen anew in every picture: of the pieces whose sphere the truck stands in, the one with the smallest number -
  and an object behind the camera has a negative one. The game switches such an object off 4,000 to 6,000 units
  behind the camera; my patch of 28 November (wide picture or longer draw distance: objects behind the camera stay
  on for 60,000 units, so that a mountain in the margin is not gone) left a large piece of terrain on, it became
  the anchor of the trucks ahead, and they were painted after all the ground in front of the camera. Three hooks
  (`MidVUnit::setup_offroad_hooks`, "The drawing order of what stands on the ground"): an object the game itself
  would have switched off is no anchor. Measured with the new test `--interp-order 1` (a car's rows painted over
  ground that is nearer than the car; El Paso, 3,600 frames, the user's settings): 27 pictures with a truck up to
  90 % over nearer ground before, 10 pictures with at most a third after - which is what the game does by itself
  with the original's settings (4:3, 100 %: 7 pictures, a third; two to five rows of a truck's wheels at a crest,
  because it is painted after the piece it stands on). The other five tracks and four tracks each of Cruis'n USA
  and Cruis'n World: no more than with the original's settings (in the Cruis'n games what the test still names is
  the player's own car when the camera dips behind a bump, with either settings).
  The rule this leaves: "that is how the original is" is a claim to be measured with `--preset original` (and a
  graphics renderer: `--backend opengl`) before it is said. (The runs called "the original's settings" above had
  `--draw-distance 100 --aspect 4:3 --no-lod 0` - and `--no-lod` switches the full models ON whatever follows it:
  they were 4:3 at 100 % with full models.)

**Fourth pass: what the start-of-the-way test still showed** (29 November 2026; the user, told what the remaining
numbers were: "Dann mach das besser, wenn es noch offen ist"). The worst pairs of the scan, looked at one by one;
five causes, all of the method:

- *A car right beside the camera in another pose for one picture* (Cruis'n USA, 3.3 % of the picture). The game sends
  a car that reaches out of the picture cut, from another loop, and a cut polygon had another name than the whole
  one (and is no car to `car_depth`): at each change between whole and cut nothing of the car was found, and it was
  placed by estimate in its new pose. Step 0 of `interp_match` now lets the whole polygon of the picture before
  stand in for its pieces and the pieces for the whole one (places in the texture, as between pieces).
- *A slab of pavement across the car parked on it* (Cruis'n USA). The slab and the car change places in the game's
  order while the slab lies under the car in both pictures; the rule of the third pass left such a pair alone because
  the two still touch in the new picture. A found polygon that has changed places with an object is now painted
  before it on the way (step 4), touching or not: what stands on the ground hides it.
- *An object missing on its way out of the picture* (Off Road Challenge, a cactus at the left edge; barriers). Only
  single large polygons were taken along, and only if their place by now - by the ground's way - is outside; what
  stands upright near the camera goes farther than the ground. An object of the picture before nothing of which was
  found, whose name is not in the new picture and none of whose pictures is on a polygon of the new picture that was
  not found (then it is there under another name) has left: it is taken along in one piece (step 3; cars too).
- *One corner of a polygon sent twice as far as the others* (Cruis'n World, a triangle of the verge over the sea
  behind the guard rail). A polygon not found, nothing of its object found, some of its corners on corners of found
  polygons: the remaining corners went by the object's outline. They now go as the polygon's own known corners say
  (their way, turn and growth; step 2) - bounded: no more than half or twice the size, a fifth of a right angle, and
  a corner farther from the known ones than twice their distance takes the nearest one's way (unbounded, the first
  try swept a wedge of the verge across the guard rail in another pair).
- *Whole objects found by name but farther away than a polygon is believed to go* are believed if their polygons go
  one way and that way is shorter than the object is large (step 1b). Cruis'n games only: in Off Road Challenge the
  record of a banner along the track is taken by the next banner, which is also a large object found not far away -
  believed, a banner stood twice in the picture (found by the second set of scenes; the way's direction does not tell
  the two apart).

  | start of the way = the picture before, strong pixels | mean before | now | worst pair before | now |
  |---|---|---|---|---|
  | Cruis'n USA, race (2700) | 0.43 % | 0.36 % | 3.28 % | 0.89 % |
  | Cruis'n USA (2250) | 0.35 % | 0.30 % | 0.74 % | 0.67 % |
  | Cruis'n USA (3400) | 0.83 % | 0.45 % | 8.47 % | 2.08 % |
  | Cruis'n World, race (2700) | 0.48 % | 0.35 % | 1.85 % | 1.80 % |
  | Cruis'n World (2250) | 0.19 % | 0.14 % | 0.62 % | 0.53 % |
  | Cruis'n World (3300) | 0.18 % | 0.18 % | 0.72 % | 0.36 % |
  | Off Road Challenge, El Paso | 0.14 % | 0.10 % | 0.89 % | 0.25 % |
  | Off Road Challenge, Mojave | 0.42 % | 0.40 % | 1.87 % | 1.89 % |
  | Off Road Challenge, track 3 | 0.41 % | 0.40 % | 1.47 % | 1.44 % |

  Lower 40 % of the picture: Cruis'n World 1.42 % -> 0.87 %, Cruis'n USA 1.33 % -> 1.08 %, El Paso 0.29 % -> 0.26 %.
  The user's settings in a window at 4x; `scan2.sh` (the three race scenes) and `scan3.sh` (six others, run to find
  what a change breaks elsewhere - it found the banner) in the test notes. What the worst pairs show now is what
  changes with every picture of the game and is no movement: a waving flag (World's 1.8 %), tyre smoke and sparks,
  the HUD's numbers, the tread of the tyres; and the body of the player's car bent in a crash (USA, 0.9 %).

**Fifth pass: every track, and the wheel thrown from side to side** (29 November 2026; the user: "Bitte arbeite
alles Fehlende ab und gehe auch durch andere Level, um Fehler zu finden"). Two new tests: `levels.sh` (all 14
tracks of each Cruis'n game and the 6 of Off Road Challenge, 40 frames each, start of the way) and `--swerve n` of a
game program (from that frame the wheel goes hard to one side and back, 50 frames each: the car leaves the road,
slides and turns - the user's spin, which the autopilot never did). What they found:

- *The far-object rule of the fourth pass took pieces of cut polygons* (Cruis'n USA, track 8: a slab of ground over
  the canyon's wall, 7.5 % of the picture; my fault of the day before, not in any of the nine scenes). A cut
  polygon's n-th piece is another part of it in every picture; the rule is for whole polygons only now.
- *A tree one drives through* (the swerve, Cruis'n USA: a quarter of the picture in three pairs). Such a thing is
  one picture on a board; it fills the screen one picture after it was a third of it, is cut by the game in one
  picture and whole in the next, and has another name in every picture. Three rules for it: step 1 believes a whole
  polygon found by name that has kept its shape and grown by a quarter or more; step 1b takes an object under
  another name that is many times as large as before, if it was the largest of its model and lay where the large
  one lies; step 1c finds a large object nothing of which was found by its texture alone (the pieces of a cut board
  have other corners in the texture) and places its corners as step 0 places pieces - only cut-out pictures (a
  texture with see-through texels) of at most 8 polygons that stood in the picture, or of at most 4 if they
  reached far out of it. Each of these limits is a fault found: without the first the verge's pieces, taken for
  each other, lay over the road (Cruis'n USA track 6, 11 % of the picture; found by the second run over all
  tracks), without the others a segment of guard rail taken for another filled a third of the picture (Cruis'n
  World's race; found by the nine scenes).
- *The same tree on its way out*: a cut object can be gone too if it is such a cut-out picture of a few polygons
  (by its texture; the ground, cut anew in every picture, never is), another one of its kind far down the road
  does not keep it (only a polygon of like size does), and such a thing that reaches the picture's bottom edge goes
  behind everything that was painted before it, not before the first polygon painted after it (the order of the
  rest changes; the tree was painted over again).

  | start of the way, strong pixels | mean before | now | worst pair before | now |
  |---|---|---|---|---|
  | Cruis'n USA, the swerve (160 frames) | 1.19 % | 0.48 % | 23.5 % | 1.8 % |
  | Cruis'n World, the swerve | 0.55 % | 0.43 % | 2.0 % | 1.7 % |
  | Off Road Challenge, the swerve | 0.21 % | 0.21 % | 0.9 % | 0.9 % |
  | Cruis'n USA, race (2700) | 0.36 % | 0.31 % | 0.89 % | 0.89 % |
  | Cruis'n USA (2250) | 0.30 % | 0.24 % | 0.67 % | 0.51 % |
  | Cruis'n World, race (2700) | 0.35 % | 0.29 % | 1.80 % | 0.92 % |
  | Cruis'n World (3300) | 0.18 % | 0.16 % | 0.36 % | 0.35 % |
  | Off Road Challenge, Mojave | 0.40 % | 0.30 % | 1.89 % | 1.85 % |
  | all 14 tracks of Cruis'n USA, mean | 0.34 % | 0.27 % | | |
  | all 14 tracks of Cruis'n World, mean | 0.25 % | 0.25 % | | |
  | all 6 tracks of Off Road Challenge, mean | 0.38 % | 0.25 % | | |
  | all 34 tracks: the mean of their worst pairs | | | 1.11 % | 0.61 % |

  ("before": the state after the fourth pass. The other scenes of the nine are unchanged; no track is worse by
  0.03 % in the mean or 0.2 % in its worst pair. Cruis'n USA track 8 7.5 % -> 0.6 %, Off Road Challenge track 5
  11.0 % -> 1.3 %.) What the tracks' worst pairs are now, above 1 %: Cruis'n USA track 1, 2.1 % - the player's car
  pitches 46 pixels over a bump, 15 of its 90 polygons are not placed and stay where the new picture has them, a
  panel beside the car for one picture in between (open; letting such a polygon go the car's own way where the
  estimate fails was tried and changed nothing: the car is not taken for one that moves as a whole there); track 9,
  1.3 %, tyre smoke; Cruis'n World track 0, 2.1 %, the fine timbering of a house front half a pixel off; Off Road
  Challenge track 5, 1.3 %, a wall right at the camera.

  The package of this state: OpenGL and Vulkan give the same picture to the pixel in all three games (one race
  frame each, with the Off Road ground's depth), the picture in between at the end of its way is the game's picture
  but for 0 to 1,100 of 5.7 million pixels, `identity.sh` passes on the modules.


**What is still wrong, plainly.**

- *The order of two objects changes between two pictures* (the game paints back to front by object): handled for
  a solid polygon and an object it does not touch in the new picture (the road and the car on it, third pass above).
  Two objects that overlap in both pictures and swap - one car passing another - still get the new order with places
  half way.
- *Very near objects at the picture's side* (a barrier 300 pixels from the camera, 200 and more pixels a picture):
  missing or a few pixels off for one picture in between, in about half of the pairs in which one is there.
- *A car that changes its model* - bent in a crash - is moved in its new shape (Cruis'n USA, one pair in fifty).
- *Particles, flags, tyre treads, the HUD's numbers*: their pictures change with every picture of the game; the
  picture in between has the new ones.
- *A large object that comes into the picture at the side* can be there a sixtieth of a second early (Cruis'n World).
- *A single object in the wrong place for one picture in between*: one segment of a guard rail in 120 frames of
  Cruis'n World - the sea behind it shows where the segment should be. Its texture has transparent texels, so it is
  not among what is laid under the moved polygons (a picture with holes laid under itself would show twice).
- *A shadow that changes its shape* (a truck in the air) is not found again and stands where the new picture has it.
- What is cut where the game cuts stays in steps of a whole picture; the HUD's numbers change with the game's
  picture, so half a step early.
- Fullscreen was not measured (it takes the user's display); linked play and texture packs were not tried with it.
  Nothing was played by hand.

## Presets (`Settings::apply_preset`, 29 November 2026)

The user: the enhancements are settings - "dass jemand, der das absolut Originale moechte, das auch spielen kann,
aber wir wollen die Spiele auch ein bisschen in die moderne Welt holen". Two buttons at the top of the launcher's
Video page (and of the game's options menu), `--preset original | modern` on a game's command line:

- **Original**: 4:3 at 512x400 from the software renderer, the HUD in the middle, draw distance 100 %, the game's own
  models, shadows and textures, no perspective, fade, exact corners, depth test or corrections
  (clean sky, clean cut-outs, car parts by depth), no display sync, the cabinet's timing with its slowdowns
  (`steady_cadence = false`), rubber band 100 %.
- **Modern**: all of those on, draw distance 400 % (600 % until 18 Dec 2026), full models, soft shadows, HUD at the edges (supersampling until 25 Dec 2026: it is in no preset now, both switch it off); 4x
  if the resolution was 1x, a graphics renderer if it was the software one. The aspect stays as it is (the widescreen
  content is on and shows with a wide aspect).

Neither touches window, monitor, sound, controls or the picture-tube look, and every switch can be changed after.
The button of the preset the configuration has is lit.

Since 13 December Display sync is in neither preset and both set it off (the user: with it the game does not run at
its own speed); "Modern" sets the steady game timing. From 29 November to then "Modern" set Display sync on. Before,
"Original" switched both off and "Modern" left them as they were: after trying one and then the other the
pictures in between ran without display sync, and about every thirteenth game picture stood for three refreshes
instead of two - the user's "der Hintergrund in Offroad ist NULL smooth" (their `recomp.log`: "display sync off"
in both Off Road sessions). Measured in 90 s of Off Road Challenge: `display frames per game picture 2:2265 3:173`
without display sync against `2:2527 3:0` with it. The launcher's help for the pictures in between says so now.

What "Original" still changes in the game (`ROMPATCH_LOG=1`, `OFFROADHOOK_LOG=1`): Cruis'n USA two repairs of the
program (the list unlink that returned with AR1 pushed, the debris sort's search limit), Cruis'n World three (the
code checksum, without which nothing else works; the attract text's palette; the garage's counter, which belongs to
this machine's drawing time), Off Road Challenge none; the wait loops are skipped in all three. No patch of the
picture. Measured: the software renderer is the reference (the same as MAME's to the pixel, see "Against MAME");
OpenGL with the same preset at 1x differed from it in 0.3 % (Off Road Challenge) to 0.9 % (Cruis'n USA) of a race
picture's pixels - taken for "pixels at polygons' edges, which the graphics card decides differently" until
11 December 2026, when it turned out to be a fault of the shader (a row and a column of every polygon; "Against
MAME"). The preset still takes the software renderer. Cruis'n World's
two runs could not be compared pixel by pixel: with the cabinet's timing its frames are not the same from run to
run. Not looked at: the launcher's page itself (its window is drawn by OpenGL, which a window capture does not see).

## The camera behind the car (`MidVUnit::camera_hook`, 26 December 2026)

Issue 17: in views 2 and 3 of Cruis'n USA and Cruis'n World the background jerks sideways, while view 1 is smooth. The
camera looks where the car travels, and the games round that angle three times: `_SINE` / `_COSI` (1/1024 of a turn,
0.35 degrees) make the car's motion of its direction, `ARCTANF` looks the motion's angle up in a table of 128 steps to
45 degrees, and `_SINE` / `_COSI` round once more for the camera's matrix. So the matrix stood still for several
pictures and then turned by 0.35 degrees, several pixels at the horizon. View 1 blends each matrix with the last one.

With `smooth_camera` the exact angle (the car block's direction of travel, through the game's own smoothing of 0.2 a
picture) is kept beside the game's. While the 3D world is drawn the camera has the exact matrix and stands exactly
behind the car by that angle; afterwards the game gets its own matrix and place back. The sky gets the rest that is
missing to the exact angle on top of `subpixel`'s fraction. The places are found by their instructions (USA 4.4 / 4.5,
World 1.3 / 2.4 / 2.5); the hooks lie where blocks begin anyway, so modules made before have them.

Measured: how much the turn changes from one picture to the next, 450 pictures of a race with the autopilot -

| | the game's matrix | exact |
|---|---|---|
| Cruis'n USA 4.5, view 2 / view 3 | 0.176 / 0.181 degrees | 0.036 / 0.036 |
| Cruis'n World 1.3 / 2.4 / 2.5, view 2 | 0.175 / 0.176 / 0.194 | 0.041 / 0.033 / 0.042 |

(what is left is real: bends and knocks). A bend that turned by 0.70, 0.35, 0.70, 0.35, 0.35, 0 degrees turns by 0.64,
0.63, 0.59, 0.52, 0.40, 0.27. In pictures of the game program (21:9, 2x) the sky follows the exact angle to 0.06 pixels.
With the option off memory, picture and sound are the same as before, bit for bit. With it on the way the game drives
is not touched, but a race is not bit for bit the same one: how long the drawing takes the processor changes a little.

**Pictures looking backwards** (v0.7.0; the user, 26 December, World's Egypt right after the start). `c3x_float`, which writes
the exact matrix in the processor's number format, rounded 0.99999999 up into the sign bit: -1. So whenever the car went
within 0.0137 degrees of one of the map's axes the camera looked back for that picture - in Egypt four times in the first
seconds, on China's wall for some 40 pictures on end, on the attract mode's Tower Bridge for 130 (five seconds). Counted over
9,000 frames with the autopilot, all 14 tracks each: ten of World's (1 to 10 pictures, China 46), three of USA's (two each).
Corrected in `c3x_float`, with the same carry at
negative numbers just beyond a power of two and numbers too small for the format; seven million values against the exact
ones: worst relative error 6e-8. The same 28 races after it: none.

Off Road Challenge does not have the fault: its camera's matrix turns evenly by itself (3.06, 2.77, 2.46, 2.16, 1.91
degrees a picture in a turn).

## Exact polygon corners (`MidVUnit::subpixel`, `quad_points`, 29 November 2026)

The games compute a point's place on the screen as a float and send it to the drawing hardware as a whole pixel,
rounded down. At the cabinet's 512x400 that is all there is to show. At four or eight times the resolution every
corner still jumps by a whole arcade pixel - four or eight pixels of the picture - from one picture to the next:
edges tremble, a kerb is a staircase, and what stands at the roadside wobbles as it comes nearer (the user,
28 November: "so 'ne Art Warping, wie man es von PlayStation kennt"). With the option the corners lie where the game
computed them.

- **Cruis'n USA, Cruis'n World**: the float is still there - the list of projected points that `quad_z` reads the
  depth from holds x and y as floats, and the pixel sent is exactly the float rounded down (measured: every corner
  has a point that rounds down to it). Corner v of a polygon is point v. Before this was known the first point
  within a pixel was taken: for a polygon thinner than a pixel that was the same point for two corners, the polygon
  became a line, and the sky showed between the far strips of the road (and the depth came from the wrong corner
  until then - also for the textures' perspective). The polygons the game cuts are looked up by their place, one
  point per corner.
- **Off Road Challenge**: nothing is left of the float. The projection loops put a point's place in the camera's
  space into the list, compute the place on the screen from it and store that, rounded, over it. A hook at each
  loop's RPTB does the same sum for all the points of the run before the loop runs (`offroad_points`: rotation,
  translation, the table of factors with the loop's own limits of the index) and keeps the floats by the point's
  address. There are fourteen such loops (1.63): twelve alike (1DA0, 1E20, 1E40, 1E80, 1EC0, 1F00, 1F40, 2300,
  2360, 25C0, 27A0, 2840 - the last with the rotation at AR4), one for small far objects (1DE0), and one that
  projects single points of a model anew with a height added to each (2380: a truck's wheels on their springs).
  And two lists of points: the CPU's own RAM, and a second one in the game's RAM that the cut-out pictures are
  projected into and three more senders read (26F8, 274C, 27E2). The halved ground at the camera (`pieces_flush`)
  takes the exact places of the corners it finds and the same fractions between them. A corner whose float does not
  round down to the pixel the game sends keeps that pixel's middle.
  (The first version knew eight loops and one list, and counted wrongly: it reported 96 % of the polygons and "99.8 %
  of the corners" where 5 to 12 % of the corners - all cut-out pictures and the wheels of the truck one drives -
  were still on whole pixels. The user asked for at least 99 %; the count below is by corners.)
- The polygons are no longer made a little larger towards the right and the bottom (the rule for corners on pixel
  centres): neighbours share their corners exactly.

Measured (`--subpixel-log 1`, the user's settings, 21:9 at 600 %, every 300 frames of a drive): corners at their
exact place, of all corners of the 3D world's polygons - Cruis'n USA 100.00 %, Cruis'n World 99.99 %, Off Road
Challenge 99.95 to 100.00 % on four tracks in a race and 99.71 % in the one stretch where the autopilot left the
track for the open ground (120 polygons a picture; what is missing there are corners of the halved ground). Not in
that count: the upright rectangles without a depth - the tiles of the sky, which the games themselves place by
whole pixels (Cruis'n World turns the heading into a whole number of pixels before it places them), and the ground
this program lays under them in the margins of a wide picture (`world_backdrop`, 60 a picture in Cruis'n World:
they stand still). Counted with them Cruis'n World was at 94.8 % - the number first reported, which the user
rightly asked about: it said nothing about the 3D world.
Still on whole pixels, then: the 2D pictures (the sky: below).
Seen: the kerb of Cruis'n USA's first track is a line instead of steps, the far cars have their shape; a test for
new colours that are nowhere near in the picture without the option (cracks would show the backdrop: `cracks.py`
in the session's scratchpad) finds 5 to 340 pixels of 5.7 million in six pictures of each game, all of them details
of cars and lane lines.

### The sky between its whole pixels (same setting; 29 November 2026)

With the corners exact the sky was the one thing left that moved in whole arcade pixels, and it showed (the user:
"die Hintergründe bewegen sich jetzt etwas ruckelig, große Schritte statt feine Schritte"). All three games make
the camera's heading a whole number of pixels before they place the sky's tiles; a hook at that instruction keeps
what is cut off and the tiles are moved by it. Per game:

- **Cruis'n World** (`world_backdrop_shift`; 2.4: 963D, heading x 244.4375, `FIX R2,R2`): the fraction along the
  row of tiles (the row's direction is the camera's roll); across the row the first corner's own fraction from the
  list of floats the game keeps before it rounds them. With the camera rolled each corner has a fraction of its own,
  up to half a pixel, that is not followed.
- **Cruis'n USA** (`usa_backdrop_shift`; 4.5: two places, 8277 for the sky and 840C for the ground's tiles - with
  only the second the sky was a frame late): the senders round the floats of a list of points at AR6 as they send
  them (a column of two points, x y z each, per tile edge), so every corner's own fraction is read there and every
  corner is moved by its own; the heading's fraction is added along the picture's columns.
  (Wrong until the package of 14:27 on 29 November: AR6 is one column on when the quad is sent, and the first
  version read the NEXT column's points. Their fractions happen to be the same - but for the last tile of a row
  the words behind the list were read, the "direction of the row" came out backwards and slanted, and that tile
  went the other way by up to two pixels: the user's "in usa flackert er an der Verbindungslinie und bewegt nicht
  sauber". Found by logging each quad's corners beside the floats: none of 38,598 matched; with the offsets
  -6, -3, +3, 0 all of 39,702 do, corner by corner.)
- **Off Road Challenge** (`offroad_sky_shift`; 1.63: E234 heading, E24D pitch, E27C the roll and the row after it
  was kept between its limits): the sky comes from the 2D routine as whole numbers turned by the roll and rounded
  again. Each corner's whole numbers are found again from the corner sent, the two fractions are added, and the
  corner is where that lies. The pitch's fraction is not used while the row is at a limit. (First version: read the
  row from the routine's frame when the tiles are sent - the game uses that word as a counter by then, so the
  pitch's fraction was never applied; found by measuring the vertical movement.) Found in 1.1 to 1.63; in 1.0 the
  routine is another and the sky stays as it was.

Measured (`skyshift2.py` / `skyshiftv.py` in the session's scratchpad: how far a region of sky moves from each
displayed picture to the next, 4x, pictures in between on):

| | without | with |
|---|---|---|
| Cruis'n World, a bend (16 pictures) | 14 / 16 px alternating | 14.6 to 15.5 |
| Cruis'n USA, Golden Gate Park, bend to the left | 6.0, 6.0, 11.9, 11.9, 6.1, 10.0, 6.0, 8.0 ... | 7.8 to 8.5 |
| Cruis'n USA, bend to the right | 1.9 to 6.1 | 3.9 to 5.6 |
| Off Road Challenge, a slow turn | 0.0 to 2.1 | 0.3 to 0.6 |
| Off Road Challenge, the same, downwards | 0.0 / 0.3 / 1.7 / 2.0 | 0.2 to 1.3, even |
| Off Road Challenge, over a crest, downwards | 0, 0, 4.0, 6.0, 8.0 | 0.8, 0.9, 4.0, 6.3, 7.7 |

Off by itself in the Original preset (the setting is off there). OpenGL and Vulkan: the same picture to the pixel
in all three games; the nine scenes of the pictures in between: unchanged.

## Cars behind the ground and the scenery (`MidVUnit::scene_depth`, `car_draw`, 29 November 2026)

The games paint back to front, object by object. A car is put into that order after the piece of ground it stands
on, so just behind a crest it is painted over the near side of the hill for a few pictures (Off Road Challenge, "a
truck seen through a hill": most of it was a fault of this port, fixed above; what the game does by itself is two to
five rows of the wheels), and it can be painted over a wall or a sign. With the option:

- For every car that is not right in front of the camera, the plain polygons painted BEFORE it that lie in front of
  the whole car - farthest corner nearer than the car's nearest point by 6 % - are drawn once more inside the car's
  rectangle, into the depth buffer alone, on the car's own scale of depth; the car is painted where it is nearer
  (`IVideoBackend::draw_depth` with occluders; a see-through texel hides nothing). The order of painting is not
  touched: what comes after the car covers it as before, and where nothing lies in front the car is painted as
  ever.
- "In front of the whole car" matters: the piece of road a car stands on reaches to the car and beyond, and a wheel
  stands a little in it. Tested against it, every car on level ground lost a few rows of its wheels.
- Not tested: what is nearer than 3,000 units (Cruis'n USA, Cruis'n World; the car one drives is at 1,650) or 1,400
  (Off Road Challenge; 560 to 780) - when the camera dips behind a bump the car one drives would be gone for three
  pictures - and what has fewer than eight polygons: the flames of an exhaust and the smoke of the tyres are objects
  of the cars' kind, pictures on a board that reaches below the road.
- A car's shadow and the dust it throws up (the soft shadows' quads) are left out when, at their middle, such a
  polygon lies in front of the car (`shadow_hidden`): they lay on the near side of the hill with no car above them.
- Cruis'n USA, Cruis'n World: the cars are the objects `car_depth` sorts (their quads go to `draw_depth` anyway;
  without `car_depth` they are a run of plain quads that is tested, `GSeg` kind 3). Off Road Challenge: the
  opponents' trucks and their wheels, in the game's order (a truck's parts are objects of their own). The pictures
  in between do the same with the polygons where they are in that picture (`interp_draw`).

Seen and measured: the truck behind El Paso's crest sinks behind the hill, wheels first, with its dust (four
pictures, before and after). A scan of all 34 tracks, 24 pictures each, with the option and without
(`sdscan.sh`): see "Tested". Not done: the scenery that stands still is not tested (a cactus painted over a crest
it is behind), nor a car against another car that `car_depth` draws; the original dithered shadows are not left
out; with the software renderer the option does nothing.

**What it costs** (29 November 2026, after the user reported the first version as "die gesamte Umwelt bewegt sich
so ein bisschen ruckelig um einen, in größeren Abständen und nicht in flüssigen Abständen"). The first version
looked through all the painted polygons for every piece of shadow. Cruis'n World paints about 550 pieces of soft
shadow a picture and 4,000 to 6,000 polygons before them: 4.9 ms a picture on the main thread, in the game's
pictures and in the pictures in between. With the user's settings (OpenGL, 8x, 21:9, 600 %) the main thread's work
per displayed frame went from 9.0 to 14.5 ms of 16.7; in 106 s of the autopilot's Hawaii race 30 frames stayed on
the display for no or for two and more refreshes, and the user's own session ran at 55.6 pictures a second
instead of 60. (The cars' own test was never the cost: 0.2 ms.) Now the painted polygons that can hide anything are
kept by the place they cover (`painted_index`: cells of 16 pixels, filled as the batch is painted; what lies
outside the picture in the cells at the edge) and a piece of shadow looks at the cell of its middle. Measured the
same way: 9.5 ms per frame against 9.0 without the option, 6 to 11 frames off the pace in 106 s against 8 or 9
without (most of them at the start and where the race is loaded). 37 pictures of the three games: the same to the
pixel as with the slow test. Cruis'n USA held 60 a second with the first version too; Off Road Challenge was not
measured with it. From the package of 14:27, 100 to 110 s each: Cruis'n USA 1 frame of 6,357 off the pace, Off Road
Challenge 2 of 5,746 (none without the option); the option costs 0.05 to 0.15 ms a frame there.

## The wide picture's sides: what the games left out there

All three games decide by a sphere around an object whether it is beside the picture, and all three were tuned for
the 4:3 screen: what such a test gets wrong lay beyond the screen's edge. In the margins of a wide picture it is in
view. Found on 28 November 2026, when the user reported blue at the bottom edge beside the car:

- **Cruis'n USA: the verge beside the road, missing in the lower corners** (in every fourth picture of a drive, with
  or without pictures in between: the blue backdrop showed). The object test (DIRQ) takes the sphere as large on the
  screen as it is at the depth of its middle. A long piece of verge next to the camera has its middle beside the
  car, where 1/z is large, so the sphere seems to end far outside - but the piece reaches ahead, and what lies ahead
  is nearer to the picture's middle. Where the test says "beside" or "below", a hook asks again with 1/z at the
  sphere's far end (`setup_idle_hooks`, `side_pc`). Cruis'n World has had 608 pixels of slack at the same place
  since October, and its own pictures show no such holes in the scene measured.
  Cruis'n USA also got the hook at the polygon clipper's left edge that Cruis'n World has (a polygon, or a piece the
  clipper cuts one into, whose corners are all left of x = 0 is dropped - of the 4:3 picture, not of the margin).
  It had no visible effect in the scene measured; the code is the same word for word in both games.
- **Off Road Challenge: a mountain gone from one picture to the next** in the left margin. Objects behind the camera
  are switched off 4,096 units behind it, by the square of their distance less their radius - and a mountain beside
  the track has a radius of 20,000. Those two limits are 50,000 and 60,000 units now, with a wide picture or a longer
  draw distance (`apply_offroad_rom_patches`); the sphere tests still leave out what has nothing in front of the
  camera.

## The finished picture

"Modern" (a glow around what is bright, fuller colours; the default for some hours) was taken out on 27 November 2026:
the glow stood around the games' white lettering like a ghost of it (the user). So was the anti-aliasing filter
(FXAA on the finished picture, `aa`, F3): it softened the textures with the edges; the supersampling above smooths
the edges and leaves the textures. In the present pass "Picture tube" draws scanlines between the arcade's rows (only where the window has at least 1.6 pixels per row), a
colour mask of one window pixel per stripe and darker corners. `look_strength` scales all of it.

## Against MAME (11 December 2026, `tools/mamecmp`)

The user: "sichergehen, dass wir keine Grafikfehler vs MAME haben im nativen Mode." Two runs of a game on two
emulators drift apart (opponents, smoke, when a text appears; this machine's boot is also 700 frames longer with its
DIP switches, "motion" on), so the game was taken out: MAME 0.289 runs it, every access of its program to the video
hardware is recorded, and the recording is fed to this project's video hardware (tools/mamecmp/README.md).

**The software renderer** (the "Original" preset): every frame's picture equal to MAME's, pixel for pixel.

| game | what | frames | not equal |
|---|---|---|---|
| Cruis'n USA 4.5 | power-on and attract mode | 8,000 | 0 |
| Cruis'n USA 4.5 | a race on each of the 14 tracks (frames 2600 to 4600; no autopilot: the car also leaves the road) | 28,800 | 0 |
| Cruis'n World 2.5 | power-on and attract mode; the autoplay's race (Hawaii) | 8,000 + 5,200 | 0 |
| Cruis'n World 2.4 | the same | 8,000 + 4,000 | 0 |
| Off Road Challenge 1.63 | power-on and attract mode | 8,000 | 1 |
| Off Road Challenge 1.63 | a race on each of the 6 tracks | 12,800 | 0 |

The one frame is in Off Road Challenge's boot text (frame 823): two lines yellow here and white in MAME for that one
frame - the palette is written in the middle of the frame and the replay takes it at the frame's end. Not a polygon.

**OpenGL and Vulkan at the arcade's own resolution** (the user's settings of 30 November: `renderer = opengl`,
1x, 4:3, every enhancement off) - the same recordings through a game program's `--replay`, against the software
renderer's pictures:

| | before | after the correction |
|---|---|---|
| Cruis'n USA, race, track 5 (600 pictures) | 0.69 % of the pixels on average, 2.2 % at most | 0.05 %, 1.0 % at most |
| Cruis'n World 2.5, race | not measured | 0.09 % (Vulkan 0.10 %) |
| Off Road Challenge, race, track 2 | not measured | 0.06 %, 0.14 % at most |

*The fault* (in every package so far): with a graphics backend at 1x every polygon lost its first row and its first
column - every picture of the HUD (the radar's box, "TIME", the digits, the panels) a pixel short at the top and on the
left against MAME, and single pixels along the edges of the 3D world. The fragment shader takes the pixel's place
from `v_pos`, interpolated over the quad's box; that lies a hair off the pixel's centre, and a polygon's first row
and column are exactly on its corners (x + 0.5): a hair before them and they were out. At 1x the shader now takes the
centre itself (`floor(vp) + 0.5`, `kQuadFrag`; SPIR-V made anew). Upscaled rendering is not touched: there every
polygon is grown by half a pixel anyway. This was the "0.3 to 0.9 %, which the graphics card decides differently"
of the presets' section.

*What is left* (0.05 to 0.1 %): single texels of large textured polygons near the camera (rows of the road in front
of the car) that take the neighbouring texel - small differences of colour, half of them below 24 of 255 - and in a
few pictures the rev counter, which the game draws again between two pictures (the comparison's frame is one off
there). Nothing missing, displaced or in the wrong order was found. OpenGL and Vulkan agree with each other to a few
pixels.

Not covered: Cruis'n World's other tracks in a race (poking the track loads the wrong textures; the attract mode
shows several), anything beyond the first 80 seconds of a race, a race driven by hand, link play. The enhancements
(widescreen, full models, draw distance, exact corners ...) have no counterpart in MAME and are not part of this.

### Against MAME: the other boards (26 December 2026)

The user: "fehlt unten bei den Tests gegen Hardware, wie genau die neuen Spiele sind." California Speed and the San
Francisco Rush games by a recording of every write to the Voodoo and its replay (`record_voodoo.lua`, `voodoo_replay`);
Cruis'n Exotica with both machines side by side, as they run in step (`exotica_headless --clock`). MAME of 14 December
2026 (git f7407bc8fb6). How it is done and what to watch for: tools/mamecmp/README.md. The software renderer, every
picture of 8,000 frames from power-on, "race" with coins, selection and a race driven by an input script:

| game | attract: not equal | race: not equal | with every picture MAME draws shown |
|---|---|---|---|
| Cruis'n Exotica 2.4 (MAME's rules, below) | 0 | 0 | |
| California Speed 2.1a | 177 | 178 | 1 / 2 |
| San Francisco Rush 1.06 | 0 | 0 | |
| San Francisco Rush The Rock 1.2 | 0 | 0 | |
| Rush 2049 Special Edition 1.00 | 1 | 1 | 0 (its boot, 1,250 frames) |
| Rush 2049 1.04 | 2 | 2 | 0 (its boot, 1,250 frames) |

*The last column.* When a game switches or writes the visible picture in mid-frame, MAME draws the part above the beam at once
and the rest at the frame's end; it notes "changed" for the part only, and once nothing changes any more it goes on showing the
picture with the old upper part, although it has drawn the whole new one. California Speed's power-up test stands like that
for 174 frames ("Loading Sound System..." is missing). With `bool changed = true` in the function that copies the
frame buffer out (`update_common`, voodoo.cpp) of a scratch copy those frames are equal. What is left: frame 1196 (the test's text is erased in mid-frame: gone here, still
there in MAME) and frame 2762 of the race run (a new screen comes one frame later here).

*The palette.* The replay takes a new palette of a texture already set as late as MAME (`voodoo1_device::set_mame_palette`);
the games here take it at once (issue 14, wrong colours in California Speed).

*Exotica* is drawn differently on purpose in five places, set to MAME's way for the test: the cars' shadows (MAME draws
none), the light per corner on the car selection's floor, register 0x15 as a depth offset, the transparent edges of textures,
the menu's blinking. 5,214 and 5,704 different pictures in the two runs.

*OpenGL and Vulkan* at 1x with the "Original" preset against the software renderer in the game program, two moments a game;
OpenGL and Vulkan were equal to the bit in all ten:

| | pixels that differ | by more than 8 | by more than 24 of 255 |
|---|---|---|---|
| San Francisco Rush, race | 0.064 / 0.061 % | 0.024 / 0.001 % | 0.019 / 0.001 % |
| The Rock, race | 0.055 / 0.038 % | 0.018 / 0.017 % | 0.011 / 0.014 % |
| Rush 2049 Special Edition, race | 1.86 / 1.89 % | 0.45 / 0.37 % | 0.035 / 0.025 % |
| California Speed, track selection / race | 30 / 66 % | 8.3 / 6.2 % | 0.000 / 0.446 % |
| Cruis'n Exotica, attract mode | 20 / 99 % | 0 / 0 % | 0 / 0 % |

California Speed's difference is the dither: the Voodoo dithers all it draws to RGB565, the shader only what is blended
(CALSPEED.md). Exotica's is at most 6 of 255.

Not covered: other tracks, a race's end, link play, Exotica's race with the graphics card.

Found on the way, not pictures: with the headless tool's defaults Cruis'n USA's power-on test shows U10 to U13 red
(the program is patched in RAM: `cruise_leg_rate`), and the boot takes 12 seconds longer than MAME's because the DIP
switch "motion" is on in `MachineInputs::dsw` (0xF9BF, its comment says "motion off"). The game programs skip the
boot (fast boot); both are left as they are.

## Tested

- OpenGL and Vulkan give the same rendered picture to the pixel with all of this on (Cruis'n USA, one frame).
- Rendered pictures with and without perspective / fade for the three games (`--shot`), the window's own content for
  the two looks (PrintWindow). Not played by hand.
- Exact corners and the cars' depth test (29 November 2026, the user's settings in a window at 4x):
  - OpenGL and Vulkan give the same picture to the pixel in all three games with both on, and in Off Road
    Challenge's pictures in between (four pictures each). With the first version Vulkan did not: the occluders were
    not kept to the car's rectangle there and left their depth all over the page - black holes in the ground.
  - All 34 tracks, 24 pictures each five frames apart, with the depth test and without (`sdscan.sh`): Cruis'n World
    no pixel on any of 14 tracks, Cruis'n USA 0 pixels on 11 tracks and 10, 37 and 312 on three (an opponent right
    ahead, a few rows of a tyre that stands in the road behind a nearer piece of it), Off Road Challenge 76 to 110
    on four tracks and 4,400 to 5,600 on El Paso and track 4: trucks behind a crest, which is what it is for.
    Found by the same comparison before that and corrected: the flames and the smoke of the car one drives cut off
    at the road, and in Cruis'n World the car one drives tested because its flames were the nearest "car".
  - Pictures in between, start of the way against the picture before (the nine scenes of the fifth pass): every
    scene as before or a little better - Cruis'n USA race 0.31 -> 0.30 %, Cruis'n World race 0.29 -> 0.26 %, El Paso
    0.10 -> 0.09 %, Mojave 0.30 -> 0.26 %, the worst pairs the same (2.07 % at most). End of the way against the
    game's picture: 0 to 530 pixels of 5.7 million, once 4,900 (edge pixels all over one picture).
  - Not looked at: the launcher's page with the two preset buttons, fullscreen, a race driven by hand, the two
    options at 8x with supersampling (their cost in time), tracks beyond what the autopilot reaches in a minute.

## Not done

- A depth buffer for the whole scene (the cars are tested against what was painted before them since 29 November
  2026, see "Cars behind the ground and the scenery"), fog, ambient occlusion, three screens: they need a depth for every polygon. In
  the Cruis'n games the cut polygons have one since 28 November 2026 (only the sky is without); in Off Road
  Challenge the halved quads of the near ground have one since 29 November 2026 where it could be worked out
  (`pieces_flush`), the player's own truck is still without.
- The sky and the 2D pictures at exact places: the games place them by whole pixels themselves.
- HDR output.
- Ready-made upscaled texture packs: the tools exist (`tools/texpack`, docs/TEXTURES.md), a pack is made from the user's
  own export.

## The HUD's darkened panels with soft shadows (29 November 2026)

Two kinds, by how the game draws them - not by game:
- a **dithered box** of the 2D routine (elapsed time and course map in Cruis'n USA and World, the course map in Off
  Road Challenge): through the shadow pass, as the cars' shadows - black with the shadows' strength, soft edge;
- a **checkerboard inside a picture** (Off Road Challenge's speed and gear displays, the only two in the three games):
  the board's own colour at half strength, blended, hard outline. The machine finds the board, the shader decides
  texel by texel, both renderers blend such pictures (`MidVUnit::board_picture`, `board` in `kQuadFrag`, `draw()`).
  The first version (every other rendered pixel) left a raster at the user's window size and bright dots along the
  frame; details and the test in OFFROAD_STATUS.md, "The speed and gear displays".

The speed and rev displays of Cruis'n USA and Cruis'n World have no darkened panel at all: the picture behind shows
through at full strength, as on the arcade.

## Reported on 29 November 2026 (package of 14:27): pictures in between, Cruis'n USA

1. **A car that has spun round shows its wheels through its body "in every second frame"** (the user's
   `frame_0029.png`, the Golden Gate bridge). Not reproduced at the place; looked for with `--swerve 2700` (the
   player's car thrown sideways). At the START of a picture's way (`--interp-t 0.001`) a turning car is torn -
   panels beside the body, the inside through the boot lid - in 0.7 % of the picture's pixels; in the picture that
   is shown (half way) the same car looked whole in twelve consecutive pictures but one, with a sliver at the rear
   pillar. Three changes were tried and taken out again, because none improved the measure or the pictures: the
   depth of a car's unfound polygons scaled to its found ones; unfound and mismatched polygons moved by the car's
   fitted motion or by its outline's change; the new picture's faces alone. What is known: the corners' ways of a
   car's polygons agree with each other (no way farther than 19 pixels from the car's median in the frame looked
   at), 26 of 93 polygons of the player's car were not found in the picture before, and a picture in between
   draws the faces that are gone AND the new ones. Open.
2. **The centre line's dash below the car "plops in every second frame"** (`frame_0031.png` / `0032`). Measured:
   with the user's settings the dash lies below the car's bumper, in the same rows, for two displayed pictures and
   is gone for two (yellow pixels there over 24 pictures: 1447, 1978, 0, 0, 1854, 1845, 0, 0, ...). The game
   itself does that - a dash passes under the car every second game picture at 140 mph, and with the Original
   preset on OpenGL the same place shows it in some pictures and not in others (537, 886, 58, 0, 1457, 1230, 0,
   0, ...). A picture in between cannot show its passage: half way it is behind the car. Not changed.

## The pictures in between at the level of objects (`interp3d`, 29 November 2026)

The user, after the fourth round of faults in the pictures in between: "wir drehen uns im Kreis ... eigentlich
hätte ich gedacht, dass das mit den Zwischenszenen nicht so ein Aufwand ist, wenn andere Recomp-Projekte das auch
erfolgreich machen. Guck doch, wie andere es machen." And when one game was about to be left on the old way:
"Ich möchte nicht, dass du unterschiedliche Verfahren für unterschiedliche Spiele verwendest, die auf der
gleichen Hardware laufen."

**How others do it** (looked at on this machine and elsewhere):
- Namco System 22 (`F:\namco22-decompile`): no pictures in between - its games draw 60 a second by themselves.
- Konami Viper (`F:\ThrillDriveGTIClubRecomp\konami-viper-recomp`, `runtime/interp.c`; GTI Club 2 and Thrill
  Drive 2, 29 pictures a second): the objects of two game frames are paired, their matrices interpolated, and the
  game's own display list is run again with them. With the original matrices the frame is the game's to the pixel.
- Ship of Harkinian (`frame_interpolation.cpp`): the same - matrices of two frames found again and interpolated.

**What this program did** (and still does for what the new way does not cover): pair the finished 2D polygons of two
pictures and move their corners on the screen (`interp_match`). It knows no object and no rotation: a face of a car
that has just turned into view has nothing to come from.

**Now, in all three games the same way** (`vunit_interp.cpp`, the block above `proj_point`):
1. Every run of a projection loop is a *group* of the picture's record (`ProjGroup`): which object (its own record),
   which model, which run of the two in this picture, and the object's points.
   - Off Road Challenge: its fourteen loops were hooked already for the exact corners; the group keeps the matrix
     and the model's points (`offroad_points`, `proj_keep`).
   - Cruis'n USA, Cruis'n World: a hook where each loop begins (found by the table's index, `FIX / ASH -4,IR1`,
     inside an RPTB: USA 4.5 three loops, World 2.4 seven; `proj_find_loops`) says a run starts. The loops differ
     in what they are given, but all leave x, y on the screen and the depth in the list of projected points; the
     object's points in the camera's space are read back from there (`X = (x - 256) / f`) when a polygon first has a
     point for a corner (`proj_quad_source`).
2. A polygon's tag says which group's points its four corners are (98.5 to 99.5 % of the 3D world's polygons in
   Off Road Challenge, 96 to 98.6 % in Cruis'n USA, 91 to 92.5 % in Cruis'n World; the rest are polygons the game
   has cut, and in World far things drawn from a list in the ROM that names no object).
3. The groups of two pictures are paired by object, model and run (`interp_match`); an object whose model changes
   every picture - a flag in the wind - by the object alone.
4. In a picture in between a polygon of a paired group has its corners projected with the object where it is
   part of the way (`proj_between`): Off Road Challenge with the matrix between the two (each of the model's axes
   keeps its length; a turn of more than 120 degrees is not followed, the object only moves), the Cruis'n games with
   the motion fitted to up to 24 points both pictures have (a linear map about the points' middles) plus what each
   point does besides. The place a corner gets is the new picture's place plus the difference of the two
   projections: with the new matrix it is the game's own picture.
5. The 3D way is used for a polygon where it is right for certain - found in the picture before as itself and its
   points, projected with the old matrix, lie within 0.75 pixels of where it was - or where nothing else is known:
   a face that was not in the picture before. Such a face is not drawn while it is turned away. Everything else
   goes the 2D way as before.

**The test** (`--interp3d-log 1`, a line every 300 frames; `--interp3d 0` is the 2D way alone):

| the user's settings, a race | polygons with a source | of a paired object | in both pictures: mean / largest distance from where they were |
|---|---|---|---|
| Off Road Challenge, El Paso | 99.4 % | 99.4 % | 0.0008 / 0.97 pixels |
| Cruis'n USA | 97.8 % | 97.6 % | 0.0014 / 1.0 |
| Cruis'n World, Hawaii | 92.4 % | 91.7 % | 0.028 / 1.0 |

(The largest are corners the picture before did not have at their exact place.) What the test found on the way:
tyres gone from every picture in between (a spinning wheel's matrix averaged with numbers alone); a car's four
wheels are four runs of one object and one model; the far things of Cruis'n World drawn from one ROM list were
paired by their order, 20 to 500 pixels off; a turn limit of 40 degrees made 1.5 to 5 % of all polygons fail.

**Pictures** (`--interp-t 0.001` against the game's picture before, strong pixels, mean / worst pair; the 2D way
alone in brackets): Cruis'n USA race 0.229 / 0.640 % (0.291 / 0.863), USA with the car thrown sideways 0.206 / 0.573
(0.316 / 0.728), USA 2250: 0.217 / 0.532 (0.212 / 0.501), USA 3400: 0.432 / 2.11 (0.435 / 2.08); Cruis'n World race
0.248 / 0.831 (0.261 / 0.865), World 2250: 0.124 / 0.473 (0.123 / 0.349), World 3300: 0.178 / 0.597 (0.170 /
0.378); Off Road Challenge El Paso 0.141 / 0.355 (0.099 / 0.248), Mojave 0.300 / 0.778 (0.275 / 1.83), track 3:
0.321 / 0.889 (0.382 / 1.32). What is left in the worst pairs looked at: a flag's new shape, dust and smoke that
are new, the HUD's clock - and in Cruis'n World a face of rock at the roadside that is drawn where the game had not
drawn it yet.
OpenGL and Vulkan: the same to the pixel in all three games; at the end of the way the picture is the 2D way's.

**Cost** (the user's settings, 100 s, `perf_spikes.log`): refreshes off the pace - Cruis'n USA 0 of 5,758, Off Road
Challenge 0 of 5,746, Cruis'n World 3 of 5,756. The first version cost World 2.6 ms a pair of pictures and 53
frames (all of a run's points taken at its first polygon, every point projected twice, the motion fitted to all
points); now a point is taken when a polygon needs it, the old picture's place on the screen is kept, and the 2D
way skips the polygons the 3D way knows.

**Open, plainly:**
- Small faults remain (the user, looking at the test pictures: "überall kleine Grafikglitches, die müssen WEG"):
  polygons that go the 2D way - cut at the near plane, the 8 % of World without a source, new objects - and a
  new face drawn part of the way that the game had not drawn before. Not gone through one by one yet.
- The polygons of the picture before that are no longer sent still go the 2D way (`m_ip_gone`).
- The car that spins after a crash (the user's `frame_0029.png`): its wheels were the spinning parts, see "Wheels"
  below (seen in the swerve test; the crash itself was not reproduced).
- Cruis'n World's first loop leaves a second point per point and takes the picture's middle from the object: the
  points are read back with 256 / 200 for it. Exact at both ends of the way; in between not checked against the
  game's own arithmetic.
- Other revisions than USA 4.5, World 2.4 and Off Road 1.63 were not run with it.

### Wheels: a part that spins is carried, not turned (29 November 2026, late)

The user: "vor allem Räder machen noch massive Probleme". Found in the displayed pictures (the user's video settings,
`--shot-seq`, crops at full size): in Cruis'n USA the tyres of every car were gone or open in EVERY picture in
between, at any speed above a crawl - with the car seen from the side the wheels stood off the body with black
patches (this is also report 1 above, "wheels through its body in every second frame").

**Cause.** The games send only the faces of a model that look at the camera. A wheel's faces in the new picture are
those of the wheel as it stands now. `interp3d` turned the wheel back half a step (Cruis'n USA: 0.02 rad per unit of
speed every third tick, `DRONE_DANI_PROC` in DELTA.ASM - tens of degrees a picture): faces sent for the new position
look away there and were dropped ("a face that was not in the picture before and is turned away"), and the faces
that would look at the camera half way were never sent. The 2D way had the same fault for the same reason.

**How others handle it** (compared again for this):
- Konami Viper recompilation (`runtime/interp.c`): every object's own matrix is split (polar decomposition) into a
  rotation and a stretch; the rotation goes the shorter arc as a quaternion, and the GAME'S display list is run again
  with it - so the hidden faces are decided anew for the picture in between. A wheel is paired by carrying its old
  place with its car's motion (the anchors).
- Ship of Harkinian / RT64 (the N64 recompilations): each matrix of the hierarchy is interpolated by itself, the
  whole model is drawn again by the renderer (which culls anew), and a matrix can be left out of the interpolation
  (set by the game's patches, or by itself when the change is too large) while its parents still move.
- Here the game's drawing was not run again at that time (it is now: the tween, below), so half a turn of a wheel cannot be drawn: the faces
  for it do not exist. What can be done at the level of matrices is what the others do for a matrix they skip.

**Now** (`interp_match`, the block "A part that spins"; `ProjGroup::carried`; all three games the same):
- the turn of every paired group between the two pictures is taken from its motion (the polar decomposition's
  rotation: `turn_cos`; Cruis'n games: the fitted map, Off Road Challenge: the new matrix times the old one's
  inverse);
- a group that has turned by more than 20 degrees is a spinning part: it keeps the turn it has NOW and is carried by
  the motion of the largest part of the same object that has not spun - a car's body (the parts of a car are runs of
  one model; a polygon's tag names the car for all of them). Without such a part it moves with its own place;
- its polygons always go the 3D way (the test "projected with the old matrix it lies where it was" cannot hold for
  them and is left out; `--interp3d-log 1` counts them: "spinning parts N, M of them carried by their object").

**Measured** (the user's video settings at 4x, OpenGL; the package of 20:21 against this one):
- Cruis'n USA race: the rear tyres are in 16 of 16 displayed pictures (before: in 8 of 16). All spinning parts
  found a body (3,061 of 3,061 in 300 frames).
- Start-of-the-way scan (`--interp-t 0.001`, strong pixels, mean / worst pair): USA 2700: 0.230 / 0.434 -> 0.226 /
  0.426 %; USA with the car thrown sideways: 0.684 / 1.003 -> 0.452 / 0.724; USA 3400: 0.949 / 3.774 -> 0.914 /
  3.773; USA 2250: 0.268 / 0.787 -> 0.293 / 0.867 (a carried wheel shows the NEW turn at the old place - at the
  start of the way that differs from the picture before by design); Cruis'n World race: 0.735 / 1.566 -> 0.736 /
  1.566.
- Cruis'n World: its cars' wheels do not turn by a matrix (the tread's picture changes) - nothing to carry there;
  about 50 groups in 300 frames pass 20 degrees, far things of 20 points (17 to 25 degrees, the fit's noise at that
  depth); they keep their shape and move with their place.
- Off Road Challenge, Mojave start: no group turns by more than 20 degrees; the trucks' wheels were whole before and
  are whole now.
- Cost, Cruis'n World at 8x with supersampling, 100 s in a window: finding the polygons 3.60 ms a picture (before:
  3.63), drawing 1.70 (1.73); the refreshes per presented frame are the same as the package before in the same test
  (that window test is not the user's fullscreen pacing - not measured there).

**Not done / open:**
- (This rule is what `--tween 0` still has. With the tween, below, the game draws the wheel half a step on, with
  the faces of that position.)
- Only Cruis'n USA 4.5, World 2.4 and Off Road 1.63 were run; OpenGL only (the change is in the corners' places,
  before either renderer).
- Off Road Challenge at high speed, and its other tracks, were not looked at for wheels.

### Stock, compared (29 November 2026, the package of 19:25 against the one of 17:25)

The user: "unser Stock muss, wenn das nativ läuft, glitchfrei sein ... dass wir jetzt nicht Glitches in die native
Auflösung bauen." What the work on the pictures in between did to the game's own pictures:
- with `--interpolate 0` (the user's other settings, 4x), eight pictures 120 frames apart: Cruis'n USA and Cruis'n
  World the same to the pixel; Off Road Challenge the same but for the speed display, which reads KPH in one test
  folder and MPH in the other (its saved settings; 136 KPH, 84 MPH);
- with `--preset original` (software renderer, the cabinet's timing): the same to the pixel for as long as two runs
  of ONE package are - four pictures in Cruis'n USA, three in Cruis'n World; after that the runs themselves part
  (the 17:25 package against itself differs in the same pictures by the same numbers), Off Road Challenge from the
  fourth picture on.
So: unchanged. That is a comparison with this program some hours earlier, not with the cabinet.

## The game draws the picture in between itself (`tween`, 29 / 30 November 2026)

The user, after the wheels: "Was ist mit den ganzen Glitches." What was left of them had one cause: `interp3d` and
the 2D way move the corners of the NEW picture's polygons, so which faces of a model are sent, where the game cut a
polygon at the near plane or the picture's edge and in which order things are painted stayed the new picture's. That
cannot be patched polygon by polygon. The user's Konami Viper recompilation does not have these faults because the
game draws the picture in between itself; this is the same, in all three games.

**How it works** (`vunit_interp.cpp`, the block "The game draws the picture in between itself"):
1. *The routine.* Each game draws its 3D world in one routine, called from the main loop: `DIRQ` in Cruis'n USA 4.4 /
   4.5 (64, by the source's name), 5D in Cruis'n World 2.4 / 2.5, 1BDB in Off Road Challenge 1.63 (four call sites).
   It is found in the program: the nearest called place before the first projection loop (`tween_find`).
2. *A slot per picture* (`TwSlot`, four of them). When the routine begins, the machine's memory (two RAM banks and
   the processor's own: 1.6 MB) and the processor's registers are kept; while it runs, every run of a projection loop
   is kept: Cruis'n USA / World - the points it left in the list, taken when the loop ends (hooks behind each loop,
   also the loop for a car's shadow that `interp3d` did not know); Off Road Challenge - what the loop was given
   (rotation, place, scale), taken where the loop begins.
3. *The second run* (`tween_core`). The kept machine is put back and the routine runs again. Cruis'n games: at the end
   of each loop the points are replaced by the points part of the way from the picture before (`tween_points`: the
   rotation that fits the two sets of points best - Horn's method, which also holds for flat things -, the shorter
   arc at an even rate, the middle in a straight line, what a point does besides in a straight line). Off Road
   Challenge: the loop is given the matrix part of the way (`tween_offroad`, `matrix_tween`: the motion's rotation by
   polar decomposition, the shorter arc - as Viper's `blend`). The game's own code then decides which faces look at
   the camera, cuts at the near plane and sends its polygons - into a record of their own, not to the renderer.
   Nothing else it writes reaches a device.
4. *Which object is which.* By the object's record, the model and which run of them it is (Cruis'n: AR0 and AR1 when
   the loop begins; Off Road Challenge: AR6, the record - a truck's body, wheels and springs are runs of one record).
   An object whose model is another in every picture - a flag - by the object and the run's number alone.
5. *Drawing* (`interp_draw`, `tween_replay`): the second run's record is painted in place of what the routine sent
   for the new picture. What the routine does not draw - the sky and the HUD in the Cruis'n games - goes the 2D way as
   before; 2D pictures the routine does send (Off Road Challenge: sky and HUD) are found the 2D way too and the
   second run's take their places. One rule of the 2D way is kept: a solid polygon of an object that was painted
   before a car in the picture before and comes after it now is painted before the car (the car has gone on to the
   next piece of road; half way back it still stands on the old one, which lay across its lower half).
6. *The twin.* A second run costs what the game's own drawing costs (5 to 10 ms). Done on the main thread when the
   picture in between is due, the renderer got that picture 6 ms later and missed refreshes (Cruis'n World at 8x:
   mean frame time 17.2 -> 20.8 ms). So a second machine of the same game with the same settings (`m_twin`, made at
   the first 3D picture) does the second runs on a thread of its own, from the moment the game's routine has ended;
   the main thread fetches the result (`tween_run`). The 2D matching no longer looks at the routine's polygons.
   `--tween-thread 0`: on the main thread, in the machine itself (kept as the reference and the fallback).

**Acceptance** (`--tween-test 1 --tween-log 1`): the second run with nothing changed must send what the game sent,
polygon for polygon - corners, texture, depth. With the twin and the modules, autoplay races: Cruis'n USA 10,367,405
polygons the same, 0 not; Cruis'n World 10,290,846 / 0; Off Road Challenge (two tracks) 2,700,461 / 0; no second run
failed. The game's own pictures: 24 pictures with `--interpolate 0` against the package of 20:21 (29 November) the
same to the pixel in all three games; with the pictures in between on, every game picture the same as with
`--tween 0`.

**Found on the way:** the twin drew one polygon more than the game in Off Road Challenge. The game was wrong:
`dma_trigger`'s test for Cruis'n USA's wrapped sky picture ("wider than 400 pixels with these texture corners") was
applied to Off Road Challenge too and dropped a mountain's polygon whenever it grew that wide (wide picture only).
Now Cruis'n USA alone.

**Pictures** (the user's video settings at 4x, `--interp-t 0.001` against the game's picture before, strong pixels,
mean / worst pair; before = the package with the wheels carried):

| scene | before | now |
|---|---|---|
| Cruis'n USA race 2700 | 0.226 / 0.426 % | 0.131 / 0.345 |
| USA 2250 | 0.293 / 0.867 | 0.254 / 0.857 |
| USA 3400 | 0.914 / 3.773 | 0.151 / 0.448 |
| USA, car thrown sideways | 0.452 / 0.724 | 0.328 / 0.670 |
| Cruis'n World race 2600 | 0.736 / 1.566 | 0.566 / 0.709 |
| World 2250 | 1.040 / 2.623 | 0.645 / 0.852 |
| World 3300 | 2.773 / 6.008 | 0.801 / 1.299 |
| Off Road Challenge, Mojave | 0.325 / 0.913 | 0.201 / 0.795 |
| Off Road, El Paso | 0.400 / 1.354 | 0.289 / 1.225 |
| Off Road, track 3 | 0.870 / 2.189 | 1.350 / 2.787 |

(Off Road Challenge, Cruis'n USA 2700 and World 3300 measured again with the delivered package: the same numbers.)

What is left in the worst pairs looked at: things whose picture changes with every picture of the game - tyre smoke,
exhaust flames, the tread of World's tyres (a texture that steps), a flag's shape, the HUD's digits - and single
pixels along cut-out textures. Off Road Challenge's track 3 is the truck spinning on grass in a cloud of clods: the
game throws them anew in every picture, and the second run has them where the new picture has them (the 2D way had
moved those it took for the same; neither is their real way).
A wheel now turns in the picture in between (Cruis'n USA: the spokes stand between the two pictures' places), with
all its faces.

**Cost** (8x with supersampling in a window, 100 s autoplay, one game at a time; before -> now):

| | mean frame time | main thread per displayed frame | presented a refresh late |
|---|---|---|---|
| Cruis'n World | 17.24 -> 16.93 ms | 8.34 -> 6.38 ms | 124 -> 58 |
| Cruis'n USA | 16.92 -> 16.67 | 8.13 -> 6.47 | 71 -> 11 |
| Off Road Challenge | 16.71 -> 16.67 | 7.26 -> 5.98 | 12 -> 5 |

The main thread's part of a picture in between: finding 0.4 to 0.8 ms (before 2.6 to 3.6), drawing 0.5 to 1.2 ms. A
second run on the twin: 2.5 ms (Off Road Challenge) to 8.5 ms (Cruis'n World); the main thread waited for it in 0
to 1 of 150 pictures. Memory: the twin is a second machine (ROM, RAM, textures: about 60 MB) and four slots of 1.6 MB.

**Switches:** `--tween 0` (the way before: `interp3d` and the 2D way), `--tween-thread 0`, `--tween-test 1`,
`--tween-log 1` (a line every 300 frames). `recomp.log` says after a session in how many pictures in between the game
drew the 3D world itself and how many second runs failed.

**Reported on 30 November 2026, morning** (the package of 01:16; the user: "vieles deutlich besser", and two faults):
- *Cruis'n World, "Position der Räder springen?"* The wheels of every car stood where the new picture has them while
  the body was on its way: 30 steps a second under a body with 60. Two causes, both in how the tween takes the loop
  for a car's wheels (580 in 2.4): it leaves FOUR points per run of the loop (the limit was two: only a quarter of a
  wheel's points was taken), and it has the 1/z table in AR0 and the car's record on the stack, where the other loops
  have the table in AR2 and the record in AR0 - read as those, the table was a matrix, no point got a place in the
  camera's space and nothing was moved. Now the register is read from the instruction behind the index
  (`proj_loop_hook`), and with the table in AR0 the object is the word on the stack. Measured on the displayed
  sequence (the outer edge of the player's tyres, 40 pictures): before it changed in every second picture only, now
  in every picture. (`interp3d` reads that loop the old way still; it only matters with `--tween 0`.)
- *Cruis'n USA, "Schatten verschwinden oder werden abgeschnitten (unter dem Auto)".* The order rule of `tween_replay`
  (ground a car has just left is painted before the car) painted that ground when the car's own polygons began -
  after the car's shadow, which is sent before the car, and so over it: in 55 of 1,900 pictures in between of the
  autoplay race, about one a second, for one picture each. The ground is now painted before the shadow.
  How it was found: not by pictures (the scan does not see a shadow) but by counting, in a temporary line, the
  pictures in which the rule fired between a shadow and its car; then one of them before and after.

  After both (the package of 08:48, modules rebuilt): unchanged second runs, autoplay with the twin - Cruis'n USA
  11,127,300 polygons the same, 0 not; Cruis'n World 12,517,908 / 0; Off Road Challenge 3,585,389 / 923 (see below);
  no second run failed. The games' own pictures (`--interpolate 0`, 8 each) the same to the pixel as the package of
  01:16. The scan (`--interp-t 0.001`, strong pixels, mean / worst pair; before = 01:16): World 2600 0.566 / 0.709 ->
  0.139 / 0.274 %, World 2250 0.645 / 0.852 -> 0.069 / 0.202, World 3300 0.801 / 1.299 -> 0.229 / 0.594 (the wheels of
  all cars were most of what the scan had found in World); USA 2700 0.131 -> 0.114, USA 3400, Off Road Mojave and
  El Paso unchanged. Cruis'n World at 8x with supersampling, 90 s: mean frame time 16.93 -> 16.94 ms.

**Reported on 30 November 2026, later that morning** (the package of 08:48; the user: "sämtliche 2D Sprites laufen
nun aber nicht im richtigen Tempo. Flaggen, die Menschen am Ziel"). Cruis'n USA and World animate by the MODEL: a
flag, the girl with the flag at the start, people, flames and smoke are drawn with another model in every step of
their animation. `tween_points` paired such an object with its run of the picture before whatever the model: with as
many points the two shapes were blended point by point (the girl's new picture squeezed into a rectangle half way
from the old one's: a third picture between every two), with another number of points the object was not moved at
all - and the one or the other from step to step. Measured at Cruis'n USA's start (the girl's part of the picture,
changed pixels from one displayed picture to the next; the game alone: 12 0 3 0 21 0 ...): before 10 10 2 2 19 16,
now 11 2 2 2 20 2 - one step a game picture, as the game has it.
Now (`tween_points`, "An object that is drawn with another model"): it keeps the shape it has in the new picture and
is carried - by another run of the same object that has its model in both pictures; else by the camera's motion
(the motion most things of the picture share: of up to 48 things the one nearest to the median) when its middle says
it stands in the world; left as it is when it stands before the camera (a picture fixed to the screen, the flames of
the car one drives); and only what fits neither by far goes the straight way of its own middle. Another model that
is the same thing turned (a wheel, a model per angle: Horn's rotation leaves less than 0.05 % of the points' spread)
goes the points' way as before. Off Road Challenge is not touched: there the tween is the matrix, and the model of
the new picture is drawn with it.
A first try, carried by the NEAREST thing with a model in both pictures, put the girl on a car's turning wheel: she
was gone from every picture in between. Not kept.
After it (the package of 09:59): unchanged second runs and the games' own pictures as above (11,127,300 / 0,
12,517,908 / 0, 3,585,389 / 923; stock the same to the pixel). The scan is a little higher where such objects are
(World 2600 0.139 -> 0.146 %, 3300 0.229 -> 0.251, USA 2250 0.254 -> 0.299, thrown sideways 0.328 -> 0.366): it
compares a picture in between at the start of its way with the picture before, and an animated object now has its
NEW picture there (half a game picture early, at an even pace) where it had the old one blended. Cruis'n World at 8x:
16.94 ms. Not checked: the finish of a race (the autopilot's run was not taken that far), flags in Cruis'n World
beyond one scene of pictures.

**Reported on 30 November 2026, afternoon** (the package of 09:59, which the user ran: the files in
`D:\MidwayVUnit` were the package's; "Schatten machen immer noch Probleme", no picture). Found in the scan of
Cruis'n USA 2700 by looking only at DARK pixels that differ between a game picture and the picture in between after
it (`blobd.py` in the session's scratchpad: both pictures dark, cells of 16 pixels, neighbouring cells joined; the
plain scan's largest differences are smoke and the HUD's digits): the shadow under the car ahead ended in a straight
line a few rows below the car, in the picture in which the car goes on to the next piece of road. The morning's
change paints the pulled ground before the shadow, but which ground is pulled was still decided by the CAR's
rectangle - the piece that lay over the part of the shadow that reaches out from under the car alone was not pulled.
Now the rectangle is the car's and its shadow's (`tween_replay`, the shadows' rectangles by their object), and a
shadow's car is found by its object, not only right behind it in the list.
- A margin of 8 pixels around the shadow for its soft edge was tried and taken out: Cruis'n World then pulled the
  road in FRONT of a car in every other picture, and the car's lower third was gone under it (World 2250: 0.069 ->
  0.108 %). Why ground painted earlier hides a car there is not understood (a pulled piece gets the latest place in
  the renderer's order, `draw_over`); with the shadow's own corners the ten scenes are the package's of 09:59.
- Measured: the rows under that car, mean brightness, game picture / picture in between - before 104 119 178 against
  195 194 192 (the shadow gone from those rows), now 104 119 179. Ten scenes of the scan, package of 09:59 -> now:
  USA 2700 0.114 -> 0.109 %, the other nine the same to three places. The package of 17:17 (modules rebuilt):
  unchanged second runs 11,127,300 / 0, 12,517,908 / 0, 3,585,389 / 923 as before, none failed; the games' own
  pictures the same to the pixel as the package of 09:59; Cruis'n World at 8x with supersampling 16.93 ms.
- Off Road Challenge, `--track 3` at 1600 (the autopilot's truck has left the track and stands on a slope): a piece
  of grass lies over the truck's shadow and the clods in a picture in between - and in the GAME'S OWN next picture
  too. Not from the tween; whether the cabinet's settings show it was not measured. Open.

**Reported on 30 November 2026, evening** (the package of 17:17, which the user ran: "ich sehe keine Verbesserung.
die Schatten gehen immer noch weg. die Räder sehen immer noch scheiße aus. beides in USA. ich gebe auf."). Nothing
was changed after it; what was found:
- **Every test of this section ran with another setting than the user's.** Their `cruisn.ini` has `[game]
  steady_cadence = false` (the machine as it is, time slices); the test ini had no `[game]` key but the ROM folder,
  so the default `true` (the native schedule). With `false` Cruis'n USA's `--tween-test 1` reports 37,999 polygons
  that are not the first run's - all of them in the 48 pictures of the countdown, the same polygons in another order
  (the girl's 2D picture before the cars instead of after them; a batch boundary of the first run that the second
  has not). Not seen to change a picture; not fixed. The scan's two columns (game picture / picture in between) do
  not hold with `false`: its numbers there mean nothing.
- **Shadows that go away are in the game's own pictures.** A temporary line in `gpu_flush_quads` listed, per game
  picture of the autoplay race, every car's run and the shadow polygons sent for its object - with the user's
  settings and with the cabinet's (4:3, draw distance 100 %, the game's models, soft shadows only so that the line
  sees them). Both the same: the game sends no shadow at all for the traffic (the green jeep without a shadow in
  the user's pictures of the morning, `frame_0003/0004.png`, is one of those), and for the opponents it sends none
  for runs of about six pictures at a time (014699 and 014677 in the same pictures, while their rows on the screen
  change fast: a crest). The pictures in between are not the cause, and nothing done to them on 30 November could
  have changed it. With the dithered shadows of the cabinet the same shadows are missing; they are fainter there.
  Whether that is what the user means was not confirmed by them.
- **Looked up in the game's source the same evening** (the user: "Guck mal bitte im Source Code, ob das wirklich so
  ist. Kann ich mir fast nicht vorstellen, dass die im Spiel wegblenden"). They were right that the game does not
  fade a shadow out, and the entry above is wrong in two points: it is not "about six pictures" but runs of 30 to 50
  game pictures (0146FF: machine frames 2893-2991, 3219-3297, 3435-3505 ... of the autoplay race, the opponents one
  after another at the same place), and "the game sends none" is the result of its hidden-surface test, not a
  decision about the shadow. What the source says (`original-source/`, version 4.4):
  - A shadow is a part of the car's model: the first entry of the model's table of moving parts with `DYNAFLAG` -1
    (`WAVE.ASM`, `COPCARTAB`, `HOTRODTAB`, `TESTORTAB`, `JEEPTAB`, `VETTTAB`, `GTRUCKTABP`, `MISSILE_TAB`,
    `PSBUSTAB`: four points at the height of the wheels' underside). Only those eight tables have one - the cars one
    can drive. The traffic's vehicles have no such table in `VEHICLE_TABLE` (third word 0: mustang, the trucks, the
    buses), only the stripped-down axles (`DDYNA_*`): **the traffic has no shadow in the game**.
  - `DIRQ.ASM`, `DYNASHD`: the shadow's points are turned and moved with the car (`DYNREG`), or put under the wheels
    when it is in the air; switched off (`NOSHAD`) only by `CARSHAD` = 0, which only the wrecks set (`RACER.ASM`,
    `COLLA.ASM`). Measured: `CARSHAD` was 1 in all 1,483 car-pictures without a shadow, and none was in the air.
  - `DIRQ.ASM`, `PLTPOLYLP_2` / `PLTGPOLYLP_2` ("CHECK HIDDEN SURFACE REMOVAL ... if back facing DONT PLOT"): the
    shadow's polygon goes through the same back-face test as every polygon of the car. It faces up, so it is left
    out as soon as the camera is below the car's own ground plane - a car beyond a crest, nose down. Measured (the
    camera's place in the car's axes, from the object's matrix): of 8,984 car-pictures with a shadow the camera was
    below that plane in 41, of 1,483 without in all but 21 (the pictures of the change). Not the distance (shadows
    from 1,186 to 181,878 units away, missing ones from 12,692), not the model for far cars (`no_lod` or not: the
    same places), not this program: `shadow_hidden` left out no shadow at all in that race (0 of 2,775 batches).
  So where a shadow is missing the game looks at the underside of the plane it would lie on; the road there is
  behind the crest. The same with the cabinet's settings. Nothing changed in the program.
- **Wheels in Cruis'n USA: not reproduced.** Not looked at with the user's `steady_cadence`, and no picture of it.

**Open, plainly:**
- Shadows the game does not send (traffic: no shadow part in its models; opponents beyond a crest: the back-face
  test, see above - a shadow there would lie on road that is not seen): could be made by this program from the car's
  place - as an enhancement with its own switch. Not built; the user's decision.
- The test ini for the pictures in between must carry the user's `[game]` keys (`steady_cadence`), not only
  `[video]`.
- Shadows: one fault of the pictures in between was found and fixed in the afternoon; it was not what the user saw.
- The girl at Cruis'n USA's start stands in a dark rectangle (her model has a dithered polygon behind her, which the
  modern shadows paint as a soft dark box). Seen while testing, in the game's own pictures too; not looked into.
- Off Road Challenge, `--tween-test 1`: 923 polygons of 1,030,000 were not the first run's between machine frames
  2973 and 3273 of `--track 0` autoplay (the run before had ended earlier). The package of 01:16 has the same 923:
  not from this change, not looked into yet - which picture and which object is the next thing to find out.
- The user's two reports of 30 November are fixed by measurement and by pictures of the test run, not yet seen by
  the user.
- Not timed in the user's fullscreen (the table is a window on the same machine).
- An object that is new in the picture, or that the game no longer draws in the new picture, is not on its way:
  it stands where the new picture has it / is gone a sixtieth of a second early. (The 2D way took large polygons
  that had left the picture along; the tween does not.)
- Cruis'n World: the far things drawn from a list in the ROM have no object's record - they stay where the new
  picture has them (in the scenes measured their part of the picture differs by a few dozen pixels per picture).
  Viper pairs such things by carrying the old place with the camera's motion; not done here.
- Points the Cruis'n games compute outside the projection loops are not moved. (In the one picture of a World 2.4
  race looked at after the wheels' loop was taken in full, every corner of the routine's uncut polygons was a
  loop's point; other pictures and games were not looked at this way.)
- Particles the game throws anew in every picture (clods, smoke) stand where the new picture has them.
- A wheel that turns by more than half a turn between two pictures goes the shorter way round, as on any 60 Hz
  recording of it.
- A texture pack: the twin has none; the replacement pictures are looked up when the record is painted
  (`tween_replay`). Built, not tested with a pack.
- Linked play, Vulkan, other revisions than USA 4.5, World 2.4 and Off Road 1.63: not run. (World 2.5's routine is
  found at the same place; the module is built with it.)
- A setting the drawing depends on must be given to the twin in `tween_twin_config` - a new one that is forgotten
  there shows in `--tween-test 1` as polygons that are not the same.
