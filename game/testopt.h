#ifndef SLOPTONA64_TESTOPT_H
#define SLOPTONA64_TESTOPT_H
/* Runtime test switches: name=value pairs from the ROM's test.opt, set in a built ROM by tools/test_opts.py
 * (no rebuild). Every switch is off in a normal build. Names in use (game/main.c):
 *   course=N   race course N straight from boot (0 Beginner, 1 Expert, 2 Advanced), again and again
 *   script=1   with course: the recorded Beginner race drives (else the throttle is held)
 *   freeze=T   simulate exactly T ticks, then keep drawing that frame ("GAME FROZEN" in the log)
 *              (without course: the attract's, "GAME attract FROZEN")
 *   attract=N  the attract from course N on
 *   report=1   the L report up from the start
 *   usb=1      the log to a computer through the flash cartridge's USB port
 *   cull=N     the report's car culling at boot
 *   no_sky=1, no_zbuf=1, no_hud=1, no_textures=1, no_scenery=1, no_objects=1, half_screen=1
 *              the report's toggles, at boot
 *   one_texture=N  no texels loaded after the first: 1 everywhere, 2 the scenery only, 3 the objects only
 *   no_zones=1     Beginner's scenery hidden from where the camera is drawn too, and with depth (before plan row 181)
 *   whole_chunks=1 every face of a scenery chunk that is seen, not only the groups in view (before plan row 167)
 *   tornado=N  rain's tornado: 1 rarely, as built, 0 never, 2 and on in every race, two seconds after GO, 200 units ahead,
 *              each number another way
 *   rain_fog=N rain's fog: 0 the RDP's own, 1 the two sheets it was (before plan row 87), 2 none
 *   coast=N    the opponents' steps (race_set_coasting): 0 the arcade's, every car every tick; 1 far cars coast 3 ticks
 *              in 4 (the default); 2 also the near tier (from 6 profiles ahead, 3 behind: 1 tick in 2; two players' default)
 *   small_tex=1 the scenery's 64-wide textures halved across at load (plan row 47: no gain on the console)
 *   tgp_math=1 the arcade's TGP tables for divide, length and sine, not the FPU (plan row 53)
 *   no_anim=1  the moving scenery (the frame-counter animations) left out, as the benchmark's "no anim" row
 *   select=1   the course select, every time
 *   settings=0 no boot menu (an emulator run has no pad to press START)
 *   menu=N     the options menu from the start, at its row N (from 1); menu_push=N: A pushed there so many times;
 *              menu_page=N: C-right pushed N times first; menu_r=1: then R;
 *              controls_row=N: CHANGE CONTROLS from its row N; sound=N: the sound test at number N, played
 *   fit_w=N    the picture N 640ths larger on every side (the options menu's RESIZE SCREEN)
 *   resolution=N the options menu's resolution: 0 low, 1 normal, 2 high, 3 arcade, 4 potato
 *   unfiltered=1, effects_off=1, japanese=1, direct_boot=1, stock=1, saturn=1, rumble=N, mirror=1  its other rows (stock: custom content disabled; saturn: in the
 *              ROM with the Saturn's music only)
 *   superspeed=N the options menu's Superspeed: 0 off, 1 X.5, 2 X1, 3 X2, 4 Chaos
 *   reset=N    Z+START after N polls of the pads, over and over; -1: as a race loads
 *   music_set=N the options menu's music row: 0 on, 1 off in the menus, 2 off everywhere
 *   spectator=1 the boot menu's Spectator; watch=N with it: the picture on the car N places ahead of the player's
 *   orbit=N    the free camera N degrees round the car; tilt=N: its height, in hundredths (5)
 *   time_trial=1 the boot menu's Time Trial
 *   benchmark=1 the options menu's Benchmark, at the default settings whatever others are given; benchmark=N: N seconds of each course in place of its laps
 *   multiplayer=1 the boot menu's Multiplayer; autopilot=1 with it: the computer drives both cars (as Spectator's), or a time trial's one;
 *              with time_trial=1 the boot menu's Head to Head
 *   fps=1      the FPS counter; debug=1: L opens the report
 *   engine_vol=N the engines' volume: 0 normal, 1 low, 2 off
 *   music=N    the race's music (race_set_music): 0 The King of Speed, 1 Sky High, 2 Let's Go Away, 3 Pounding Pavement
 *   flow=N     the whole flow without a pad: START on the title, the select by itself (another course each time), the race
 *              (N above 1: cut after N ticks)
 *   finish=N   a finish in place N faked at the race's tick 300, with a record: the victory lap (first three), results, name entry
 *   pause=N    a pause of 3 s at the race's tick N; view=N: that view button held (5 to 7: VR1 to VR3, 16: VR4;
 *              from 32 a mask of those bits and 16, the arcade's START: 112 the course map larger, 65584 smaller)
 *   results_hold=1 the results stay at GAME OVER
 *   weather=N  the options menu's weather, over what the EEPROM holds: 0 normal, 1 night, 2 snow, 3 rain,
 *                4 autumn
 *              (with course: a race in it) */
void testopt_load(void);
/* The switch's value, or fallback when the ROM does not set it. */
int testopt(const char *name, int fallback);
#endif
