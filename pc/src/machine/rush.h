// San Francisco Rush (1.06) and San Francisco Rush The Rock (1.2): where their programs keep what the PC version reads or
// changes. Both are the same sources built by two compilers: the functions and the variables are the same, their
// addresses, the registers and the offsets in the car's record are not. The names are the game's own (Rush's disk holds
// its symbol table; carried over to The Rock with tools/rush_syms.py). docs/RUSH.md.
#pragma once

#include <cstdint>

struct RushAddrs
{
	// the game's state: gstate (a word) and demo_game (16 bits: an attract mode's demo race runs)
	uint32_t gstate, demo_game, trackno, this_node;
	// the fewest refreshes a picture is shown (vid_fields sets it: 2)
	uint32_t vid_fields;
	// MB_DrawList, before it draws the windows; the first window's record
	uint32_t draw_list, draw_list_word, window;
	// objectClipped, called for every object: its entry and the instruction after the test of the draw distance, the
	// pointer to the window being drawn, and the registers with the object's place in the camera's space
	uint32_t clipped, clipped_word, clipped_near, window_ptr;
	uint8_t reg_x, reg_y, reg_z;
	// do_obj_level: a level of detail has been chosen (a1; the object's record in s2)
	uint32_t level, level_word;
	// the eight cars of a race: what is drawn (game_car) and what is driven (model)
	uint32_t game_car, game_car_size, model, model_size;
	// WheelSection and RawWheelSection, which divide the wheel's travel into the choices of a menu (a0: how many, a1: a
	// step's part the middle is moved by), the wheel's place they read (gSWpos, 16 bits, +-2048), and the half choice
	// the first one keeps (it changes only when the wheel has gone beyond the next half)
	uint32_t section[2], wheel_pos, section_kept;
	// set_gthisnode: the cabinet's number among linked ones, about to be taken out of the game options (v0, bits 7-9)
	uint32_t this_node_options;
	// the power-up's pedal test: the largest value read of a pedal and, 6 bytes on, the smallest (16 bits; the brake, the
	// accelerator, the clutch, 16 bytes apart)
	uint32_t pots;
	// the power-up's wheel and pedal test, called with the calibration of the save loaded (a0 not 0: return at once)
	uint32_t wheel_test;
	// ShowHUD's pointer to the race HUD's pictures (RemoveHUD clears it): not 0 while the HUD is drawn
	uint32_t hud_blit;
	// The car's colour (Seattle::colour_pick). gThisNode (a byte): the cabinet's place among linked ones, which is its
	// colour; gInThisGame: the cabinets of this race, a bit each; the buttons as get_switches leaves them (edges: pressed
	// since the last look, levels: held - 4 is View 3, 8 the music button); gCarLocked (a byte): the car is chosen
	uint32_t node, in_this_game, edges, levels, car_locked;
	// CarSel (once a picture while the car selection is up), LoadCars (a0 not 0: every car in the cabinet's colour, for the
	// selection), LoadModel (a0 the file's name) and PageLoadTextures (a model's textures, once its file is in memory)
	uint32_t car_sel, load_cars, load_model, load_textures;
	// the models' memory: how much of it is used (mem_count) from where (mem_pool), the models loaded (model_count) and
	// where each lies (model_addrs); the texture memory's: tex_base, tex_holes and the holes at its three 2 MB borders
	uint32_t mem_count, mem_pool, model_count, model_addrs, tex[5];
	// AddSortObject (a2 the object's instance: +4 its flags, +46h its translucency; a3 its distance squared, the key the
	// sorted objects are drawn by, the farthest first)
	uint32_t add_sort;
	// DrawObject (a0 the matrix, the object's place at +24h; a1 the level of detail; a2 the instance, its model at +3Ch):
	// every object, drawn at once or out of the sorted list; and where it ends, the return
	uint32_t draw_object, draw_object_word, draw_object_end;
	// game(), in the race: the time since the start (v0, ms) against the 4000 after which the start's announcer is stopped
	// (San Francisco Rush; The Rock has the code and no announcer: 0)
	uint32_t announcer_stop, announcer_stop_word;
	// the view chosen (a byte: 2 is View 2, from behind the bonnet), the eight cars' objects (114h bytes a car, by its place
	// among them, this_node the player's: the numbers of the instances: the body, the bonnet, from +10h on
	// the wheels' parts) and the instances (60h each)
	uint32_t view, car_objects, instances;
	// BlinkUnlessPressed (a0 the lamp's bit, a1 the button's: the lamp blinks, and is lit while the button is held)
	uint32_t blink;
};

// gstate's values
namespace rush_state { enum : uint32_t { Attract, Track, Car, Race, RaceEnd, GameOver, Initials, Load, Go, Countdown }; }

const RushAddrs &rush_addrs(bool rock);
