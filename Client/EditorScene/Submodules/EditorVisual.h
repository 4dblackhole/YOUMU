#pragma once
#include "EditorAction.h"
#include "PhantomCore.h"
#include <functional>
#include <vector>

class EditorVisual final : public PhantomCore::Visual2DComponent
{
  public:
    void Clear() noexcept
    {
        pendingRectangles_.reset();
        packets_.clear();
        usedBatches_ = 0;
    }
    void AddRectangle(PhantomCore::Rect bounds, PhantomCore::Color color, float radius)
    {
        if (!pendingRectangles_)
        {
            pendingRectangles_ = NextBatch();
            PhantomCore::DrawPacket batch;
            batch.content = PhantomCore::RectangleBatchPacket{pendingRectangles_};
            packets_.push_back(std::move(batch));
        }
        pendingRectangles_->push_back({bounds, color, radius});
    }
    void AddPacket(PhantomCore::DrawPacket packet)
    {
        pendingRectangles_.reset();
        packets_.push_back(std::move(packet));
    }
    void Finish() noexcept { pendingRectangles_.reset(); }
    void AppendDrawPackets(std::vector<PhantomCore::DrawPacket> &output) const override
    {
        output.insert(output.end(), packets_.begin(), packets_.end());
    }
  private:
    // The next batch of this build: a batch of an earlier build that only this visual still holds, emptied, or a
    // new one while the renderer still holds the earlier one.
    std::shared_ptr<std::vector<PhantomCore::RectanglePrimitive>> NextBatch()
    {
        if (usedBatches_ == batches_.size())
            batches_.emplace_back();
        auto &batch = batches_[usedBatches_++];
        if (batch && batch.use_count() == 1)
            batch->clear();
        else
            batch = std::make_shared<std::vector<PhantomCore::RectanglePrimitive>>();
        return batch;
    }

    std::vector<PhantomCore::DrawPacket> packets_;
    // Every batch this visual made, in the order a build uses them; the first usedBatches_ belong to this build.
    // A batch is shared with its packet and with the renderer while it draws it, so it is refilled only once
    // nothing else holds it.
    std::vector<std::shared_ptr<std::vector<PhantomCore::RectanglePrimitive>>> batches_;
    std::size_t usedBatches_{};
    // Shared with the last batch packet in packets_ (RectangleBatchPacket::rectangles is a shared handle). It is filled
    // only until Finish or the next AddPacket; the renderer copies the handle when it appends the packets.
    std::shared_ptr<std::vector<PhantomCore::RectanglePrimitive>> pendingRectangles_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
struct Control
{
    PhantomCore::Rect rect;
    EditorAction click;
};
