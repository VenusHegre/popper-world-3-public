#include "render/ProceduralMeshGen.h"
namespace render {
namespace {
constexpr float kPi = 3.14159265358979323846f;
struct Rot3D {
    float cx, sx, cy, sy;
    explicit Rot3D(float pitch_deg, float yaw_deg) noexcept {
        const float rp = pitch_deg * kPi / 180.0f, ry = yaw_deg * kPi / 180.0f;
        cx = std::cos(rp); sx = std::sin(rp); cy = std::cos(ry); sy = std::sin(ry);
    }
    std::array<float, 3> ApplyDir(float x, float y, float z) const noexcept {
        const float y1 = y * cx - z * sx, z1 = y * sx + z * cx;
        return { x * cy - z1 * sy, y1, x * sy + z1 * cy };
    }
    std::array<float, 3> ApplyPos(const std::array<float, 3>& c, float x, float y, float z) const noexcept {
        const auto d = ApplyDir(x, y, z);
        return { c[0] + d[0], c[1] + d[1], c[2] + d[2] };
    }
};
void AppendPrismFrustum(std::vector<Vertex3D>& out, const std::array<float, 3>& c, const std::array<float, 3>& sz, int sides, float top_ratio, const Rot3D& rot, const std::array<float, 4>& col, const std::array<float, 2>& meta) {
    const int n = std::clamp(sides, 3, 48);
    const float rx = sz[0] * 0.5f, hy = sz[1] * 0.5f, rz = sz[2] * 0.5f, tr = std::clamp(top_ratio, 0.0f, 1.0f);
    const float off = (n == 4) ? kPi * 0.25f : 0.0f, sq = (n == 4) ? 1.41421356f : 1.0f;
    for (int k = 0; k < n; ++k) {
        const float a0 = off + 2.0f * kPi * float(k) / float(n), a1 = off + 2.0f * kPi * float(k + 1) / float(n);
        const float c0 = std::cos(a0) * sq, s0 = std::sin(a0) * sq, c1 = std::cos(a1) * sq, s1 = std::sin(a1) * sq;
        const auto b0 = rot.ApplyPos(c, c0 * rx, -hy, s0 * rz), b1 = rot.ApplyPos(c, c1 * rx, -hy, s1 * rz);
        const auto t0 = rot.ApplyPos(c, c0 * rx * tr, hy, s0 * rz * tr), t1 = rot.ApplyPos(c, c1 * rx * tr, hy, s1 * rz * tr);
        const float am = (a0 + a1) * 0.5f; const auto sn = rot.ApplyDir(std::cos(am), (1.0f - tr) * 0.45f, std::sin(am));
        out.insert(out.end(), { {b0, sn, col, meta}, {b1, sn, col, meta}, {t1, sn, col, meta}, {b0, sn, col, meta}, {t1, sn, col, meta}, {t0, sn, col, meta} });
        const auto bn = rot.ApplyDir(0.0f, -1.0f, 0.0f); out.insert(out.end(), { {rot.ApplyPos(c, 0, -hy, 0), bn, col, meta}, {b1, bn, col, meta}, {b0, bn, col, meta} });
        if (tr > 0.01f) { const auto tn = rot.ApplyDir(0.0f, 1.0f, 0.0f); out.insert(out.end(), { {rot.ApplyPos(c, 0, hy, 0), tn, col, meta}, {t0, tn, col, meta}, {t1, tn, col, meta} }); }
    }
}
void AppendSphere(std::vector<Vertex3D>& out, const std::array<float, 3>& c, const std::array<float, 3>& sz, int segs, const Rot3D& rot, const std::array<float, 4>& col, const std::array<float, 2>& meta) {
    const int n = std::clamp(segs, 8, 48), rings = std::max(4, n / 2);
    const float rx = sz[0] * 0.5f, ry = sz[1] * 0.5f, rz = sz[2] * 0.5f;
    for (int r = 0; r < rings; ++r) {
        const float t0 = kPi * float(r) / float(rings), t1 = kPi * float(r + 1) / float(rings);
        const float y0 = std::cos(t0), st0 = std::sin(t0), y1 = std::cos(t1), st1 = std::sin(t1);
        for (int g = 0; g < n; ++g) {
            const float p0 = 2.0f * kPi * float(g) / float(n), p1 = 2.0f * kPi * float(g + 1) / float(n);
            auto vtx = [&](float st, float y, float p) -> Vertex3D { const float nx = st * std::cos(p), nz = st * std::sin(p); return { rot.ApplyPos(c, nx * rx, y * ry, nz * rz), rot.ApplyDir(nx, y, nz), col, meta }; };
            const Vertex3D a = vtx(st0, y0, p0), b = vtx(st0, y0, p1), d = vtx(st1, y1, p0), e = vtx(st1, y1, p1);
            out.insert(out.end(), { a, b, e, a, e, d });
        }
    }
}
void AppendTorusRing(std::vector<Vertex3D>& out, const std::array<float, 3>& c, const std::array<float, 3>& sz, int segs, float inner_ratio, const Rot3D& rot, const std::array<float, 4>& col, const std::array<float, 2>& meta) {
    const int n = std::clamp(segs, 12, 48); const float ro = sz[0] * 0.5f, ri = ro * std::clamp(inner_ratio, 0.05f, 0.98f), hy = std::max(0.005f, sz[1] * 0.5f);
    const auto up = rot.ApplyDir(0.0f, 1.0f, 0.0f);
    for (int g = 0; g < n; ++g) {
        const float a0 = 2.0f * kPi * float(g) / float(n), a1 = 2.0f * kPi * float(g + 1) / float(n);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vertex3D o0{ rot.ApplyPos(c, c0*ro, hy, s0*ro), up, col, meta }, o1{ rot.ApplyPos(c, c1*ro, hy, s1*ro), up, col, meta };
        const Vertex3D i0{ rot.ApplyPos(c, c0*ri, hy, s0*ri), up, col, meta }, i1{ rot.ApplyPos(c, c1*ri, hy, s1*ri), up, col, meta };
        out.insert(out.end(), { o0, o1, i1, o0, i1, i0, o0, i1, o1, o0, i0, i1 });
    }
}
void AppendDoublePage(std::vector<Vertex3D>& out, const std::array<float, 3>& c, const std::array<float, 3>& sz, const Rot3D& rot, const std::array<float, 4>& col, const std::array<float, 2>& meta) {
    const float hw = sz[0] * 0.5f, hd = sz[2] * 0.5f, arch = std::max(0.01f, sz[1] * 0.5f);
    const auto up = rot.ApplyDir(0.0f, 1.0f, 0.0f);
    const Vertex3D l0{ rot.ApplyPos(c, -hw, 0, -hd), up, col, meta }, l1{ rot.ApplyPos(c, -hw, 0, hd), up, col, meta }, m0{ rot.ApplyPos(c, 0, arch, -hd), up, col, meta }, m1{ rot.ApplyPos(c, 0, arch, hd), up, col, meta }, r0{ rot.ApplyPos(c, hw, 0, -hd), up, col, meta }, r1{ rot.ApplyPos(c, hw, 0, hd), up, col, meta };
    out.insert(out.end(), { l0, l1, m1, l0, m1, m0, m0, m1, r1, m0, r1, r0 });
}
} // namespace
void AppendProceduralPresetMesh(std::vector<Vertex3D>& out, const VisualPresetDef& vp, const std::array<float, 3>& c, const std::array<float, 3>& scale, float yaw_deg, const std::array<float, 4>& col, float pitch_deg) {
    const std::array<float, 3> sz{ scale[0] * (vp.radius * 2.0f), scale[1] * (vp.height * 2.0f), scale[2] * (vp.radius * 2.0f) };
    const auto meta = PackPbrMeta(vp); const Rot3D rot(pitch_deg, yaw_deg);
    if (vp.shape_type == 1) AppendSphere(out, c, sz, vp.sides, rot, col, meta);
    else if (vp.shape_type == 2) AppendTorusRing(out, c, sz, vp.sides, vp.ratio, rot, col, meta);
    else if (vp.shape_type == 3) AppendPrismFrustum(out, c, sz, vp.sides, std::min(vp.ratio, 0.5f), rot, col, meta);
    else if (vp.shape_type == 4) AppendDoublePage(out, c, sz, rot, col, meta);
    else AppendPrismFrustum(out, c, sz, vp.sides, vp.ratio, rot, col, meta);
}
} // namespace render