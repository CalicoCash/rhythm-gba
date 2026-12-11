hello! this will be an informal readme, so bear with me. 

this is a little barebones rhythm game that I made to be compatible with the GBA. 
it was tested in the mGBA emulator, i don't own an actual gameboy advance.

it might not be great on physical hardware, the music uses PCM wav files instead of 
tracker music, so each song is around 3 magabytes. which is a lot for the gba. fortunately, 
i'm not running it on an actual GBA, so that isn't an issue to me. 

to compile the project, you'll need devkitPro's gba toolkit. make sure $DEVKITARM and 
$DEVKITPRO are environment variables in your terminal of choice, or it won't work. 

to compile, just use the command "make". the makefile should handle the rest. 

to run the game on the mGBA emulator, use the command "mgba rhythm-game.gba". 
alternatively, use the command "mgba-qt" and use the graphical interface to select rhythm-game.gba to play. 

after booting the game up, press the START button to begin the song. arrows will fall down, 
hit the direction buttons as they reach the indicator on the bottom of the screen to get a better score. 
there's no winscreen, just press START to begin / end the music at any time. 

the beatmap for the song i've included ("Brainstorm - Remaster" by Checkpoint!) only lasts like 20 seconds, 
so this is more of a demo than anything complete. there's also no song selector right now, so it's just the one. 

I might come back to this to make it better, i might not. seems a waste to learn all that 
gba programming knowledge and only apply it to write a couple hundred lines of code. 