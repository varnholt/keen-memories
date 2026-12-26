// The parts of a 1991 PC that the game talks to.
#pragma once
#include "cpu.h"

enum { CLOCK_RATE = 6000000, SCREEN_WIDTH = 320, SCREEN_HEIGHT = 200, WIDEST = 427, FINER = 3 };

typedef struct
{
   void (*frame)(const u32* pixels, int width);  // one finished picture, 70 times a second
   void (*adlib)(u64 time, u8 index, u8 value);
   void (*speaker)(u64 time, u32 frequency);  // 0 is silence
} MachineCallbacks;

void machine_start(const char* game_folder, const char* save_folder, MachineCallbacks callbacks);
int machine_run_frame(void);  // returns 0 once the program has ended
void machine_key(u8 scan_code);

// Snapshots: every part hands its state to the visitor, which either stores or restores it.
typedef void (*StateVisitor)(void* data, size_t size);
size_t machine_state_size(void);
void machine_save_state(u8* to);
int machine_load_state(const u8* from);  // returns 0 when the state does not fit the running game
void video_state(StateVisitor visit);
void dos_state(StateVisitor visit);
int dos_open_files(void);
extern void (*fail_handler)(const char* message);

void video_reset(void);
int video_bios(void);
u8 video_status(void);
u8 video_port_in(u16 port);
void video_port_out(u16 port, u8 value);
void video_latch_start(void);
void video_draw(u32* pixels);
int video_draw_between(u64 time, u32* pixels);  // see wide_compose_between
void video_set_colours(const u32 colours[16]);  // what the screen shows for the 16 colours of the card
u64 video_next_retrace(void);

void dos_start(const char* game_folder, const char* save_folder);
void dos_interrupt(void);
extern int program_ended;
void fail(const char* format, ...);
