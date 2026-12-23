Silver for web browsers

This folder is a static site: the engine as WebAssembly and one page.
It holds no game files. Put it on any web server, or try it on your
computer: in this folder, run
    python3 -m http.server 8080
and open http://localhost:8080. (Opening index.html as a file does not
work.)

1. In the page, choose Import game folder, and the folder of your own copy
   of the game (Steam, GOG or the CD's SILVER folder).
2. When the import ends, choose Play.

The page copies the files into the browser's storage. Nothing is
uploaded. Saved games go there too, and Remove game keeps them. If you
clear the browser's data for the site, they are lost.

A mouse, a keyboard, a gamepad and touch work. This version has been tried
in Chrome.

Help and source code: https://github.com/xesf/silver
