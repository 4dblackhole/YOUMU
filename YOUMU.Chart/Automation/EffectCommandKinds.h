#pragma once
#include "Model/Submodules/EffectDocument.h"
#include <iosfwd>

// What one EffectCommandType means in a YME: the target and options its line takes, the values it allows and
// how the editor writes it back. EffectCommandType stays the stored tag; the section and command names that
// select a kind stay in EffectParser's SetCommandKind and ChartEditor's EffectSection.
class IEffectCommandKind
{
  public:
    virtual ~IEffectCommandKind() = default;

    // Parsing: checks the token after the command name. A zone state turns its ON/OFF into the value here.
    virtual void AcceptParsedTarget(EffectCommand &) const
    {
    }
    // A zone state is ON/OFF only; every other kind takes Value, or From, To and Curve on an Area.
    [[nodiscard]] virtual bool TakesValues() const noexcept
    {
        return true;
    }
    [[nodiscard]] virtual bool AcceptsExclude(const EffectCommand &) const noexcept
    {
        return false;
    }

    // Validation: throws for a finite value, or a target set in memory, that this kind cannot play.
    virtual void ValidateValue(double) const
    {
    }
    virtual void ValidateTarget(const EffectCommand &) const
    {
    }

    // Writing: the command name and its target token after '#', then a zone state's own options.
    virtual void WriteCommand(std::ostream &out, const EffectCommand &command) const = 0;
    virtual void WriteStateOptions(std::ostream &, const EffectCommand &) const
    {
    }
};

// The static kind object for a tag. A tag outside the enum behaves like Custom: no rules and no YME form.
[[nodiscard]] const IEffectCommandKind &EffectCommandKindFor(EffectCommandType type) noexcept;
