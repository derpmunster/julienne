/*
  ==============================================================================
    Julienne - ShortSounds.h

    A kick, a snare or a plucked string fades by itself, however fast the song
    goes. Stretched with the tempo it sounds drawn out. A pad, a voice or a
    crash has no length of its own and has to fill the slower bar.

    So the loader decides once, for every hit and in every layer, which of the
    two it is, from how the level goes on after the attack:

      - a sharp start and then a steady fall is a short sound;
      - where the fall runs into something that no longer falls (a held note, the
        room, a cymbal) the short sound is over and the rest lies underneath;
      - a pitch that drops in the bass is a kick, even when it rings for long;
      - one note of a piano or a guitar may fade too slowly to tell. If the whole
        loop sounds like struck or plucked strings, its notes count as such.

    What it finds goes into the pieces of each layer: how long a sound keeps its
    recorded speed, how fast it goes on fading after that, band by band, and how
    far. A kick may not take the note under it down with it, so no band fades
    further than to the level that the sounds around it settle at.

    Being wrong costs more one way than the other: a hole in a held chord is
    worse than a pluck that rings a little too long. Doubt therefore counts as
    held, and half a doubt as half.
  ==============================================================================
*/
#pragma once

#include "Layers.h"

namespace julienne
{

/** Fills in what Layers knows about the sounds in it. Runs on the loader thread.
    Returns whether the loop is one long wash without a quiet moment, see WashPlayer. */
bool findShortSounds (Layers&, double sampleRate);

} // namespace julienne
