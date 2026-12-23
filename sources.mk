# sources.mk - the engine sources every platform builds, relative to the
# repository root. Each platform target adds its own backend from
# src/platforms/.

ENGINE_SRC := \
	src/main.c \
	src/util.c \
	src/clock.c \
	src/rnc.c \
	src/background.c \
	src/sprite.c \
	src/spriteview.c \
	src/smacker.c \
	src/movieview.c \
	src/datafiles.c \
	src/text.c \
	src/font.c \
	src/credits.c \
	src/blend.c \
	src/fxwave.c \
	src/orbital.c \
	src/psys.c \
	src/charfx.c \
	src/shadow.c \
	src/summon.c \
	src/controltext.c \
	src/lightray.c \
	src/glow.c \
	src/silvorb.c \
	src/potion.c \
	src/menu.c \
	src/object.c \
	src/ai.c \
	src/items.c src/mapscreen.c src/invpage.c \
	src/combat.c src/magic.c src/party.c src/projectile.c src/generate.c src/lift.c src/teleport.c src/history.c src/particle.c src/floatnum.c src/fxscript.c src/gameover.c src/scroll.c src/pie.c src/piemenu.c src/show.c src/debugmenu.c \
	src/ground.c \
	src/treasure.c \
	src/sceneanim.c \
	src/sfx.c \
	src/stream.c \
	src/model.c \
	src/anim.c \
	src/camera.c \
	src/render3d.c \
	src/actors.c \
	src/charanim.c \
	src/control.c \
	src/dialog.c \
	src/findpath.c \
	src/movement.c \
	src/player.c \
	src/route.c \
	src/use.c \
	src/door.c \
	src/textbox.c \
	src/scenedepth.c \
	src/modelview.c \
	src/mixer.c \
	src/wave.c \
	src/vorbis.c \
	src/movie.c src/options.c src/save.c \
	src/ogg.c \
	src/theora.c \
	src/scenemap.c \
	src/script.c \
	src/scriptview.c \
	src/banks.c \
	src/level.c \
	src/game.c \
	src/screen.c \
	src/input.c \
	src/viewer.c

# Every host's file names, and the POSIX hosts' folders under them.
FILES_SRC := src/platforms/files.c
POSIX_SRC := $(FILES_SRC) src/platforms/posix.c
