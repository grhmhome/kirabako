KIRABAKO for the Anbernic RG CubeXX
===================================

This is the card the console starts from. Everything on it is an ordinary file:
switch the console off, put the card in a computer and drop files on it.

ADD GAMES
  Copy .kbx files into the Games folder. They are in the Library at the next start.
  Delete a file to remove a game. Your saves stay.

UPDATE KIRABAKO
  Copy the kirabako-update-....kbu file into the Update folder (do not unpack it).
  It is installed at the next start, and Kirabako says so. Games, saves and settings stay.
  If an update does not start three times in a row, the version before it comes back.

Always eject the card on the computer before you pull it out, and switch the console off
before you take the card out of it.

BUTTONS
  Volume + and -          volume
  MENU with volume + / -  brightness
  MENU, held 1 second     back to the Kirabako home screen (START + SELECT does the same)
  Power, short press      sleep and wake up
  Power, held 2 seconds   switch off
  Y = A, B or X = B, A = C (so left to right is A B C, whatever is printed on the buttons)
  L1/L2 = L, R1/R2 = R, START, SELECT, D-pad or left stick
  Other buttons: Kirabako/pad.cfg (an example is there)

THEMES
  Settings > Theme lists your own palettes first: the ones you saved in Palette Studio, and
  palette files in the Palettes folder on this card (.hex .gpl .pal .txt .json). C renames one.
  Any colors are fine. With more than five, Kirabako uses five of them.

IF YOU CAN'T READ THE MENUS ANYMORE
  Switch the console off (hold Power for 2 seconds), put the card in a computer and delete
      Kirabako/settings.cfg
  The standard settings and colors are back at the next start. Games, saves and palettes stay.
  You can also open that file in a text editor and change single settings.

SPEED
  Settings > Display > Frame rate shows the pictures per second in games. After a game,
  Kirabako/last-session.txt has a line about its speed (written when you switch off).

CLOCK
  Settings > Device > Date and time. 12 or 24 hours: Settings > Display.

CARD SLOTS
  This card goes in the left slot (TF1). A second card with games can go in the right slot.

OTHER FILES
  Kirabako/            settings, saves and the installed update. Copy this folder to back it up.
  kirabako-log.txt     written a little after every start. Send it along if something is wrong.
  bootlogo.bmp         the picture shown while the console starts (720 x 720, 32 bits)
