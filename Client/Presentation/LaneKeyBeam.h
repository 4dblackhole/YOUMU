#pragma once

#include "PhantomCore.h"
#include "Note/Submodules/NoteTypes.h"

// Owns presentation state; the Lane/Canvas owns the sprite node.
class LaneKeyBeam final
{
  public:
    void Initialize(PhantomCore::Visual2DNode &lane, PhantomCore::ImageHandle image,
                    PhantomCore::Size imageSize);
    void SetLayout(float laneWidth, float laneLength);
    // The player's key beam opacity (0..1) for every mode; it scales the beam's fading alpha.
    void SetOpacity(float opacity) noexcept;
    void OnKeyPressed(const NoteProcessResult &result);
    void Update(double deltaSeconds);
    void Reset() noexcept;
    void Shutdown() noexcept;

    [[nodiscard]] static PhantomCore::Color InputColor(
        const NoteProcessResult &result) noexcept;
    [[nodiscard]] static PhantomCore::Color GradeColor(
        JudgementGrade grade) noexcept;
    // POOR (wrong-colour input) beam colour.
    [[nodiscard]] static PhantomCore::Color WrongInputColor() noexcept;
    [[nodiscard]] static bool IsWrongInput(const NoteEvent &event) noexcept;
    // Returned observer is valid only while result is alive and unchanged.
    [[nodiscard]] static const NoteEvent *InputResponse(
        const NoteProcessResult &result) noexcept;

  private:
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node_;
    PhantomCore::Color color_{1, 1, 1, 1};
    float opacity_{1};
    float aspectRatio_{1};
    double elapsedSeconds_{0.2};
};
