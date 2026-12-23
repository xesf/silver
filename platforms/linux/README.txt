Silver for Linux (x86_64), including the Steam Deck

You need your own copy of the game: Steam, GOG or the CDs. The program
needs X11 (or XWayland), ALSA, and glibc 2.36 or later.

1. Unpack this folder where you want it, for example ~/Games/silver.
2. If the Steam release is installed, the program finds it. If not, create
   a folder named "data" next to the program, and copy the game's files
   into it: the silver folder (it holds levels, chars,
   sprites, sound and intro), fixed.pal, and the languages folder if your
   release has one.
3. Start silver.sh.

On the Steam Deck, in Desktop Mode, add silver.sh to Steam with
Games > Add a Non-Steam Game. Then start it from Game Mode.

Saves and settings are in ~/.local/share/Silver.

This version has been tried in a virtual desktop, not yet on a Steam Deck.

Help and source code: https://github.com/xesf/silver
