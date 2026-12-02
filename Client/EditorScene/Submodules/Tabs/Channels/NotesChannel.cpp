#include "NotesChannel.h"
#include <string>

std::wstring NotesChannel::HeadValue(MusicalPosition) const
{
    return std::to_wstring(state_.Document().HeadCount());
}

void NotesChannel::DrawPanel(PhantomCore::Rect)
{
    state_.Mode().DrawNotePanel(view_, state_, texts_);
}
