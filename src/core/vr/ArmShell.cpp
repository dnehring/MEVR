// SPDX-License-Identifier: MIT
#include "core/vr/ArmShell.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace mevr::vr::arm_shell {
namespace {

// Bounds-checked little-endian reads; any short read poisons the reader (as core/ik/ContactShapes').
class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}
    bool Ok() const { return ok_; }
    std::size_t Left() const { return bytes_.size() - pos_; }

    template <class T>
    T Get() {
        T value{};
        if (!ok_ || bytes_.size() - pos_ < sizeof(T)) {
            ok_ = false;
            return value;
        }
        std::memcpy(&value, bytes_.data() + pos_, sizeof(T));
        pos_ += sizeof(T);
        return value;
    }
    std::string Text() {
        std::uint16_t const n = Get<std::uint16_t>();
        if (!ok_ || bytes_.size() - pos_ < n) {
            ok_ = false;
            return {};
        }
        std::string s(bytes_.substr(pos_, n));
        pos_ += n;
        return s;
    }

private:
    std::string_view bytes_;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

bool Sane(float v, float limit) { return std::isfinite(v) && std::fabs(v) <= limit; }

bool SameName(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

} // namespace

std::optional<Shell> Parse(std::string_view bytes, std::string* why) {
    auto fail = [&](char const* text) -> std::optional<Shell> {
        if (why != nullptr) {
            *why = text;
        }
        return std::nullopt;
    };
    if (bytes.size() < 20 || bytes.substr(0, 8) != "MEVRSH01") {
        return fail("not an arm-shell file");
    }
    Reader in(bytes.substr(8));
    std::uint32_t const version = in.Get<std::uint32_t>();
    if (version < 1 || version > 4) {
        return fail("an unknown version");
    }
    Shell shell;
    shell.version = version;
    shell.vertices = in.Get<std::uint32_t>();
    shell.bones = in.Get<std::uint16_t>();
    std::uint16_t const carrierCount = in.Get<std::uint16_t>();
    if (!in.Ok() || carrierCount == 0 || carrierCount > 1024) {
        return fail("a bad carrier count");
    }
    for (std::uint16_t c = 0; c < carrierCount; ++c) {
        shell.carriers.push_back(in.Text());
        if (!in.Ok() || shell.carriers.back().empty()) {
            return fail("a truncated carrier name");
        }
    }
    std::uint32_t const pointCount = in.Get<std::uint32_t>();
    // 31 bytes a point at the least (one influence): a count the rest of the file can't hold is a lie.
    if (!in.Ok() || pointCount == 0 || pointCount > 200000 || in.Left() / 31 < pointCount) {
        return fail("a bad point count");
    }
    shell.first.reserve(pointCount + 1);
    shell.influences.reserve(static_cast<std::size_t>(pointCount) * 2);
    for (std::uint32_t i = 0; i < pointCount; ++i) {
        shell.first.push_back(static_cast<std::uint32_t>(shell.influences.size()));
        std::uint8_t const count = in.Get<std::uint8_t>();
        if (!in.Ok() || count == 0 || count > 4) {
            return fail("a point with no or too many influences");
        }
        float total = 0.0f;
        for (std::uint8_t k = 0; k < count; ++k) {
            Influence f;
            f.carrier = in.Get<std::uint16_t>();
            f.weight = in.Get<float>();
            float v[6];
            for (float& x : v) {
                x = in.Get<float>();
            }
            if (!in.Ok() || f.carrier >= carrierCount || !Sane(f.weight, 1.001f) || f.weight < 0.0f) {
                return fail("an influence out of range");
            }
            for (int j = 0; j < 3; ++j) {
                if (!Sane(v[j], 1e5f) || !Sane(v[3 + j], 1.01f)) {
                    return fail("a point out of range");
                }
            }
            f.p = {v[0], v[1], v[2]};
            f.n = {v[3], v[4], v[5]};
            total += f.weight;
            shell.influences.push_back(f);
        }
        if (std::fabs(total - 1.0f) > 0.01f) {
            return fail("a point whose weights don't sum to 1");
        }
        if (version >= 2) {
            float const along = in.Get<float>();
            float const seam = in.Get<float>();
            float const dist = version >= 3 ? in.Get<float>() : 1e3f;
            if (!in.Ok() || !Sane(along, 100.0f) || !Sane(seam, 1.01f) || !Sane(dist, 1e6f)) {
                return fail("a point's attributes out of range");
            }
            shell.along.push_back(along);
            shell.seam.push_back(seam);
            shell.lineDist.push_back(dist);
        }
    }
    shell.first.push_back(static_cast<std::uint32_t>(shell.influences.size()));
    std::uint32_t const triangleCount = in.Get<std::uint32_t>();
    if (!in.Ok() || triangleCount > 1000000 || in.Left() / 12 < triangleCount) {
        return fail("a bad triangle count");
    }
    shell.triangles.resize(static_cast<std::size_t>(triangleCount) * 3);
    for (std::uint32_t& index : shell.triangles) {
        index = in.Get<std::uint32_t>();
        if (index >= pointCount) {
            return fail("a triangle past the points");
        }
    }
    if (!in.Ok()) {
        return fail("truncated triangles");
    }
    if (version >= 2) {
        std::uint32_t const chainCount = in.Get<std::uint32_t>();
        if (!in.Ok() || chainCount > 100000) {
            return fail("a bad chain count");
        }
        for (std::uint32_t c = 0; c < chainCount; ++c) {
            std::uint16_t const length = in.Get<std::uint16_t>();
            if (!in.Ok() || in.Left() / 4 < length) {
                return fail("a truncated chain");
            }
            std::vector<std::uint32_t> chain(length);
            for (std::uint32_t& p : chain) {
                p = in.Get<std::uint32_t>();
                if (p >= pointCount) {
                    return fail("a chain past the points");
                }
            }
            shell.chains.push_back(std::move(chain));
        }
    }
    // Version 3's plate lines and version 4's channels: the same record, a list of samples each.
    auto readLines = [&](std::vector<std::vector<LineSample>>& into) {
        std::uint32_t const lineCount = in.Get<std::uint32_t>();
        if (!in.Ok() || lineCount > 100000) {
            return false;
        }
        for (std::uint32_t l = 0; l < lineCount; ++l) {
            std::uint16_t const length = in.Get<std::uint16_t>();
            if (!in.Ok() || in.Left() / 12 < length) {
                return false;
            }
            std::vector<LineSample> line(length);
            for (LineSample& s : line) {
                s.triangle = in.Get<std::uint32_t>();
                s.b0 = in.Get<float>();
                s.b1 = in.Get<float>();
                if (!in.Ok() || s.triangle >= triangleCount || !Sane(s.b0, 1.01f) || !Sane(s.b1, 1.01f)) {
                    return false;
                }
            }
            into.push_back(std::move(line));
        }
        return true;
    };
    if (version >= 3 && !readLines(shell.lines)) {
        return fail("a bad plate line");
    }
    if (version >= 4 && !readLines(shell.streams)) {
        return fail("a bad channel");
    }
    if (!in.Ok()) {
        return fail("truncated lines");
    }
    return shell;
}

bool PlaceSample(Shell const& shell, Posed const& posed, LineSample const& sample, ik::Vec3& point, ik::Vec3& normal) {
    std::size_t const t = static_cast<std::size_t>(sample.triangle) * 3;
    if (t + 2 >= shell.triangles.size()) {
        return false;
    }
    std::uint32_t const a = shell.triangles[t], b = shell.triangles[t + 1], c = shell.triangles[t + 2];
    if (a >= posed.points.size() || b >= posed.points.size() || c >= posed.points.size()) {
        return false;
    }
    double const w0 = sample.b0, w1 = sample.b1, w2 = 1.0 - w0 - w1;
    point = posed.points[a] * w0 + posed.points[b] * w1 + posed.points[c] * w2;
    ik::Vec3 const n = posed.normals[a] * w0 + posed.normals[b] * w1 + posed.normals[c] * w2;
    double const length = ik::Length(n);
    normal = length > 1e-9 ? n * (1.0 / length) : ik::Vec3{};
    return true;
}

void LineVertices(Shell const& shell, Posed const& posed, bool plateLines, std::vector<LineVertex>& out) {
    auto samples = [&](std::vector<std::vector<LineSample>> const& lines, bool stream) {
        for (auto const& line : lines) {
            bool first = true;
            for (LineSample const& s : line) {
                LineVertex v;
                if (!PlaceSample(shell, posed, s, v.pos, v.normal)) continue;
                v.corner = shell.triangles[static_cast<std::size_t>(s.triangle) * 3];
                v.start = first;
                v.stream = stream;
                first = false;
                out.push_back(v);
            }
        }
    };
    samples(shell.streams, true);
    if (!plateLines) return;
    for (auto const& chain : shell.chains) {
        for (std::size_t k = 0; k < chain.size(); ++k) {
            std::uint32_t const p = chain[k];
            if (p >= posed.points.size()) continue;
            LineVertex v;
            v.pos = posed.points[p];
            v.normal = posed.normals[p];
            v.corner = p;
            v.start = k == 0;
            out.push_back(v);
        }
    }
    samples(shell.lines, false);
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> Edges(Shell const& shell) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
    edges.reserve(shell.triangles.size());
    for (std::size_t t = 0; t + 2 < shell.triangles.size(); t += 3) {
        for (int k = 0; k < 3; ++k) {
            std::uint32_t const a = shell.triangles[t + static_cast<std::size_t>(k)];
            std::uint32_t const b = shell.triangles[t + static_cast<std::size_t>((k + 1) % 3)];
            if (a != b) {
                edges.emplace_back(std::min(a, b), std::max(a, b));
            }
        }
    }
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    return edges;
}

std::vector<int> Bind(Shell const& shell, std::span<std::string const> boneNames) {
    std::vector<int> out(shell.carriers.size(), -1);
    for (std::size_t c = 0; c < shell.carriers.size(); ++c) {
        for (std::size_t b = 0; b < boneNames.size(); ++b) {
            if (SameName(shell.carriers[c], boneNames[b])) {
                out[c] = static_cast<int>(b);
                break;
            }
        }
    }
    return out;
}

void Pose(Shell const& shell, std::span<int const> carrierBone, std::span<ik::Transform const> pose, Posed& out) {
    std::size_t const count = shell.Points();
    out.points.assign(count, ik::Vec3{});
    out.normals.assign(count, ik::Vec3{});
    out.unbound = 0;
    for (std::size_t i = 0; i < count; ++i) {
        ik::Vec3 p{};
        ik::Vec3 n{};
        double total = 0.0;
        for (std::uint32_t k = shell.first[i]; k < shell.first[i + 1]; ++k) {
            Influence const& f = shell.influences[k];
            int const bone = f.carrier < carrierBone.size() ? carrierBone[f.carrier] : -1;
            if (bone < 0 || static_cast<std::size_t>(bone) >= pose.size()) {
                continue;
            }
            ik::Transform const& t = pose[static_cast<std::size_t>(bone)];
            p = p + ik::Apply(t, f.p) * static_cast<double>(f.weight);
            n = n + ik::Rotate(t.rotation, f.n) * static_cast<double>(f.weight);
            total += f.weight;
        }
        if (!(total > 1e-6)) {
            ++out.unbound;
            continue;
        }
        out.points[i] = p * (1.0 / total);
        double const length = ik::Length(n);
        out.normals[i] = length > 1e-9 ? n * (1.0 / length) : ik::Vec3{};
    }
}

} // namespace mevr::vr::arm_shell
