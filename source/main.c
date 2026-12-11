#include <tonc.h>
#include "BrainRe_16kHz_bin.h"
#include "bkgnd_song.h"
#include "arrows.h"
#include "beatmap.h"
#include "hihat_bin.h"

/*
i talk about "ms*16" a good bit throughout here. if you're wondering what that is, 
it's a unit i made up that's just milliseconds but 16 times smaller. so, one second
is 16,000 ms*16. this is very convenient when your primary timer that governs basically
everything is operating at 16,000Hz. which it is!
*/

//THE TIMER PLAN:
//tim0: overflows every 16kHz, powering both DMA channels
//tim1: cascades from tim0, overflows every second. 
//tim2: cascades from tim1, set to overflow after the song's done playing (about 3 minutes, here)
//tim3: prescaled and starts at 0, overflows after about 2 seconds. controls how long hit sounds last.

#define SBB_MAP 30 //using SBB 30 for the map
#define BG_MSGSTART 34 //where the "HIT!!" graphic first appears in background mem
#define BG_NUMSTART 66 //where the "0" graphic begins in background mem
#define BG_BLANK_TILE 2 //all-yellow tile for clearing

#define SAMPLES_PER_BEAT 7500 //16kHz samples. 
#define TM1_START_VAL (65536 - SAMPLES_PER_BEAT) //the number that tim1 begins counting from. 
#define TM2_START_VAL 65133

#define GOOD_TIME 1600 //in ms*16. 100ms. anything closer than this is a hit! less is a meh or a miss. 
#define MISS_TIME 3200 //in ms*16. 200ms. anything less is a miss. anything closer is meh or a hit!

//places a single digit on the background by editing the screenblock entries
//x and y are in screenblock terms. not pixels. 
//digit cannot be anything other than a number from 0-9. otherwise this breaks
void placeDigit(int x, int y, int digit) {
    //numbers are 2x2 tiles (16x16px), so we need to change 4 screenblocks
    se_mem[SBB_MAP][y*32 + (x+0)] = (BG_NUMSTART+0) + digit*2; //top left corner
    se_mem[SBB_MAP][y*32 + (x+1)] = (BG_NUMSTART+1) + digit*2; //top right corner
    se_mem[SBB_MAP][(y+1)*32 + (x+0)] = (BG_NUMSTART+0) + 20 + digit*2; //bottom left corner
    se_mem[SBB_MAP][(y+1)*32 + (x+1)] = (BG_NUMSTART+1) + 20 + digit*2; //bottom right corner
}

//displays the score
void dispScore(int score) {
    const int MAX_SCORE_DIGITS = 6; //assuming that scores don't exceed 6 digits
    const int SCORE_X = 27; //note: the x position of the least significant digit of the score
    const int SCORE_Y = 7; //y position of all score digits

    //loop through digits:
    for (int i = 0; i < MAX_SCORE_DIGITS; i++) {
        //next digit in line is score % 10. display it, with x getting lower with more iterations
        placeDigit(SCORE_X - i*2, SCORE_Y, score % 10); //i*2 is because each number is 2 tiles wide
        score /= 10; //divide score by 10 (truncates off the digit we just wrote)
    }
}

//returns the current time in ms*16
INLINE u32 current_time() {
    //TM1 has a value from TM1_START_VAL to 65535, counting up from TM1_START_VAL
    //TM2 starts at 0. Every tick is (65536-TM1_STAR_VAL) number of ticks from TM1. 
    return (REG_TM1D - TM1_START_VAL) + ((REG_TM2D - TM2_START_VAL) * SAMPLES_PER_BEAT);
}

#define NUM_DIR_KEYS 4
#define NUM_INT_KEYS 5
#define DEBOUNCE_MS16 320 //20ms, 320 ms*16
const u16 interrupt_keys[] = {KEY_LEFT, KEY_DOWN, KEY_UP, KEY_RIGHT, KEY_START}; //makes it easy to iterate through keys
const u16 KEY_INTERRUPTS_MASK = interrupt_keys[0] | interrupt_keys[1] | interrupt_keys[2] | interrupt_keys[3] | interrupt_keys[4];
u32 key_time[NUM_INT_KEYS]; //keeps track of when the last thing happened to this key, onset or offset. 
int key_needs_handling[NUM_INT_KEYS]; //boolean. if true, key had an onset and it hasn't been handled yet. 

void handleKey() {
    //the current time, in ms*16
    u32 curr_time = current_time();

    //get keys currently pressed. ignore non-interrupt keys and keys with disabled interrupts (currently pressed)
    u16 valid_keys = ~REG_KEYINPUT & KEY_INTERRUPTS_MASK & REG_KEYCNT;

    //for each interrupt key...
    for (int i = 0; i < NUM_INT_KEYS; i++) {
        if (valid_keys & interrupt_keys[i]) { //if this key is on...
            REG_KEYCNT &= ~(interrupt_keys[i]); //disable this key's interrupt, regardless of if it's a valid input or not
            //ignore the input if it happened too soon after the button was released (bouncing, most likely)
            if ((curr_time - key_time[i]) > DEBOUNCE_MS16) { //if it happened significantly after...
                //the key was pressed! the time is now, and it needs to be handled once vblank starts
                key_time[i] = curr_time;
                key_needs_handling[i] = 1;
            }
        }
    }
}


int currentNoteIndex[4]; //the notes that should be played next
int score;
int songPlaying = 0;

void startSong() {
    songPlaying = 1;
    for (int i = 0; i < NUM_DIR_KEYS; i++) {
        currentNoteIndex[i] = 0;
    }
    score = 0;

    REG_DMA1SAD = (unsigned long)BrainRe_16kHz_bin; //dma1 source, the binary for the song
    REG_DMA1DAD = (vu32) &REG_FIFO_A; //write to FIFO A address
    REG_DMA1CNT |= DMA_ENABLE; //enable DMA

    REG_TM1CNT &= ~TM_ENABLE; //stop timers
    REG_TM2CNT &= ~TM_ENABLE;
    REG_TM1CNT |= TM_ENABLE; //restart timers
    REG_TM2CNT |= TM_ENABLE;
}

void stopSong() {
    songPlaying = 0;
    REG_DMA1CNT &= ~DMA_ENABLE; //stop DMA
    //REG_TM1CNT &= ~TM_ENABLE; //stop timers
    //REG_TM2CNT &= ~TM_ENABLE;
}

//SCRAPPED FOR TIME
//couldn't find a good hit sound that sounded good
//what a shame
void startHitSound() {
    /*
    REG_DMA2SAD = (unsigned long)hihat_bin; //dma1 source, the binary for the song
    REG_DMA2DAD = (vu32) &REG_FIFO_B; //write to FIFO A address
    REG_DMA2CNT |= DMA_ENABLE; //start DMA

    REG_TM3CNT &= ~TM_ENABLE; //stop timer
    REG_TM3CNT |= TM_ENABLE; //reset timer
    */
}

void stopHitSound() {
    REG_DMA2CNT &= ~DMA_ENABLE; //stop DMA
    REG_TM3CNT &= ~TM_ENABLE; //stop timer
}

//enum for supported messages
typedef enum eMsgType {
    HIT=0, OK, MISS, DONE, CLEAR
} eMsgType;
//displays a message for whether you hit, ok'd, missed, or if the song is done. 
//0 = hit, 1 = ok, 2 = miss, 3 = done. 4 clears the message. 
void dispMessage(eMsgType msg) {
    const int MSG_WIDTH = 4;
    const int MSG_HEIGHT = 2;
    const int MSG_X = 17;
    const int MSG_Y = 17;
    for (int i = 0; i < MSG_WIDTH; i++) {
        for (int j = 0; j < MSG_HEIGHT; j++) {
            if (msg != 4) {
                se_mem[SBB_MAP][(MSG_Y+j)*32 + (MSG_X+i)] = BG_MSGSTART + msg*MSG_WIDTH*MSG_HEIGHT + j*MSG_WIDTH + i;
            } else {
                se_mem[SBB_MAP][(MSG_Y+j)*32 + (MSG_X+i)] = BG_BLANK_TILE;
            }
        }
    }
}

OBJ_ATTR obj_buffer[128];


int main() {
    //play a mono sound at 16khz
    //uses timer 0 as sampling rate source
    //set up timer 0 to be 16kHz
    //Formula for playback frequency is: 0xFFFF-round(cpuFreq/playbackFreq)
    REG_TM0D = 0xFBE6; //16khz playback freq
    REG_TM0CNT = TM_ENABLE; //enable timer0

    //set up timer 1 (cascades off of timer 0) to be 1Hz
    REG_TM1D = TM1_START_VAL; //65,536 - 16,000, overflows every 16k ticks. so, every second. 
    REG_TM1CNT = TM_CASCADE; //cascading from timer0

    //set up timer 2 (cascades off of timer 1) to interrupt when song should be done
    REG_TM2D = TM2_START_VAL; //overflows after 403 beats, about 3:09. 
    REG_TM2CNT = TM_CASCADE; //cascading from timer1
    //interrupt time!
    irq_init((fnptr)isr_master);
    irq_add(II_TIMER2, stopSong);

    //set up timer 3 (independent), interrupts hit sound & stops it
    //should last about half a second
    REG_TM3D = 0x8000; //start halfway
    REG_TM3CNT = TM_FREQ_256; //every 256 cpu cycles, advance the timer once
    irq_add(II_TIMER3, stopHitSound);

    //THIS LINE. THIS LINE IS SO INCREDIBLY DUMB AND STUPID THAT I'M LEAVING IT HERE. 
    //THE DEPTHS OF HOW BADLY DESIGNED THIS IS ARE TOO MALIGNANT TO DESCRIBE WITH ENGLISH WORDS. 
    //I HATE EVERYTHING THIS LINE STANDS FOR. I EVENTUALLY FIGURED IT OUT. IT TOOK AN HOUR. 
    //as an exercise to the reader, consider and research how dogshit this line of code is. i'm not explaining this garbage. 
    //REG_SNDDSCNT=0x0b0F; //enable DS A&B + fifo reset + use timer0 + max volume to L and R

    //Set up general sound control registers:
    //DSound A&B volume to 100%, enable on left and right speakers, use timer 0, enable FIFO reset
    REG_SNDDSCNT = SDS_A100 | SDS_B100 | SDS_AR | SDS_AL | SDS_BR | SDS_BL | SDS_ATMR0 | SDS_BTMR0 | SDS_ARESET | SDS_BRESET;
    //turn sound chip on. no volume can be heard otherwise
    REG_SNDSTAT = SSTAT_ENABLE;

    //DMA to "audio mode". Repeat, and set to Refresh (aka special, aka audio for DMA1). also, enable DMA transfer
    //technically, DMA_32 (copy 32 bits at a time) shouldn't be necessary and should be set automatically because we're
    // in audio mode. but if it's not there, mGBA freaks out. So, manual set it is! No problem, but different from what GBATek tells me. 
    REG_DMA1CNT = DMA_REPEAT | DMA_AT_REFRESH | DMA_32; 
    REG_DMA2CNT = DMA_REPEAT | DMA_AT_REFRESH | DMA_32;  //same goes for DMA2

    //GRAPHICS SECTION!!!
    // Load palette
	memcpy16(pal_bg_mem, bkgnd_songPal, bkgnd_songPalLen / sizeof(u16));
	// Load tiles into CBB 0
	memcpy32(&tile_mem[0][0], bkgnd_songTiles, bkgnd_songTilesLen / sizeof(u32));
	// Load map into SBB 30
	memcpy32(&se_mem[SBB_MAP][0], bkgnd_songMap, bkgnd_songMapLen / sizeof(u32));

	// set up BG0 for a 4bpp 32x32t map, using
	//   using charblock 0 and screenblock 31
	REG_BG0CNT= BG_CBB(0) | BG_SBB(30) | BG_4BPP | BG_REG_32x32;
	REG_DISPCNT= DCNT_MODE0 | DCNT_BG0;
    
    //OBJECT SECTION!!!
    // Places the glyphs of a 4bpp boxed ARROWS sprites
	//   into LOW obj memory (cbb == 4)
	memcpy32(&tile_mem[4][0], arrowsTiles, arrowsTilesLen / sizeof(u32));
	memcpy16(pal_obj_mem, arrowsPal, arrowsPalLen / sizeof(u16));
    
	oam_init(obj_buffer, 128);
    
	REG_DISPCNT |= DCNT_OBJ | DCNT_OBJ_1D;

    const int SLOTS_PER_DIR = 8;
    //each type of arrow has 8 slots in oam reserved for it. 
    //flaw: no more than 8 of the same arrow can be on screen at once because of this. 
    // but like...it doesn't matter. 8 similar notes at once? are you crazy?
    //for each key direction...
    for (int i = 0; i < NUM_DIR_KEYS; i++) {
        for (int j = 0; j < SLOTS_PER_DIR; j++) {
            obj_set_attr(&obj_buffer[i*SLOTS_PER_DIR + j],
                ATTR0_SQUARE,				// Square, regular sprite
                ATTR1_SIZE_32,					// 32x32p,
                ATTR2_PALBANK(0) | i*16);		// palbank 0, tile 0 / 16 / 32 / 48
            obj_set_pos(&obj_buffer[i*SLOTS_PER_DIR + j], 0, -32); //offscreen, don't matter where
        }
    }
    //last four sprites will be bottom arrows
    const int TARGET_ARROW_OFFSET = NUM_DIR_KEYS * SLOTS_PER_DIR;
    for (int i = 0; i < NUM_DIR_KEYS; i++) {
        obj_set_attr(&obj_buffer[i + TARGET_ARROW_OFFSET],
            ATTR0_SQUARE,				// Square, regular sprite
            ATTR1_SIZE_32,					// 32x32p,
            ATTR2_PALBANK(1) | i*16);		// palbank 1, tile 0 / 16 / 32 / 48
        obj_set_pos(&obj_buffer[i + TARGET_ARROW_OFFSET], i*32, 128); //x-coord is 0 or 32 or 64 or 96, but y=128 always (the bottom)
    }
    oam_copy(oam_mem, obj_buffer, TARGET_ARROW_OFFSET+NUM_DIR_KEYS); // push all the changes to object attribute memory

    dispScore(0);

    //KEYS TIME!
    //enable all keys as relevant for interrupts
    //kcnt_or means any one of them individually can trigger an interrupt. as opposed to kcnt_and,
    // which would need all of them at once to throw an intrrrupt. 
    REG_KEYCNT = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_START | KCNT_OR; 
    irq_add(II_KEYPAD, handleKey); //enable the interrupt for keys
    irq_add(II_VBLANK, NULL); //enable dummy interrupt for vblank, so we can wait until then

    //7,500 samples per beat!!

    int nowTime;

    while (1) {
        //wait until vblank to start being funny
        VBlankIntrWait();
        nowTime = current_time();
        if (songPlaying) {
            //check and update game based on how the keys are doing
            for (int i = 0; i < NUM_INT_KEYS; i++) {
                //handle keys that need handlin'
                if (key_needs_handling[i] == 1) {
                    if (i == 4) { //start key
                        stopSong();
                        key_needs_handling[i] = 0;
                        break;
                    }
                    //PROCESS HITS AND ACTIVE MISSES
                    int timing_diff = note_timings[i][currentNoteIndex[i]] - nowTime;
                    if ((-GOOD_TIME < timing_diff) && (timing_diff < GOOD_TIME)) { //in threshold for good time
                        dispMessage(HIT); //good message
                        startHitSound();
                        score += 150;
                        currentNoteIndex[i] += 1;
                    } else if ((-MISS_TIME < timing_diff) && (timing_diff < MISS_TIME)) { //in threshold for okay time
                        dispMessage(OK); //ok message
                        startHitSound();
                        score += 100;
                        currentNoteIndex[i] += 1;
                    } else {
                        dispMessage(MISS); //bad message
                        startHitSound();
                        score -= 100;
                    }
                    key_needs_handling[i] = 0;
                }
                //if a key is disabled and finally becomes un-pressed, re-enable it again and note the time
                if (interrupt_keys[i] & ~REG_KEYCNT & REG_KEYINPUT) {
                    REG_KEYCNT |= interrupt_keys[i]; //make available for interrupt
                    key_time[i] = nowTime;
                }
            }

            //move arrows into position
            const int BEATS_ON_SCREEN = 3;
            //for all arrow types...
            for (int i = 0; i < NUM_DIR_KEYS; i++) {
                //for every arrow object of this type...
                int onScreen = 1; //toggled off when there's no more notes to show
                for (int j = 0; j < SLOTS_PER_DIR; j++) {
                    if (onScreen){ //if we still think this note might need to be rendered:
                        //only display if they should be on screen
                        int note_hit_time = note_timings[i][currentNoteIndex[i] + j];
                        if (note_hit_time == 0) {onScreen = 0; j--; continue;} //note time of 0 is shorthand for "no more notes"

                        int time_until_note = note_hit_time - nowTime;
                        //process passive misses:
                        if (time_until_note < -MISS_TIME) { //if they're too late:
                            dispMessage(MISS); //bad message
                            score -= 200; //subtract points
                            currentNoteIndex[i] += 1; //move to process next note
                            j--; //re-do this part of the for loop again
                            continue;
                        }
                        
                        if (time_until_note > (BEATS_ON_SCREEN * SAMPLES_PER_BEAT)) {onScreen = 0; j--; continue;} //that note's happening later, but not now

                        //if the note is happening now, put it on screen!
                        obj_set_pos(&obj_buffer[i*SLOTS_PER_DIR + j], 
                            i*32, 
                            SCREEN_HEIGHT - 32 - (time_until_note * SCREEN_HEIGHT / (BEATS_ON_SCREEN * SAMPLES_PER_BEAT)));
                    } else {
                        obj_set_pos(&obj_buffer[i*SLOTS_PER_DIR + j], 0, -32);
                    }
                }
            }
            oam_copy(oam_mem, obj_buffer, TARGET_ARROW_OFFSET); // put all the arrow changes from the buffer into real oam

            //prevent negative score, my display can't handle it
            if (score < 0) {score = 0;}
            dispScore(score);
        } else { //if song not playing:
            if (interrupt_keys[4] & ~REG_KEYCNT & REG_KEYINPUT) {
                REG_KEYCNT |= interrupt_keys[4]; //make available for interrupt
                key_time[4] = nowTime;
            }
            if (key_needs_handling[4] == 1) {
                key_needs_handling[4] = 0;
                startSong();
            }
        }
        
    }

    return 0;
}