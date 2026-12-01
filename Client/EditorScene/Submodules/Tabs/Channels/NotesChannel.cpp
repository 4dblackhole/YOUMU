#include "NotesChannel.h"
#include <algorithm>

std::wstring NotesChannel::HeadValue(MusicalPosition) const
{
    return std::to_wstring(std::ranges::count_if(state_.Document().Pattern().notes,
                                                 [](const PatternNote &note) { return note.actionType != 2; }));
}

void NotesChannel::DrawPanel(PhantomCore::Rect)
{
    state_.Mode().DrawNotePanel(view_, state_, texts_);
}
