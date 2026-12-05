// SPDX-License-Identifier: MIT
// Offline tests for the draw recording's state shadow (core/vr/ReplayStateShadow, research/118): which recorded sets
// only repeat the state the recording already set since its tail mark.

#include "core/vr/ReplayStateShadow.hpp"

#include <cstdint>
#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ReplayStateShadowTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace rs = mevr::vr::replay_state;

void* P(std::uintptr_t n) { return reinterpret_cast<void*>(n * 16); }

void TestPointers() {
    rs::Shadow s;
    void* a[2] = {P(1), P(2)};
    CHECK(!s.Pointers(rs::Table::ShaderResources, 1, 0, 2, a));   // unknown at first
    CHECK(s.Pointers(rs::Table::ShaderResources, 1, 0, 2, a));    // the same again
    CHECK(s.Pointers(rs::Table::ShaderResources, 1, 1, 1, a + 1)); // a subset of it
    CHECK(!s.Pointers(rs::Table::ShaderResources, 0, 0, 2, a));   // another stage: its own slots
    void* b[2] = {P(1), P(3)};
    CHECK(!s.Pointers(rs::Table::ShaderResources, 1, 0, 2, b));   // one slot differs
    CHECK(s.Pointers(rs::Table::ShaderResources, 1, 0, 2, b));    // and the shadow took it
    void* c[3] = {P(1), P(3), nullptr};
    CHECK(!s.Pointers(rs::Table::ShaderResources, 1, 0, 3, c));   // slot 2 was never set: unknown, even as null
}

void TestNullShaders() {
    // The RHI sets all five stages every draw, the null hull, domain and geometry shaders included.
    rs::Shadow s;
    void* none[1] = {nullptr};
    CHECK(!s.Pointers(rs::Table::Shader, 3, 0, 1, none));   // unknown: a null must be recorded once
    CHECK(s.Pointers(rs::Table::Shader, 3, 0, 1, none));
    CHECK(s.Pointers(rs::Table::Shader, 3, 0, 1, none));
    void* vs[1] = {P(7)};
    CHECK(!s.Pointers(rs::Table::Shader, 0, 0, 1, vs));
    CHECK(s.Pointers(rs::Table::Shader, 3, 0, 1, none));    // stages are separate
}

void TestForget() {
    rs::Shadow s;
    void* cb[1] = {P(4)};
    void* srv[1] = {P(5)};
    s.Pointers(rs::Table::ConstantBuffers, 0, 0, 1, cb);
    s.Pointers(rs::Table::ShaderResources, 1, 3, 1, srv);
    s.ForgetShaderResources();   // an output binding: SRVs unknown, the rest kept
    CHECK(s.Pointers(rs::Table::ConstantBuffers, 0, 0, 1, cb));
    CHECK(!s.Pointers(rs::Table::ShaderResources, 1, 3, 1, srv));
    CHECK(s.Pointers(rs::Table::ShaderResources, 1, 3, 1, srv));
    s.Forget();                   // the tail mark: everything unknown
    CHECK(!s.Pointers(rs::Table::ConstantBuffers, 0, 0, 1, cb));
    CHECK(!s.Pointers(rs::Table::ShaderResources, 1, 3, 1, srv));
    CHECK(!s.InputLayout(P(9)));
    CHECK(s.InputLayout(P(9)));
    s.Forget();
    CHECK(!s.InputLayout(P(9)));
}

void TestOutOfRange() {
    rs::Shadow s;
    void* p[2] = {P(1), P(2)};
    CHECK(!s.Pointers(rs::Table::ShaderResources, 2, rs::kShaderResourceSlots - 1, 2, p));   // past the table: never redundant
    CHECK(!s.Pointers(rs::Table::ShaderResources, 2, rs::kShaderResourceSlots - 1, 2, p));
    CHECK(s.Pointers(rs::Table::ShaderResources, 2, rs::kShaderResourceSlots - 1, 1, p));    // the slot inside was kept
    CHECK(!s.Pointers(rs::Table::Samplers, rs::kStages, 0, 1, p));                           // no such stage
    CHECK(!s.Pointers(rs::Table::Samplers, 0, 0, 0, p));                                     // nothing set
    CHECK(!s.Pointers(rs::Table::Samplers, 0, 0, 1, nullptr));
}

void TestInputAssembly() {
    rs::Shadow s;
    void* vb[2] = {P(1), P(2)};
    std::uint32_t strides[2] = {32, 16}, offsets[2] = {0, 0};
    CHECK(!s.VertexBuffers(0, 2, vb, strides, offsets));
    CHECK(s.VertexBuffers(0, 2, vb, strides, offsets));
    std::uint32_t moved[2] = {0, 64};
    CHECK(!s.VertexBuffers(0, 2, vb, strides, moved));   // the same buffer at another offset is a real set
    CHECK(!s.IndexBuffer(P(3), 57, 0));
    CHECK(s.IndexBuffer(P(3), 57, 0));
    CHECK(!s.IndexBuffer(P(3), 42, 0));                  // another format
    CHECK(!s.Topology(4));
    CHECK(s.Topology(4));
    CHECK(!s.Topology(5));
}

void TestOutputMerger() {
    rs::Shadow s;
    float const f[4] = {0.5f, 0.5f, 0.5f, 1.0f};
    CHECK(!s.BlendState(P(1), f, 0xFFFFFFFFu));
    CHECK(s.BlendState(P(1), f, 0xFFFFFFFFu));
    CHECK(!s.BlendState(P(1), nullptr, 0xFFFFFFFFu));    // a null factor is (1, 1, 1, 1), not f
    float const ones[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    CHECK(s.BlendState(P(1), ones, 0xFFFFFFFFu));
    CHECK(!s.BlendState(P(1), ones, 0x1u));
    CHECK(!s.DepthStencilState(P(2), 0));
    CHECK(s.DepthStencilState(P(2), 0));
    CHECK(!s.DepthStencilState(P(2), 1));
    CHECK(!s.RasterizerState(P(3)));
    CHECK(s.RasterizerState(P(3)));
}

} // namespace

int RunReplayStateShadowTests() {
    gFailures = 0;
    TestPointers();
    TestNullShaders();
    TestForget();
    TestOutOfRange();
    TestInputAssembly();
    TestOutputMerger();
    return gFailures;
}
