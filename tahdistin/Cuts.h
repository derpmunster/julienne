/*
  ==============================================================================
    Tahdistin - Cuts.h

    What was cut, silenced and faded by hand. The recording itself never
    changes: this is only a list of which parts of it follow each other and how
    loud they are, so everything can be undone.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

namespace julienne::tahdistin
{

/** A part of the recording, in frames, and its gain at the beginning and at the end. */
struct Piece
{
    int from = 0, to = 0;
    float in = 1.0f, out = 1.0f;

    int length() const noexcept { return to - from; }
    bool operator== (const Piece&) const = default;
};

/** Something that was done there, to be shown on the paper. */
struct Change
{
    enum class Kind { cut, silence, fadeIn, fadeOut, asPlayed } kind = Kind::cut;
    int from = 0, to = 0;                       // frames of the take. A cut has no length there
    int removed = 0;                            // by a cut: frames of the recording

    bool operator== (const Change&) const = default;
};

/** All positions here are frames of the take as it is after the earlier cuts. */
class Cuts
{
public:
    Cuts() = default;
    explicit Cuts (int frames) : pieces { { 0, frames } } {}
    explicit Cuts (std::vector<Piece> all) : pieces (std::move (all)) {}

    int length() const noexcept;
    const std::vector<Piece>& all() const noexcept { return pieces; }

    void remove (int from, int to);             // what comes after it moves up
    void keepOnly (int from, int to);
    void silence (int from, int to);            // what comes after it stays where it is
    void fadeIn (int from, int to);
    void fadeOut (int from, int to);

    /** Which frame of the recording is played there. */
    int inRecording (int frame) const noexcept;

    /** The other way round. -1 if it was cut away. */
    int inTake (int frameOfRecording) const noexcept;

    /** Where joins are, for the window. */
    std::vector<int> joins() const;

    /** All that differs from a recording of so many frames, in order. */
    std::vector<Change> changes (int frames) const;

    /** The take, after `lead` frames of silence. Joins are too soft to click. 16 bits stay 16 bits. */
    AudioData render (const AudioData& recording, int lead) const;

    bool operator== (const Cuts&) const = default;

private:
    size_t split (int frame);                   // returns the piece that begins there
    template <typename Change> void each (int from, int to, Change);
    void bend (int from, int to);
    void tidy();

    std::vector<Piece> pieces;
};

} // namespace julienne::tahdistin
