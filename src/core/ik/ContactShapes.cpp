// SPDX-License-Identifier: MIT
#include "core/ik/ContactShapes.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace mevr::ik::contact_shapes {
namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

// Bounds-checked little-endian reads; any short read poisons the reader.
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

} // namespace

std::optional<File> File::Parse(std::string_view bytes, std::string* why) {
    auto fail = [&](char const* text) -> std::optional<File> {
        if (why != nullptr) {
            *why = text;
        }
        return std::nullopt;
    };
    if (bytes.size() < 24 || bytes.substr(0, 8) != "MEVRCS01") {
        return fail("not a contact-shapes file");
    }
    Reader in(bytes.substr(8));
    if (in.Get<std::uint32_t>() != 1) {
        return fail("an unknown version");
    }
    File file;
    file.stamp_ = in.Get<std::uint64_t>();
    std::uint32_t const meshCount = in.Get<std::uint32_t>();
    if (!in.Ok() || meshCount > 100000) {
        return fail("a bad mesh count");
    }
    file.meshes_.reserve(meshCount);
    for (std::uint32_t m = 0; m < meshCount; ++m) {
        MeshShapes mesh;
        mesh.name = in.Text();
        mesh.vertices = in.Get<std::uint32_t>();
        mesh.bones = in.Get<std::uint16_t>();
        std::uint16_t const carrierCount = in.Get<std::uint16_t>();
        if (!in.Ok() || mesh.name.empty() || carrierCount > 4096) {
            return fail("a truncated or implausible mesh record");
        }
        for (std::uint16_t c = 0; c < carrierCount; ++c) {
            mesh.carriers.push_back(in.Text());
        }
        std::uint32_t const shapeCount = in.Get<std::uint32_t>();
        // 30 bytes a shape: a count the rest of the file can't hold is a lie.
        if (!in.Ok() || shapeCount > 200000 || in.Left() / 30 < shapeCount) {
            return fail("a truncated shape list");
        }
        mesh.shapes.reserve(shapeCount);
        for (std::uint32_t i = 0; i < shapeCount; ++i) {
            Shape s;
            s.carrier = in.Get<std::uint16_t>();
            float v[7];
            for (float& f : v) {
                f = in.Get<float>();
            }
            if (!in.Ok() || s.carrier >= carrierCount || !Sane(v[0], 1e5f) || !Sane(v[1], 1e5f) || !Sane(v[2], 1e5f) || !Sane(v[3], 1e5f) ||
                !Sane(v[4], 1e5f) || !Sane(v[5], 1e5f) || !Sane(v[6], 1e4f) || !(v[6] > 0.0f)) {
                return fail("a shape out of range");
            }
            s.a = {v[0], v[1], v[2]};
            s.b = {v[3], v[4], v[5]};
            s.radius = v[6];
            mesh.shapes.push_back(s);
        }
        std::stable_sort(mesh.shapes.begin(), mesh.shapes.end(), [](Shape const& x, Shape const& y) { return x.carrier < y.carrier; });
        mesh.first.assign(static_cast<std::size_t>(carrierCount) + 1, static_cast<std::uint32_t>(mesh.shapes.size()));
        mesh.extent.assign(carrierCount, 0.0);
        for (std::size_t i = mesh.shapes.size(); i-- > 0;) {
            mesh.first[mesh.shapes[i].carrier] = static_cast<std::uint32_t>(i);
        }
        for (std::size_t c = carrierCount; c-- > 0;) {  // a carrier without shapes starts where the next one does
            mesh.first[c] = std::min(mesh.first[c], mesh.first[c + 1]);
        }
        for (Shape const& s : mesh.shapes) {
            mesh.extent[s.carrier] = std::max(mesh.extent[s.carrier], std::max(Length(s.a), Length(s.b)) + s.radius);
        }
        file.meshes_.push_back(std::move(mesh));
    }
    if (in.Left() != 0) {
        return fail("bytes after the last mesh");
    }
    std::sort(file.meshes_.begin(), file.meshes_.end(), [](MeshShapes const& x, MeshShapes const& y) {
        int const c = Lower(x.name).compare(Lower(y.name));
        return c != 0 ? c < 0 : x.vertices < y.vertices;
    });
    return file;
}

std::size_t File::ShapeCount() const {
    std::size_t n = 0;
    for (MeshShapes const& m : meshes_) {
        n += m.shapes.size();
    }
    return n;
}

MeshShapes const* File::Find(std::string_view name, int bones, std::uint32_t vertices) const {
    std::string const key = Lower(name);
    auto const first = std::lower_bound(meshes_.begin(), meshes_.end(), key,
        [](MeshShapes const& m, std::string const& k) { return Lower(m.name).compare(k) < 0; });
    MeshShapes const* any = nullptr;
    for (auto it = first; it != meshes_.end() && Lower(it->name) == key; ++it) {
        if (it->bones != bones) {
            continue;
        }
        if (vertices == 0 || it->vertices == vertices) {
            return &*it;
        }
        if (any == nullptr) {
            any = &*it;
        }
    }
    return any;
}

std::vector<int> Bind(MeshShapes const& mesh, std::span<std::string const> boneNames) {
    std::vector<int> out(mesh.carriers.size(), -1);
    for (std::size_t c = 0; c < mesh.carriers.size(); ++c) {
        std::string const want = Lower(mesh.carriers[c]);
        for (std::size_t b = 0; b < boneNames.size(); ++b) {
            if (Lower(boneNames[b]) == want) {
                out[c] = static_cast<int>(b);
                break;
            }
        }
    }
    return out;
}

std::size_t Place(MeshShapes const& mesh, std::span<int const> carrierBone, std::span<Transform const> pose, Affine const& toRequest,
                  double scale, Vec3 centre, double reach, std::vector<hand_contact::Capsule>& out) {
    std::size_t placed = 0;
    std::size_t const carriers = std::min(carrierBone.size(), mesh.carriers.size());
    for (std::size_t c = 0; c < carriers; ++c) {
        int const bone = carrierBone[c];
        if (bone < 0 || static_cast<std::size_t>(bone) >= pose.size() || mesh.first[c] == mesh.first[c + 1]) {
            continue;
        }
        Transform const& t = pose[static_cast<std::size_t>(bone)];
        Vec3 const origin = TransformPoint(toRequest, t.translation);
        double const boneScale = std::isfinite(t.scale) && t.scale > 0.0 ? t.scale : 1.0;
        if (Length(origin - centre) > reach + mesh.extent[c] * boneScale * scale) {
            continue;  // the bone and all it carries are out of reach
        }
        for (std::uint32_t i = mesh.first[c]; i < mesh.first[c + 1]; ++i) {
            Shape const& s = mesh.shapes[i];
            hand_contact::Capsule capsule;
            capsule.a = TransformPoint(toRequest, Apply(t, s.a));
            capsule.b = TransformPoint(toRequest, Apply(t, s.b));
            capsule.radius = s.radius * boneScale * scale;
            capsule.part = hand_contact::Part::Body;
            if (Length(hand_contact::ClosestOnSegment(centre, capsule.a, capsule.b) - centre) - capsule.radius > reach) {
                continue;
            }
            out.push_back(capsule);
            ++placed;
        }
    }
    return placed;
}

} // namespace mevr::ik::contact_shapes
