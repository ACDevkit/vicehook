# License plates

What ViceHook knows about the plate text on a vehicle in build 1.0.2.1, and how `vehiclePlateGet` and
`vehiclePlateSet` use it. The game has no native to set a plate or read its text. Its only plate native is
`GET_VEHICLE_PLATE_TYPE`, which looks a style up from the vehicle's model tags.

## What the game keeps

Every entity that is drawn has a render object in one pool: 1000 slots of 0x530 bytes, with a free list. For a vehicle:

| Where | What |
|---|---|
| object + 0x08 | the engine entity that owns it (the low 4 bits are flags) |
| object + 0x504 | a float the game's update writes each frame (a distance used for level of detail) |
| object + 0x508 | the plate text: 8 ASCII bytes, no NUL |
| object + 0x514 | a 32-bit value that is the same for one model |

The game's own plates are random: 3 characters, two spaces, 3 characters, for example `AH3  76Y`. The first
character is A to I, the second A to Z, then a digit, two digits and a letter. The two spaces are where the peach
logo sits on the plate.

To find a vehicle's object, the game looks it up by the id at entity + 0x9C. `vehiclePlateGet` calls that same lookup,
so it needs no pool address.

## When the text is made

The pool hands out the slot and clears it when the vehicle is made. About a second later, on another thread, the
plate setup runs (game + 0x1293F30). It makes a random text only if those 8 bytes are still zero, and draws the
plate from what is there.

So a text written into the object before the setup runs is the plate. We checked it in game: with a text written
into a new car's object, the car wore a Leonida plate reading that text.

A text written after the setup has run changes the 8 bytes and not the plate. The plate texture is built once, and
sending the camera far away and back doesn't rebuild it. `vehiclePlateSet` therefore works only for a car that was
made a moment ago, and says FALSE for one whose plate is drawn.

## What isn't known

- The plate's style (the state, the colours) isn't set from the text. It comes from the model. The 32-bit value at
  object + 0x514 is the same for every car of one model, but changing it was not tried.
- A way to change a plate that is already drawn. The setup could be run again with the arguments of its first run;
  that was not tried.

## How it was found

Python read the game's memory for the text of a plate seen in a picture, which gave one place. Hardware watchpoints
(the debug registers on every thread, set from a debugger) then showed that nothing reads that text again after the
plate is drawn, and which code writes it. The pool's allocator is game + 0x32F990 and its constructor
game + 0x32FC90 (which clears the text); the text is made in the plate setup.
