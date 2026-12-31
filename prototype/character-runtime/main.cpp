// character-runtime prototype: sparse CSR blendshapes, SoA rig FK,
// flat mmap-friendly binary asset. No engine headers, no deps (POSIX mmap).
//
//   ./character_runtime test    correctness + blob round-trip
//   ./character_runtime bench   correctness + timings (JSON lines + summary)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define RESTRICT __restrict__

static int g_failures = 0;
#define CHECK(cond, ...)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);        \
            std::fprintf(stderr, __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

// ---------------------------------------------------------------- RNG
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t next() { // splitmix64
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float uniform(float lo, float hi) { // [lo, hi)
        float u = float(next() >> 40) * (1.0f / 16777216.0f);
        return lo + u * (hi - lo);
    }
};

// ---------------------------------------------------------------- timing
struct BenchResult {
    double ms_per_iter;
    long iters;
    double sink;
};

// Calibrate iteration count to ~target_ms per repeat, report median.
template <typename F>
static BenchResult bench(F&& fn, double target_ms = 250.0, int repeats = 5) {
    double sink = 0.0;
    for (int i = 0; i < 3; ++i) sink += fn(i); // warmup
    long iters = 10;
    for (;;) {
        auto t0 = std::chrono::steady_clock::now();
        for (long i = 0; i < iters; ++i) sink += fn(i);
        double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
        if (ms >= 50.0 || iters > (1L << 26)) {
            iters = std::max(1L, long(iters * target_ms / std::max(ms, 0.001)));
            break;
        }
        iters *= 4;
    }
    std::vector<double> per;
    for (int r = 0; r < repeats; ++r) {
        auto t0 = std::chrono::steady_clock::now();
        for (long i = 0; i < iters; ++i) sink += fn(i);
        double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
        per.push_back(ms / double(iters));
    }
    std::sort(per.begin(), per.end());
    return {per[per.size() / 2], iters, sink};
}

// ================================================================ blendshapes
// Face-like sheet: 200x100 grid on an ellipsoid patch. Each of 37 targets
// is a smooth local bump (centre + radius + direction), so each touches a
// small, spatially coherent % of verts, like a real expression target.
struct BlendData {
    int verts = 0;
    int targets = 0;
    std::vector<float> base;    // verts*3
    std::vector<float> dense;   // targets*verts*3
    std::vector<uint32_t> row_ptr; // targets+1, CSR over targets
    std::vector<uint32_t> indices; // nnz
    std::vector<float> deltas;     // nnz*3
    size_t dense_bytes() const { return dense.size() * sizeof(float); }
    size_t csr_bytes() const {
        return row_ptr.size() * sizeof(uint32_t) +
               indices.size() * sizeof(uint32_t) +
               deltas.size() * sizeof(float);
    }
};

static BlendData make_blend_data() {
    const int W = 200, H = 100, T = 37;
    BlendData d;
    d.verts = W * H;
    d.targets = T;
    d.base.resize(size_t(d.verts) * 3);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float u = -1.0f + 2.0f * float(x) / float(W - 1);
            float v = -1.0f + 2.0f * float(y) / float(H - 1);
            float* p = &d.base[(size_t(y) * W + x) * 3];
            p[0] = u;
            p[1] = v;
            p[2] = 0.35f * std::sqrt(std::max(0.0f, 1.0f - u * u - v * v));
        }
    d.dense.assign(size_t(T) * d.verts * 3, 0.0f);
    d.row_ptr.push_back(0);
    Rng rng(0xC0FFEE);
    for (int t = 0; t < T; ++t) {
        float cx = rng.uniform(-0.8f, 0.8f);
        float cy = rng.uniform(-0.8f, 0.8f);
        float r = rng.uniform(0.20f, 0.28f);
        float dir[3] = {rng.uniform(-1, 1), rng.uniform(-1, 1),
                        rng.uniform(0.2f, 1)};
        float len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] +
                              dir[2] * dir[2]);
        for (float& c : dir) c /= len;
        for (int i = 0; i < d.verts; ++i) {
            float dx = d.base[size_t(i) * 3] - cx;
            float dy = d.base[size_t(i) * 3 + 1] - cy;
            float q = (dx * dx + dy * dy) / (r * r);
            if (q >= 1.0f) continue;
            float fall = (1.0f - q) * (1.0f - q);
            float amp = 0.06f * fall;
            float* dense = &d.dense[(size_t(t) * d.verts + i) * 3];
            for (int k = 0; k < 3; ++k) dense[k] = dir[k] * amp;
            d.indices.push_back(uint32_t(i));
            d.deltas.push_back(dense[0]);
            d.deltas.push_back(dense[1]);
            d.deltas.push_back(dense[2]);
        }
        d.row_ptr.push_back(uint32_t(d.indices.size()));
    }
    return d;
}

struct ActiveWeight {
    int target;
    float weight;
};
static const ActiveWeight kActive[] = {{0, 0.9f},  {3, 0.4f},  {7, 0.75f},
                                       {11, 0.25f}, {18, 0.6f}, {23, 0.85f},
                                       {29, 0.35f}, {35, 0.5f}};

// out = base + sum_active w * delta. Same per-vertex addition order in
// both paths, so results should agree to float exactness.
static void apply_dense(const BlendData& d, float* RESTRICT out) {
    std::memcpy(out, d.base.data(), size_t(d.verts) * 3 * sizeof(float));
    for (const ActiveWeight& a : kActive) {
        const float* RESTRICT delta =
            &d.dense[size_t(a.target) * d.verts * 3];
        float w = a.weight;
        for (int i = 0; i < d.verts * 3; ++i) out[i] += w * delta[i];
    }
}

static void apply_csr(const float* base, int verts, const uint32_t* row_ptr,
                      const uint32_t* indices, const float* deltas,
                      float* RESTRICT out) {
    std::memcpy(out, base, size_t(verts) * 3 * sizeof(float));
    for (const ActiveWeight& a : kActive) {
        float w = a.weight;
        for (uint32_t n = row_ptr[a.target]; n < row_ptr[a.target + 1];
             ++n) {
            float* o = out + size_t(indices[n]) * 3;
            const float* delta = deltas + size_t(n) * 3;
            o[0] += w * delta[0];
            o[1] += w * delta[1];
            o[2] += w * delta[2];
        }
    }
}

static double max_abs_diff(const float* a, const float* b, size_t n) {
    double m = 0;
    for (size_t i = 0; i < n; ++i)
        m = std::max(m, double(std::fabs(a[i] - b[i])));
    return m;
}

// ================================================================ rig FK
// Skeleton-ish hierarchy: spine/head, 2 arms with fingers, 2 legs,
// hair/cloth chains. Exactly 65 bones, parents always precede children.
static std::vector<int> make_parents() {
    std::vector<int> parent;
    auto add = [&](int p) {
        parent.push_back(p);
        return int(parent.size()) - 1;
    };
    auto chain = [&](int p, int len) {
        for (int i = 0; i < len; ++i) p = add(p);
        return p;
    };
    int pelvis = add(-1);
    int chest = chain(pelvis, 3);      // spine, chest, upper-chest
    int neck = add(chest);
    int head = chain(neck, 2);         // head, head-top
    for (int side = 0; side < 2; ++side) {
        int hand = chain(chest, 4);    // shoulder, upper, fore, hand
        for (int f = 0; f < 5; ++f) chain(hand, 3); // fingers
    }
    for (int side = 0; side < 2; ++side) chain(pelvis, 4); // thigh..toe
    chain(head, 6);                    // hair
    chain(pelvis, 3);                  // cloth L
    chain(pelvis, 3);                  // cloth R
    return parent;                     // 65
}

static inline void quat_mul(const float* a, const float* b, float* o) {
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}
static inline void quat_rotate(const float* q, const float* v, float* o) {
    float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    o[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    o[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}

struct BoneAoS {
    float lt[3];
    float lq[4]; // xyzw
    float wp[3];
    float wq[4];
    int parent;
    float pad[2];
};

struct RigSoA { // bone-major: index = bone * chars + character
    int chars = 0, bones = 0;
    std::vector<float> lt[3], lq[4], wp[3], wq[4];
};

struct RigData {
    int chars = 500;
    std::vector<int> parents;      // bones
    std::vector<BoneAoS> aos;      // chars*bones, character-major
    RigSoA soa;
    int bones() const { return int(parents.size()); }
};

static RigData make_rig_data() {
    RigData r;
    r.parents = make_parents();
    const int B = r.bones(), N = r.chars;
    r.aos.resize(size_t(N) * B);
    r.soa.chars = N;
    r.soa.bones = B;
    for (auto& a : r.soa.lt) a.resize(size_t(N) * B);
    for (auto& a : r.soa.lq) a.resize(size_t(N) * B);
    for (auto& a : r.soa.wp) a.resize(size_t(N) * B);
    for (auto& a : r.soa.wq) a.resize(size_t(N) * B);

    Rng rng(0xB04E5);
    // Per-bone bind offset + rotation axis, shared across characters.
    std::vector<float> bind_t(size_t(B) * 3), axis(size_t(B) * 3);
    for (int b = 0; b < B; ++b) {
        float len = rng.uniform(0.05f, 0.25f);
        float th = rng.uniform(0.0f, 6.2831853f);
        bind_t[size_t(b) * 3] = len * std::cos(th);
        bind_t[size_t(b) * 3 + 1] = len;
        bind_t[size_t(b) * 3 + 2] = len * std::sin(th);
        float ax[3] = {rng.uniform(-1, 1), rng.uniform(-1, 1),
                       rng.uniform(-1, 1)};
        float al = std::sqrt(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
        for (int k = 0; k < 3; ++k) axis[size_t(b) * 3 + k] = ax[k] / al;
    }
    for (int c = 0; c < N; ++c)
        for (int b = 0; b < B; ++b) {
            float lt[3], lq[4];
            for (int k = 0; k < 3; ++k)
                lt[k] = bind_t[size_t(b) * 3 + k] + rng.uniform(-0.01f, 0.01f);
            float half = 0.5f * rng.uniform(-0.7f, 0.7f);
            float s = std::sin(half);
            for (int k = 0; k < 3; ++k) lq[k] = axis[size_t(b) * 3 + k] * s;
            lq[3] = std::cos(half);

            BoneAoS& bone = r.aos[size_t(c) * B + b];
            std::memcpy(bone.lt, lt, sizeof(lt));
            std::memcpy(bone.lq, lq, sizeof(lq));
            bone.parent = r.parents[b];
            size_t si = size_t(b) * N + c;
            for (int k = 0; k < 3; ++k) r.soa.lt[k][si] = lt[k];
            for (int k = 0; k < 4; ++k) r.soa.lq[k][si] = lq[k];
        }
    return r;
}

static void eval_aos(RigData& r) {
    const int B = r.bones();
    for (int c = 0; c < r.chars; ++c) {
        BoneAoS* bones = &r.aos[size_t(c) * B];
        for (int b = 0; b < B; ++b) {
            BoneAoS& bone = bones[b];
            if (bone.parent < 0) {
                std::memcpy(bone.wp, bone.lt, sizeof(bone.wp));
                std::memcpy(bone.wq, bone.lq, sizeof(bone.wq));
            } else {
                const BoneAoS& p = bones[bone.parent];
                float rotated[3];
                quat_rotate(p.wq, bone.lt, rotated);
                for (int k = 0; k < 3; ++k) bone.wp[k] = p.wp[k] + rotated[k];
                quat_mul(p.wq, bone.lq, bone.wq);
            }
        }
    }
}

// Same math per element as eval_aos; layout is the only difference:
// bone-major SoA walks all characters for one bone, so the inner loop is
// elementwise over contiguous component arrays (auto-vectorisable).
static void eval_soa(RigData& r) {
    const int B = r.bones(), N = r.chars;
    RigSoA& s = r.soa;
    for (int b = 0; b < B; ++b) {
        size_t base = size_t(b) * N;
        float* RESTRICT wpx = s.wp[0].data() + base;
        float* RESTRICT wpy = s.wp[1].data() + base;
        float* RESTRICT wpz = s.wp[2].data() + base;
        float* RESTRICT wqx = s.wq[0].data() + base;
        float* RESTRICT wqy = s.wq[1].data() + base;
        float* RESTRICT wqz = s.wq[2].data() + base;
        float* RESTRICT wqw = s.wq[3].data() + base;
        const float* RESTRICT ltx = s.lt[0].data() + base;
        const float* RESTRICT lty = s.lt[1].data() + base;
        const float* RESTRICT ltz = s.lt[2].data() + base;
        const float* RESTRICT lqx = s.lq[0].data() + base;
        const float* RESTRICT lqy = s.lq[1].data() + base;
        const float* RESTRICT lqz = s.lq[2].data() + base;
        const float* RESTRICT lqw = s.lq[3].data() + base;
        int parent = r.parents[b];
        if (parent < 0) {
            for (int c = 0; c < N; ++c) {
                wpx[c] = ltx[c]; wpy[c] = lty[c]; wpz[c] = ltz[c];
                wqx[c] = lqx[c]; wqy[c] = lqy[c]; wqz[c] = lqz[c];
                wqw[c] = lqw[c];
            }
            continue;
        }
        size_t pbase = size_t(parent) * N;
        const float* RESTRICT ppx = s.wp[0].data() + pbase;
        const float* RESTRICT ppy = s.wp[1].data() + pbase;
        const float* RESTRICT ppz = s.wp[2].data() + pbase;
        const float* RESTRICT pqx = s.wq[0].data() + pbase;
        const float* RESTRICT pqy = s.wq[1].data() + pbase;
        const float* RESTRICT pqz = s.wq[2].data() + pbase;
        const float* RESTRICT pqw = s.wq[3].data() + pbase;
        for (int c = 0; c < N; ++c) {
            float qx = pqx[c], qy = pqy[c], qz = pqz[c], qw = pqw[c];
            float vx = ltx[c], vy = lty[c], vz = ltz[c];
            float tx = 2.0f * (qy * vz - qz * vy);
            float ty = 2.0f * (qz * vx - qx * vz);
            float tz = 2.0f * (qx * vy - qy * vx);
            wpx[c] = ppx[c] + vx + qw * tx + (qy * tz - qz * ty);
            wpy[c] = ppy[c] + vy + qw * ty + (qz * tx - qx * tz);
            wpz[c] = ppz[c] + vz + qw * tz + (qx * ty - qy * tx);
            float bx = lqx[c], by = lqy[c], bz = lqz[c], bw = lqw[c];
            wqx[c] = qw * bx + qx * bw + qy * bz - qz * by;
            wqy[c] = qw * by - qx * bz + qy * bw + qz * bx;
            wqz[c] = qw * bz + qx * by - qy * bx + qz * bw;
            wqw[c] = qw * bw - qx * bx - qy * by - qz * bz;
        }
    }
}

static double checksum_aos(const RigData& r) {
    double sum = 0;
    for (const BoneAoS& b : r.aos) {
        for (float v : b.wp) sum += v;
        for (float v : b.wq) sum += v;
    }
    return sum;
}
static double checksum_soa(const RigData& r) {
    double sum = 0;
    for (const auto& a : r.soa.wp)
        for (float v : a) sum += v;
    for (const auto& a : r.soa.wq)
        for (float v : a) sum += v;
    return sum;
}

// ================================================================ flat asset
// Layout (all little-endian, sections 16-byte aligned, see README):
//   [0,128)            BlobHeader (fixed)
//   base_pos_off       f32[verts*3]
//   row_ptr_off        u32[targets+1]
//   indices_off        u32[nnz]
//   deltas_off         f32[nnz*3]
//   parents_off        i32[bones]
//   bone_local_off     f32[bones*7]  (t xyz, q xyzw; one pose)
struct BlobHeader {
    char magic[4]; // "GPCR"
    uint32_t version;
    uint32_t header_size;
    uint32_t vertex_count;
    uint32_t target_count;
    uint32_t nnz;
    uint32_t bone_count;
    uint32_t flags;
    uint32_t reserved0;
    uint64_t total_size;
    uint64_t payload_checksum; // FNV-1a 64 over section bytes, in order
    uint64_t base_pos_off;
    uint64_t row_ptr_off;
    uint64_t indices_off;
    uint64_t deltas_off;
    uint64_t parents_off;
    uint64_t bone_local_off;
    uint64_t reserved1;
    uint64_t reserved2;
    uint64_t reserved3;
};
static_assert(sizeof(BlobHeader) == 128, "header must stay 128 bytes");

static uint64_t fnv1a(const uint8_t* p, size_t n, uint64_t h = 1469598103934665603ull) {
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}
static size_t align16(size_t n) { return (n + 15) & ~size_t(15); }

// One pose (character 0 locals) goes in the asset; instances do not.
static std::vector<float> bone_locals(const RigData& r) {
    std::vector<float> out(size_t(r.bones()) * 7);
    for (int b = 0; b < r.bones(); ++b) {
        std::memcpy(&out[size_t(b) * 7], r.aos[b].lt, 3 * sizeof(float));
        std::memcpy(&out[size_t(b) * 7 + 3], r.aos[b].lq, 4 * sizeof(float));
    }
    return out;
}

static bool write_blob(const std::string& path, const BlendData& d,
                       const RigData& r, size_t& out_size) {
    std::vector<float> locals = bone_locals(r);
    struct Section {
        const void* data;
        size_t bytes;
        uint64_t* off;
    };
    BlobHeader h{};
    std::memcpy(h.magic, "GPCR", 4);
    h.version = 1;
    h.header_size = sizeof(BlobHeader);
    h.vertex_count = uint32_t(d.verts);
    h.target_count = uint32_t(d.targets);
    h.nnz = uint32_t(d.indices.size());
    h.bone_count = uint32_t(r.bones());
    Section sections[] = {
        {d.base.data(), d.base.size() * 4, &h.base_pos_off},
        {d.row_ptr.data(), d.row_ptr.size() * 4, &h.row_ptr_off},
        {d.indices.data(), d.indices.size() * 4, &h.indices_off},
        {d.deltas.data(), d.deltas.size() * 4, &h.deltas_off},
        {r.parents.data(), r.parents.size() * 4, &h.parents_off},
        {locals.data(), locals.size() * 4, &h.bone_local_off},
    };
    size_t off = sizeof(BlobHeader);
    for (Section& s : sections) {
        off = align16(off);
        *s.off = off;
        off += s.bytes;
    }
    h.total_size = align16(off);
    std::vector<uint8_t> buf(size_t(h.total_size), 0);
    uint64_t checksum = 1469598103934665603ull;
    for (const Section& s : sections) {
        std::memcpy(buf.data() + *s.off, s.data, s.bytes);
        checksum = fnv1a(static_cast<const uint8_t*>(s.data), s.bytes, checksum);
    }
    h.payload_checksum = checksum;
    std::memcpy(buf.data(), &h, sizeof(h));
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    std::fclose(f);
    out_size = buf.size();
    return ok;
}

struct BlobView { // zero-copy view over an mmap of the file
    void* map = nullptr;
    size_t size = 0;
    const BlobHeader* h = nullptr;
    const float* base = nullptr;
    const uint32_t* row_ptr = nullptr;
    const uint32_t* indices = nullptr;
    const float* deltas = nullptr;
    const int32_t* parents = nullptr;
    const float* bone_local = nullptr;
    ~BlobView() {
        if (map) munmap(map, size);
    }
    BlobView() = default;
    BlobView(const BlobView&) = delete;
    BlobView& operator=(const BlobView&) = delete;
};

static bool open_blob(const std::string& path, BlobView& v) {
    int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < off_t(sizeof(BlobHeader))) {
        close(fd);
        return false;
    }
    v.size = size_t(st.st_size);
    v.map = mmap(nullptr, v.size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (v.map == MAP_FAILED) {
        v.map = nullptr;
        return false;
    }
    const uint8_t* bytes = static_cast<const uint8_t*>(v.map);
    v.h = reinterpret_cast<const BlobHeader*>(bytes);
    const BlobHeader& h = *v.h;
    auto section_ok = [&](uint64_t off, uint64_t bytes_needed) {
        return off % 16 == 0 && off >= sizeof(BlobHeader) &&
               off + bytes_needed <= h.total_size;
    };
    bool ok = std::memcmp(h.magic, "GPCR", 4) == 0 && h.version == 1 &&
              h.header_size == sizeof(BlobHeader) &&
              h.total_size == v.size &&
              section_ok(h.base_pos_off, uint64_t(h.vertex_count) * 12) &&
              section_ok(h.row_ptr_off, uint64_t(h.target_count + 1) * 4) &&
              section_ok(h.indices_off, uint64_t(h.nnz) * 4) &&
              section_ok(h.deltas_off, uint64_t(h.nnz) * 12) &&
              section_ok(h.parents_off, uint64_t(h.bone_count) * 4) &&
              section_ok(h.bone_local_off, uint64_t(h.bone_count) * 28);
    if (!ok) return false;
    v.base = reinterpret_cast<const float*>(bytes + h.base_pos_off);
    v.row_ptr = reinterpret_cast<const uint32_t*>(bytes + h.row_ptr_off);
    v.indices = reinterpret_cast<const uint32_t*>(bytes + h.indices_off);
    v.deltas = reinterpret_cast<const float*>(bytes + h.deltas_off);
    v.parents = reinterpret_cast<const int32_t*>(bytes + h.parents_off);
    v.bone_local = reinterpret_cast<const float*>(bytes + h.bone_local_off);
    // Structural sanity + payload checksum.
    if (v.row_ptr[h.target_count] != h.nnz) return false;
    for (uint32_t i = 0; i < h.nnz; ++i)
        if (v.indices[i] >= h.vertex_count) return false;
    for (uint32_t b = 0; b < h.bone_count; ++b)
        if (v.parents[b] < -1 || v.parents[b] >= int32_t(b)) return false;
    uint64_t checksum = 1469598103934665603ull;
    checksum = fnv1a(bytes + h.base_pos_off, size_t(h.vertex_count) * 12, checksum);
    checksum = fnv1a(bytes + h.row_ptr_off, size_t(h.target_count + 1) * 4, checksum);
    checksum = fnv1a(bytes + h.indices_off, size_t(h.nnz) * 4, checksum);
    checksum = fnv1a(bytes + h.deltas_off, size_t(h.nnz) * 12, checksum);
    checksum = fnv1a(bytes + h.parents_off, size_t(h.bone_count) * 4, checksum);
    checksum = fnv1a(bytes + h.bone_local_off, size_t(h.bone_count) * 28, checksum);
    return checksum == h.payload_checksum;
}

// FK for the single pose stored in the blob; compare vs AoS character 0.
static void eval_blob_pose(const BlobView& v, float* wp, float* wq) {
    for (uint32_t b = 0; b < v.h->bone_count; ++b) {
        const float* lt = v.bone_local + size_t(b) * 7;
        const float* lq = lt + 3;
        int32_t p = v.parents[b];
        if (p < 0) {
            std::memcpy(wp + size_t(b) * 3, lt, 3 * sizeof(float));
            std::memcpy(wq + size_t(b) * 4, lq, 4 * sizeof(float));
        } else {
            float rotated[3];
            quat_rotate(wq + size_t(p) * 4, lt, rotated);
            for (int k = 0; k < 3; ++k)
                wp[size_t(b) * 3 + k] = wp[size_t(p) * 3 + k] + rotated[k];
            quat_mul(wq + size_t(p) * 4, lq, wq + size_t(b) * 4);
        }
    }
}

// ================================================================ main
int main(int argc, char** argv) {
    std::string mode = argc > 1 ? argv[1] : "all";
    std::string blob_path = argc > 2 ? argv[2] : "character_runtime.blob";
    if (mode != "test" && mode != "bench" && mode != "all") {
        std::fprintf(stderr, "usage: %s [test|bench] [blob-path]\n", argv[0]);
        return 2;
    }
    bool do_bench = mode != "test";

    BlendData blend = make_blend_data();
    RigData rig = make_rig_data();
    CHECK(rig.bones() == 65, "bones=%d, want 65", rig.bones());

    double avg_pct = 100.0 * double(blend.indices.size()) /
                     (double(blend.targets) * blend.verts);
    std::printf("blendshapes: %d verts, %d targets, nnz=%zu (avg %.2f%% "
                "verts/target)\n",
                blend.verts, blend.targets, blend.indices.size(), avg_pct);
    std::printf("  dense %zu B, csr %zu B, ratio %.2fx\n",
                blend.dense_bytes(), blend.csr_bytes(),
                double(blend.dense_bytes()) / double(blend.csr_bytes()));
    std::printf("{\"bench\":\"blendshape_storage\",\"verts\":%d,\"targets\":%d,"
                "\"nnz\":%zu,\"avg_pct\":%.3f,\"dense_bytes\":%zu,"
                "\"csr_bytes\":%zu,\"ratio\":%.3f}\n",
                blend.verts, blend.targets, blend.indices.size(), avg_pct,
                blend.dense_bytes(), blend.csr_bytes(),
                double(blend.dense_bytes()) / double(blend.csr_bytes()));

    // --- correctness: blendshape CSR vs dense
    std::vector<float> out_dense(size_t(blend.verts) * 3);
    std::vector<float> out_csr(size_t(blend.verts) * 3);
    apply_dense(blend, out_dense.data());
    apply_csr(blend.base.data(), blend.verts, blend.row_ptr.data(),
              blend.indices.data(), blend.deltas.data(), out_csr.data());
    double blend_err =
        max_abs_diff(out_dense.data(), out_csr.data(), out_dense.size());
    std::printf("blendshape csr-vs-dense max err: %.3g\n", blend_err);
    CHECK(blend_err < 1e-6, "blendshape max err %g", blend_err);

    // --- correctness: rig SoA vs AoS
    eval_aos(rig);
    eval_soa(rig);
    double sum_aos = checksum_aos(rig);
    double sum_soa = checksum_soa(rig);
    double rig_err = 0;
    for (int c = 0; c < rig.chars; ++c)
        for (int b = 0; b < rig.bones(); ++b) {
            const BoneAoS& bone = rig.aos[size_t(c) * rig.bones() + b];
            size_t si = size_t(b) * rig.chars + c;
            for (int k = 0; k < 3; ++k)
                rig_err = std::max(
                    rig_err, double(std::fabs(bone.wp[k] - rig.soa.wp[k][si])));
            for (int k = 0; k < 4; ++k)
                rig_err = std::max(
                    rig_err, double(std::fabs(bone.wq[k] - rig.soa.wq[k][si])));
        }
    std::printf("rig: %d chars x %d bones, checksum aos=%.6f soa=%.6f "
                "diff=%.3g, max elem err %.3g\n",
                rig.chars, rig.bones(), sum_aos, sum_soa,
                std::fabs(sum_aos - sum_soa), rig_err);
    CHECK(std::fabs(sum_aos - sum_soa) < 1e-3, "rig checksum diff %g",
          std::fabs(sum_aos - sum_soa));
    CHECK(rig_err < 1e-5, "rig max elem err %g", rig_err);

    // --- correctness: flat asset round-trip through mmap
    size_t blob_size = 0;
    CHECK(write_blob(blob_path, blend, rig, blob_size), "write_blob failed");
    BlobView view;
    bool opened = open_blob(blob_path, view);
    CHECK(opened, "open_blob/validate failed");
    if (opened) {
        const BlobHeader& h = *view.h;
        CHECK(int(h.vertex_count) == blend.verts &&
                  int(h.target_count) == blend.targets &&
                  h.nnz == blend.indices.size() &&
                  int(h.bone_count) == rig.bones(),
              "blob counts mismatch");
        CHECK(std::memcmp(view.base, blend.base.data(),
                          blend.base.size() * 4) == 0 &&
                  std::memcmp(view.row_ptr, blend.row_ptr.data(),
                              blend.row_ptr.size() * 4) == 0 &&
                  std::memcmp(view.indices, blend.indices.data(),
                              blend.indices.size() * 4) == 0 &&
                  std::memcmp(view.deltas, blend.deltas.data(),
                              blend.deltas.size() * 4) == 0 &&
                  std::memcmp(view.parents, rig.parents.data(),
                              rig.parents.size() * 4) == 0,
              "blob section bytes mismatch");
        std::vector<float> locals = bone_locals(rig);
        CHECK(std::memcmp(view.bone_local, locals.data(),
                          locals.size() * 4) == 0,
              "blob bone_local mismatch");
        // Apply straight from the mapping, no parse copy.
        std::vector<float> out_blob(size_t(blend.verts) * 3);
        apply_csr(view.base, int(h.vertex_count), view.row_ptr, view.indices,
                  view.deltas, out_blob.data());
        double blob_err =
            max_abs_diff(out_dense.data(), out_blob.data(), out_blob.size());
        CHECK(blob_err < 1e-6, "blob apply max err %g", blob_err);
        std::vector<float> wp(size_t(rig.bones()) * 3),
            wq(size_t(rig.bones()) * 4);
        eval_blob_pose(view, wp.data(), wq.data());
        double pose_err = 0;
        for (int b = 0; b < rig.bones(); ++b) {
            pose_err = std::max(pose_err, max_abs_diff(&wp[size_t(b) * 3],
                                                       rig.aos[b].wp, 3));
            pose_err = std::max(pose_err, max_abs_diff(&wq[size_t(b) * 4],
                                                       rig.aos[b].wq, 4));
        }
        CHECK(pose_err < 1e-6, "blob pose max err %g", pose_err);
        std::printf("blob: %zu B, mmap round-trip ok (apply err %.3g, "
                    "pose err %.3g)\n",
                    blob_size, blob_err, pose_err);
        std::printf("{\"bench\":\"blob\",\"bytes\":%zu,\"version\":%u}\n",
                    blob_size, h.version);
    }

    if (do_bench && g_failures == 0) {
        const int V = blend.verts;
        BenchResult dense = bench([&](long i) {
            apply_dense(blend, out_dense.data());
            return double(out_dense[size_t(i % V) * 3]);
        });
        BenchResult csr = bench([&](long i) {
            apply_csr(blend.base.data(), V, blend.row_ptr.data(),
                      blend.indices.data(), blend.deltas.data(),
                      out_csr.data());
            return double(out_csr[size_t(i % V) * 3]);
        });
        std::printf("apply 8 weights: dense %.4f ms/apply (%ld iters), "
                    "csr %.4f ms/apply (%ld iters), %.2fx\n",
                    dense.ms_per_iter, dense.iters, csr.ms_per_iter,
                    csr.iters, dense.ms_per_iter / csr.ms_per_iter);
        std::printf("{\"bench\":\"blendshape_dense\",\"active\":8,"
                    "\"iters\":%ld,\"ms_per_apply\":%.5f,\"sink\":%.4f}\n",
                    dense.iters, dense.ms_per_iter, dense.sink);
        std::printf("{\"bench\":\"blendshape_csr\",\"active\":8,"
                    "\"iters\":%ld,\"ms_per_apply\":%.5f,\"sink\":%.4f}\n",
                    csr.iters, csr.ms_per_iter, csr.sink);

        BenchResult aos = bench([&](long i) {
            eval_aos(rig);
            return double(rig.aos[size_t(i % rig.chars) * rig.bones()].wp[0]);
        });
        BenchResult soa = bench([&](long i) {
            eval_soa(rig);
            return double(rig.soa.wp[0][size_t(i % rig.chars)]);
        });
        // Re-verify after benching (buffers were overwritten many times).
        eval_aos(rig);
        eval_soa(rig);
        double diff = std::fabs(checksum_aos(rig) - checksum_soa(rig));
        CHECK(diff < 1e-3, "post-bench rig checksum diff %g", diff);
        std::printf("rig FK %dx%d: aos %.4f ms/frame (%ld iters), "
                    "soa %.4f ms/frame (%ld iters), %.2fx\n",
                    rig.chars, rig.bones(), aos.ms_per_iter, aos.iters,
                    soa.ms_per_iter, soa.iters,
                    aos.ms_per_iter / soa.ms_per_iter);
        std::printf("{\"bench\":\"rig_aos\",\"chars\":%d,\"bones\":%d,"
                    "\"iters\":%ld,\"ms_per_frame\":%.5f,\"sink\":%.4f}\n",
                    rig.chars, rig.bones(), aos.iters, aos.ms_per_iter,
                    aos.sink);
        std::printf("{\"bench\":\"rig_soa\",\"chars\":%d,\"bones\":%d,"
                    "\"iters\":%ld,\"ms_per_frame\":%.5f,\"sink\":%.4f}\n",
                    rig.chars, rig.bones(), soa.iters, soa.ms_per_iter,
                    soa.sink);
    }

    if (g_failures) {
        std::printf("FAIL (%d checks)\n", g_failures);
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}
