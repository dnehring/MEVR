// SPDX-License-Identifier: MIT
#pragma once
// research/118, stage 0 and stage 2: the state a draw recording has set since its tail mark, to tell a call that only
// repeats it. A set is redundant when every slot it names is known and already holds what it sets: replaying the
// recording without it leaves the context in the same state, because the replay issues the same earlier sets.
//
// Unknown until set: everything at Forget() (the tail mark, a call the recording didn't see that may change state).
// The shader-resource slots of every stage become unknown at an output binding (render targets, UAVs): the runtime
// unbinds an SRV whose resource becomes an output, so a set after it is real even when the pointer matches.
// Viewports, scissor rects, render targets and UAVs are never judged here (the replay rewrites them).
//
// Game- and D3D-independent (pointers are void*, enums plain numbers), so mevr-tests covers the rules.

#include <array>
#include <cstdint>
#include <cstring>

namespace mevr::vr::replay_state {

// The per-stage pointer tables, in the recorder's op order (Op::SetConstantBuffers, SetShaderResources, SetSamplers).
enum class Table : std::uint8_t { ConstantBuffers = 0, ShaderResources = 1, Samplers = 2, Shader = 3 };
constexpr unsigned kStages = 6;              // VS, PS, GS, HS, DS, CS (the recorder's stage numbers)
constexpr unsigned kConstantBufferSlots = 14;
constexpr unsigned kShaderResourceSlots = 32; // the engine binds far fewer; a set above this is never judged redundant
constexpr unsigned kSamplerSlots = 16;
constexpr unsigned kVertexBufferSlots = 16;

class Shadow {
public:
    // Everything unknown.
    void Forget() {
        ++gen_;
        ++srvGen_;
    }
    // Every stage's shader-resource slots unknown (an output was bound).
    void ForgetShaderResources() { ++srvGen_; }

    // A per-stage table set (start, count, pointers): true when it repeats the shadow; the shadow takes the values either way.
    bool Pointers(Table table, unsigned stage, unsigned start, unsigned count, void* const* ptrs) {
        if (stage >= kStages || count == 0 || ptrs == nullptr) {
            return false;
        }
        Slot* slots = nullptr;
        unsigned size = 0;
        std::uint32_t gen = gen_;
        switch (table) {
        case Table::ConstantBuffers: slots = cb_[stage].data(); size = kConstantBufferSlots; break;
        case Table::ShaderResources: slots = srv_[stage].data(); size = kShaderResourceSlots; gen = srvGen_; break;
        case Table::Samplers: slots = sampler_[stage].data(); size = kSamplerSlots; break;
        case Table::Shader: slots = &shader_[stage]; size = 1; break;
        }
        // Fields written one by one, and only when they change: a whole-struct assignment built the slot on the stack
        // and read it back with one wide load, a store-forwarding stall on every slot (research/118 stage 2's first run:
        // 3% of the render thread on that one instruction).
        bool same = start + count <= size;
        for (unsigned i = 0; i < count && start + i < size; ++i) {
            Slot& s = slots[start + i];
            void* const p = ptrs[i];
            if (s.gen != gen || s.p != p) {
                same = false;
                s.p = p;
                s.gen = gen;
            }
        }
        return same;
    }
    // One pointer of the context's own state (input layout, rasterizer state).
    bool InputLayout(void* layout) { return One(inputLayout_, layout); }
    bool RasterizerState(void* state) { return One(rasterizer_, state); }

    bool VertexBuffers(unsigned start, unsigned count, void* const* buffers, std::uint32_t const* strides,
        std::uint32_t const* offsets) {
        if (count == 0 || buffers == nullptr || strides == nullptr || offsets == nullptr) {
            return false;
        }
        bool same = start + count <= kVertexBufferSlots;
        for (unsigned i = 0; i < count && start + i < kVertexBufferSlots; ++i) {
            VertexSlot& s = vb_[start + i];
            if (s.gen != gen_ || s.p != buffers[i] || s.stride != strides[i] || s.offset != offsets[i]) {
                same = false;
                s.p = buffers[i];
                s.stride = strides[i];
                s.offset = offsets[i];
                s.gen = gen_;
            }
        }
        return same;
    }
    bool IndexBuffer(void* buffer, std::uint32_t format, std::uint32_t offset) {
        bool const same = ib_.gen == gen_ && ib_.p == buffer && ib_.format == format && ib_.offset == offset;
        ib_.p = buffer;
        ib_.format = format;
        ib_.offset = offset;
        ib_.gen = gen_;
        return same;
    }
    bool Topology(std::uint32_t topology) {
        bool const same = topologyGen_ == gen_ && topology_ == topology;
        topology_ = topology;
        topologyGen_ = gen_;
        return same;
    }
    bool BlendState(void* state, float const factor[4], std::uint32_t mask) {
        float f[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // D3D11: a null factor means (1, 1, 1, 1)
        if (factor != nullptr) {
            std::memcpy(f, factor, sizeof(f));
        }
        bool const same = blend_.gen == gen_ && blend_.p == state && blend_.mask == mask && std::memcmp(blend_.factor, f, sizeof(f)) == 0;
        blend_.p = state;
        std::memcpy(blend_.factor, f, sizeof(f));
        blend_.mask = mask;
        blend_.gen = gen_;
        return same;
    }
    bool DepthStencilState(void* state, std::uint32_t reference) {
        bool const same = depth_.gen == gen_ && depth_.p == state && depth_.reference == reference;
        depth_.p = state;
        depth_.reference = reference;
        depth_.gen = gen_;
        return same;
    }

private:
    struct Slot {
        void* p = nullptr;
        std::uint32_t gen = 0;
    };
    struct VertexSlot {
        void* p = nullptr;
        std::uint32_t stride = 0, offset = 0, gen = 0;
    };
    struct IndexSlot {
        void* p = nullptr;
        std::uint32_t format = 0, offset = 0, gen = 0;
    };
    struct BlendSlot {
        void* p = nullptr;
        float factor[4] = {};
        std::uint32_t mask = 0, gen = 0;
    };
    struct DepthSlot {
        void* p = nullptr;
        std::uint32_t reference = 0, gen = 0;
    };
    bool One(Slot& s, void* p) {
        bool const same = s.gen == gen_ && s.p == p;
        s.p = p;
        s.gen = gen_;
        return same;
    }

    // Generation 0 is never current, so a fresh shadow knows nothing.
    std::uint32_t gen_ = 1, srvGen_ = 1;
    std::array<std::array<Slot, kConstantBufferSlots>, kStages> cb_{};
    std::array<std::array<Slot, kShaderResourceSlots>, kStages> srv_{};
    std::array<std::array<Slot, kSamplerSlots>, kStages> sampler_{};
    std::array<Slot, kStages> shader_{};
    Slot inputLayout_{}, rasterizer_{};
    std::array<VertexSlot, kVertexBufferSlots> vb_{};
    IndexSlot ib_{};
    std::uint32_t topology_ = 0, topologyGen_ = 0;
    BlendSlot blend_{};
    DepthSlot depth_{};
};

} // namespace mevr::vr::replay_state
