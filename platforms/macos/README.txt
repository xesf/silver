Silver for macOS 11 and later (Apple and Intel Macs)

You need your own copy of the game: Steam, GOG or the CDs. If the Steam
release is installed on this Mac, the program finds it: go to step 3.

1. Create this folder in your home folder:
       Library/Application Support/Silver/data
   (in the Finder: Go > Go to Folder, then ~/Library/Application Support)
2. Copy the game's files into it: the silver folder (it holds levels, chars,
   sprites, sound and intro), fixed.pal, and the languages folder if your
   release has one.
3. Move Silver.app to your Applications folder.
4. The app is not signed with an Apple developer account, so macOS blocks
   it the first time. In Terminal, run:
       xattr -dr com.apple.quarantine /Applications/Silver.app
5. Open Silver.

A "data" folder next to Silver.app also works.

Saves and settings are in ~/Library/Application Support/Silver.

Help and source code: https://github.com/xesf/silver
