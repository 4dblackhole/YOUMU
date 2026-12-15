#pragma once
#include "Model/Submodules/EditError.h"
#include "Model/Submodules/EffectDocument.h"
#include <iosfwd>
#include <optional>
#include <string_view>

// What one EffectCommandType means in a YME: the target and options its line takes, the values it allows and
// how the editor writes it back. EffectCommandType stays the stored tag; the section and command names that
// select a kind stay in EffectParser's SetCommandKind and ChartEditor's EffectSection.
class IEffectCommandKind
{
  public:
    virtual ~IEffectCommandKind() = default;

    // Parsing: takes the token after the command name (empty without one) into the command, or the error for a
    // token this kind does not take. A zone state turns its ON/OFF into the value here.
    [[nodiscard]] virtual std::optional<EditError> AcceptParsedTarget(EffectCommand &, std::string_view) const
    {
        return std::nullopt;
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

    // Validation: the error for a finite value, or a target set in memory, that this kind cannot play.
    [[nodiscard]] virtual std::optional<EditError> CheckValue(double) const
    {
        return std::nullopt;
    }
    [[nodiscard]] virtual std::optional<EditError> CheckTarget(const EffectCommand &) const
    {
        return std::nullopt;
    }

    // Writing: the command name and its target token after '#', then a zone state's own options.
    virtual void WriteCommand(std::ostream &out, const EffectCommand &command) const = 0;
    virtual void WriteStateOptions(std::ostream &, const EffectCommand &) const
    {
    }
};

// The static kind object for a tag. A tag outside the enum behaves like Custom: no rules and no YME form.
[[nodiscard]] const IEffectCommandKind &EffectCommandKindFor(EffectCommandType type) noexcept;
