#pragma once
#include "OptionsGroup.h"

#include <string>
#include <string_view>

// A small heading inside a section, over the fields it names: its caption and a line from there to the fields' right
// edge. A group that has one counts it as its first field, BareFieldHeight(HeadingHeight) tall.
class OptionsHeading
{
  public:
    // At the next field's top, with the nodes Options.Heading.<name> and the same with .Line.
    void Create(OptionsContext &context, const std::string &name);
    void Refresh(const OptionsContext &context, std::string_view textKey);
    // Every frame while the drawer shows: the line begins where the drawn caption ends.
    void Update();
    void Shutdown() noexcept;

  private:
    // Nodes of the options panel's Canvas, which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> caption_, line_;
};
