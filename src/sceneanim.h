/*
 * sceneanim.h - a scene's animations: Smacker videos in the scene's
 * folder that play into its background picture, started by its script
 * (engine function 160, silver.exe 0x00512240).
 *
 * f160(name, flags, preload, control) opens
 * levels/<level>/<scene>/<name>.smk and puts it at (SCRIPT_VAR_PLACE_X,
 * SCRIPT_VAR_PLACE_Y) in the background. Flag 1 loops it; without it the
 * video plays once, holds its last frame three ticks and ends. A
 * control block, when given, is two words the script sees: [0] 0 holds
 * the video on the frame it shows, -1 once it has ended; [1] the frame
 * shown.
 */

#ifndef SLV_SCENEANIM_H
#define SLV_SCENEANIM_H


#define SCENEANIM_MAX 32
#define SCENEANIM_LOOP 1u
#define SCENEANIM_HIDDEN 0x40000000u    /* flag word bit the draw skips on */
#define SCENEANIM_NO_FIRST 0x80000000u  /* held: do not show its first frame */

struct background;

/* Gives the scripts engine function 160, for the scene `level`/`scene`
 * whose background the videos draw into. */
void sceneanim_begin(const char *level, const char *scene, struct background *bg);

/* One tick of every animation, `ms` milliseconds long. */
void sceneanim_tick(int ms);

/* Ends every animation (the scene is left). */
void sceneanim_end(void);

#endif /* SLV_SCENEANIM_H */
