#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace et5m::dsp {

template <std::size_t N>
using Vec = std::array<double, N>;

template <std::size_t R, std::size_t C>
struct Mat {
    std::array<double, R * C> data{};

    constexpr double& operator()(std::size_t r, std::size_t c) noexcept { return data[r * C + c]; }
    constexpr double operator()(std::size_t r, std::size_t c) const noexcept { return data[r * C + c]; }

    void fill(double val) noexcept { data.fill(val); }

    static constexpr Mat<R, C> identity() noexcept {
        Mat<R, C> m{};
        for (std::size_t i = 0; i < (R < C ? R : C); ++i) {
            m(i, i) = 1.0;
        }
        return m;
    }
};

template <std::size_t N>
inline Vec<N> solveLinear(Mat<N, N> a, Vec<N> b) noexcept {
    for (std::size_t col = 0; col < N; ++col) {
        std::size_t piv = col;
        double maxAbs = std::abs(a(col, col));
        for (std::size_t r = col + 1; r < N; ++r) {
            const double v = std::abs(a(r, col));
            if (v > maxAbs) {
                maxAbs = v;
                piv = r;
            }
        }
        if (piv != col) {
            for (std::size_t c = col; c < N; ++c) {
                std::swap(a(col, c), a(piv, c));
            }
            std::swap(b[col], b[piv]);
        }
        const double diag = a(col, col);
        if (std::abs(diag) < 1.0e-30) {
            continue;
        }
        const double invDiag = 1.0 / diag;
        for (std::size_t r = col + 1; r < N; ++r) {
            const double factor = a(r, col) * invDiag;
            if (std::abs(factor) < 1.0e-30) {
                continue;
            }
            for (std::size_t c = col + 1; c < N; ++c) {
                a(r, c) -= factor * a(col, c);
            }
            a(r, col) = 0.0;
            b[r] -= factor * b[col];
        }
    }

    Vec<N> x{};
    for (std::size_t idx = N; idx-- > 0;) {
        double sum = b[idx];
        for (std::size_t c = idx + 1; c < N; ++c) {
            sum -= a(idx, c) * x[c];
        }
        const double diag = a(idx, idx);
        x[idx] = (std::abs(diag) > 1.0e-30) ? (sum / diag) : 0.0;
    }
    return x;
}

template <std::size_t N>
inline Mat<N, N> invertMatrix(Mat<N, N> a) noexcept {
    Mat<N, N> inv = Mat<N, N>::identity();
    for (std::size_t col = 0; col < N; ++col) {
        std::size_t piv = col;
        double maxAbs = std::abs(a(col, col));
        for (std::size_t r = col + 1; r < N; ++r) {
            const double v = std::abs(a(r, col));
            if (v > maxAbs) {
                maxAbs = v;
                piv = r;
            }
        }
        if (piv != col) {
            for (std::size_t c = 0; c < N; ++c) {
                std::swap(a(col, c), a(piv, c));
                std::swap(inv(col, c), inv(piv, c));
            }
        }
        const double diag = a(col, col);
        if (std::abs(diag) < 1.0e-30) {
            continue;
        }
        const double invDiag = 1.0 / diag;
        for (std::size_t c = 0; c < N; ++c) {
            a(col, c) *= invDiag;
            inv(col, c) *= invDiag;
        }
        for (std::size_t r = 0; r < N; ++r) {
            if (r == col) {
                continue;
            }
            const double factor = a(r, col);
            if (std::abs(factor) < 1.0e-30) {
                continue;
            }
            for (std::size_t c = 0; c < N; ++c) {
                a(r, c) -= factor * a(col, c);
                inv(r, c) -= factor * inv(col, c);
            }
        }
    }
    return inv;
}

/**
 * Exact O(N^2) Sherman-Morrison rank-1 inverse update:
 *   (A + alpha * u * v^T)^{-1} = A^{-1} - (alpha / (1 + alpha * v^T * A^{-1} * u)) * (A^{-1} u)(v^T A^{-1})
 */
template <std::size_t N>
inline void shermanMorrisonUpdate(Mat<N, N>& aInv, const Vec<N>& u, const Vec<N>& v, double alpha) noexcept {
    if (std::abs(alpha) < 1.0e-30) {
        return;
    }
    Vec<N> z{};
    Vec<N> w{};
    for (std::size_t r = 0; r < N; ++r) {
        double zr = 0.0;
        double wr = 0.0;
        for (std::size_t c = 0; c < N; ++c) {
            zr += aInv(r, c) * u[c];
            wr += v[c] * aInv(c, r);
        }
        z[r] = zr;
        w[r] = wr;
    }
    double denom = 1.0;
    double vDotZ = 0.0;
    for (std::size_t i = 0; i < N; ++i) {
        vDotZ += v[i] * z[i];
    }
    denom += alpha * vDotZ;
    if (std::abs(denom) < 1.0e-30) {
        return;
    }
    const double scale = alpha / denom;
    for (std::size_t r = 0; r < N; ++r) {
        const double sz = scale * z[r];
        for (std::size_t c = 0; c < N; ++c) {
            aInv(r, c) -= sz * w[c];
        }
    }
}

/**
 * Exact Trapezoidal (Tustin) Companion-Model MNA engine compressed to reactive + output ports.
 *
 * For a linear circuit with N_NODES nodes, N_CAPS capacitors, N_INDS single inductors,
 * N_COUPLED_L 2-winding coupled inductor pairs, N_IN current-injection inputs, and N_OUT voltage outputs,
 * build() stamps G + C_trapezoidal into an (N_NODES x N_NODES) matrix, inverts it once,
 * and compresses the port matrix H_port so processSample() requires zero N_NODES solves.
 */
template <std::size_t N_NODES, std::size_t N_CAPS, std::size_t N_INDS, std::size_t N_COUPLED_L, std::size_t N_IN, std::size_t N_OUT>
class CompanionMna {
public:
    static constexpr std::size_t kNumReact = N_CAPS + N_INDS + 2 * N_COUPLED_L;
    static constexpr std::size_t kCols = kNumReact + N_IN;
    static constexpr std::size_t kRows = kNumReact + N_OUT;

    struct CapElem {
        int a{-1};
        int b{-1};
        double gEq{0.0}; // 2*C/dt
    };

    struct IndElem {
        int a{-1};
        int b{-1};
        double gEq{0.0}; // dt/(2*L)
    };

    struct CoupledIndElem {
        int a1{-1};
        int b1{-1};
        int a2{-1};
        int b2{-1};
        double g11{0.0};
        double g12{0.0};
        double g22{0.0};
    };

    struct InBranch {
        int posNode{-1};
        int negNode{-1};
        double scale{1.0};
    };

    struct OutProbe {
        int posNode{-1};
        int negNode{-1};
    };

    void clearNetlist(double sampleRate) noexcept {
        dt_ = 1.0 / sampleRate;
        m_.fill(0.0);
        for (std::size_t i = 0; i < N_NODES; ++i) {
            m_(i, i) = 1.0e-12;
        }
        numCaps_ = 0;
        numInds_ = 0;
        numCoupled_ = 0;
        numIns_ = 0;
        numOuts_ = 0;
        inBranches_.fill(InBranch{});
        outProbes_.fill(OutProbe{});
    }

    void addConductance(int a, int b, double g) noexcept {
        if (a >= 0) {
            m_(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += g;
        }
        if (b >= 0) {
            m_(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += g;
        }
        if (a >= 0 && b >= 0) {
            m_(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= g;
            m_(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= g;
        }
    }

    void addResistor(int a, int b, double r) noexcept { addConductance(a, b, 1.0 / r); }

    void addVccs(int outP, int outN, int inP, int inN, double gm) noexcept {
        auto stamp = [&](int r, int c, double v) noexcept {
            if (r >= 0 && c >= 0) {
                m_(static_cast<std::size_t>(r), static_cast<std::size_t>(c)) += v;
            }
        };
        stamp(outP, inP, gm);
        stamp(outP, inN, -gm);
        stamp(outN, inP, -gm);
        stamp(outN, inN, gm);
    }

    void addCapacitor(int a, int b, double cVal) noexcept {
        if (numCaps_ >= N_CAPS || cVal <= 0.0) {
            return;
        }
        const double gEq = (2.0 * cVal) / dt_;
        addConductance(a, b, gEq);
        caps_[numCaps_++] = CapElem{a, b, gEq};
    }

    void addInductor(int a, int b, double lVal) noexcept {
        if (numInds_ >= N_INDS || lVal <= 0.0) {
            return;
        }
        const double gEq = dt_ / (2.0 * lVal);
        addConductance(a, b, gEq);
        inds_[numInds_++] = IndElem{a, b, gEq};
    }

    void addCoupledInductor(int a1, int b1, int a2, int b2, double lp, double ls, double k) noexcept {
        if (numCoupled_ >= N_COUPLED_L) {
            return;
        }
        const double m12 = k * std::sqrt(lp * ls);
        const double det = lp * ls - m12 * m12;
        const double invDet = (det > 1.0e-30) ? (1.0 / det) : 0.0;
        const double halfDt = 0.5 * dt_;
        const double g11 = halfDt * ls * invDet;
        const double g12 = -halfDt * m12 * invDet;
        const double g22 = halfDt * lp * invDet;

        addConductance(a1, b1, g11);
        addConductance(a2, b2, g22);
        auto stampCross = [&](int r, int c, double v) noexcept {
            if (r >= 0 && c >= 0) {
                m_(static_cast<std::size_t>(r), static_cast<std::size_t>(c)) += v;
            }
        };
        stampCross(a1, a2, g12);
        stampCross(a1, b2, -g12);
        stampCross(b1, a2, -g12);
        stampCross(b1, b2, g12);
        stampCross(a2, a1, g12);
        stampCross(a2, b1, -g12);
        stampCross(b2, a1, -g12);
        stampCross(b2, b1, g12);

        coupled_[numCoupled_++] = CoupledIndElem{a1, b1, a2, b2, g11, g12, g22};
    }

    void setInputBranch(std::size_t idx, int posNode, int negNode, double scale) noexcept {
        if (idx < N_IN) {
            inBranches_[idx] = InBranch{posNode, negNode, scale};
            if (idx + 1 > numIns_) {
                numIns_ = idx + 1;
            }
        }
    }

    void setOutputProbe(std::size_t idx, int posNode, int negNode = -1) noexcept {
        if (idx < N_OUT) {
            outProbes_[idx] = OutProbe{posNode, negNode};
            if (idx + 1 > numOuts_) {
                numOuts_ = idx + 1;
            }
        }
    }

    void finalize(bool keepMInv = false) noexcept {
        mInv_ = invertMatrix<N_NODES>(m_);
        rebuildCompressedPorts();
        (void)keepMInv;
    }

    void updateInputPortConductance(int nodeA, int nodeB, double deltaG) noexcept {
        Vec<N_NODES> u{};
        if (nodeA >= 0) {
            u[static_cast<std::size_t>(nodeA)] = 1.0;
        }
        if (nodeB >= 0) {
            u[static_cast<std::size_t>(nodeB)] = -1.0;
        }
        shermanMorrisonUpdate<N_NODES>(mInv_, u, u, deltaG);
        rebuildCompressedPorts();
    }

    void resetState() noexcept { iEq_.fill(0.0); }
    void copyStateFrom(const CompanionMna& other) noexcept { iEq_ = other.iEq_; }

    Vec<N_OUT> processSample(const Vec<N_IN>& u) noexcept {
        // Build port source vector src[0..kCols-1] = [iEq_, u]
        Vec<kCols> src{};
        for (std::size_t i = 0; i < kNumReact; ++i) {
            src[i] = iEq_[i];
        }
        for (std::size_t i = 0; i < N_IN; ++i) {
            src[kNumReact + i] = u[i];
        }

        // Compute branch voltages for reactive elements + output voltages
        Vec<kRows> y{};
        for (std::size_t r = 0; r < kRows; ++r) {
            double acc = 0.0;
            const std::size_t rowOff = r * kCols;
            for (std::size_t c = 0; c < kCols; ++c) {
                acc += hPort_.data[rowOff + c] * src[c];
            }
            y[r] = acc;
        }

        // Update trapezoidal companion history currents using exact matrix slot offsets
        for (std::size_t i = 0; i < numCaps_; ++i) {
            const std::size_t p = i;
            iEq_[p] = 2.0 * caps_[i].gEq * y[p] - iEq_[p];
        }
        for (std::size_t i = 0; i < numInds_; ++i) {
            const std::size_t p = N_CAPS + i;
            iEq_[p] = 2.0 * inds_[i].gEq * y[p] + iEq_[p];
        }
        for (std::size_t i = 0; i < numCoupled_; ++i) {
            const auto& cp = coupled_[i];
            const std::size_t p = N_CAPS + N_INDS + 2 * i;
            const double v1 = y[p];
            const double v2 = y[p + 1];
            iEq_[p]     = 2.0 * (cp.g11 * v1 + cp.g12 * v2) + iEq_[p];
            iEq_[p + 1] = 2.0 * (cp.g12 * v1 + cp.g22 * v2) + iEq_[p + 1];
        }

        Vec<N_OUT> out{};
        for (std::size_t i = 0; i < N_OUT; ++i) {
            out[i] = y[kNumReact + i];
        }
        return out;
    }

private:
    void rebuildCompressedPorts() noexcept {
        hPort_.fill(0.0);

        auto mInvPort = [&](int rPos, int rNeg, int cPos, int cNeg) noexcept -> double {
            double v = 0.0;
            if (rPos >= 0 && cPos >= 0) {
                v += mInv_(static_cast<std::size_t>(rPos), static_cast<std::size_t>(cPos));
            }
            if (rPos >= 0 && cNeg >= 0) {
                v -= mInv_(static_cast<std::size_t>(rPos), static_cast<std::size_t>(cNeg));
            }
            if (rNeg >= 0 && cPos >= 0) {
                v -= mInv_(static_cast<std::size_t>(rNeg), static_cast<std::size_t>(cPos));
            }
            if (rNeg >= 0 && cNeg >= 0) {
                v += mInv_(static_cast<std::size_t>(rNeg), static_cast<std::size_t>(cNeg));
            }
            return v;
        };

        auto colPort = [&](std::size_t cIdx, int& pNode, int& nNode, double& signScale) noexcept {
            std::size_t off = 0;
            if (cIdx < numCaps_) {
                pNode = caps_[cIdx].a;
                nNode = caps_[cIdx].b;
                signScale = 1.0; // +i_eq into a, -i_eq into b
                return;
            }
            off += N_CAPS;
            if (cIdx >= off && cIdx < off + numInds_) {
                const std::size_t k = cIdx - off;
                pNode = inds_[k].a;
                nNode = inds_[k].b;
                signScale = -1.0; // -i_eq into a, +i_eq into b
                return;
            }
            off += N_INDS;
            if (cIdx >= off && cIdx < off + 2 * numCoupled_) {
                const std::size_t k = (cIdx - off) / 2;
                const std::size_t w = (cIdx - off) % 2;
                pNode = (w == 0) ? coupled_[k].a1 : coupled_[k].a2;
                nNode = (w == 0) ? coupled_[k].b1 : coupled_[k].b2;
                signScale = -1.0;
                return;
            }
            if (cIdx >= kNumReact) {
                const std::size_t k = cIdx - kNumReact;
                pNode = inBranches_[k].posNode;
                nNode = inBranches_[k].negNode;
                signScale = inBranches_[k].scale;
                return;
            }
            pNode = -1;
            nNode = -1;
            signScale = 0.0;
        };

        auto rowPort = [&](std::size_t rIdx, int& pNode, int& nNode) noexcept {
            std::size_t off = 0;
            if (rIdx < numCaps_) {
                pNode = caps_[rIdx].a;
                nNode = caps_[rIdx].b;
                return;
            }
            off += N_CAPS;
            if (rIdx >= off && rIdx < off + numInds_) {
                const std::size_t k = rIdx - off;
                pNode = inds_[k].a;
                nNode = inds_[k].b;
                return;
            }
            off += N_INDS;
            if (rIdx >= off && rIdx < off + 2 * numCoupled_) {
                const std::size_t k = (rIdx - off) / 2;
                const std::size_t w = (rIdx - off) % 2;
                pNode = (w == 0) ? coupled_[k].a1 : coupled_[k].a2;
                nNode = (w == 0) ? coupled_[k].b1 : coupled_[k].b2;
                return;
            }
            if (rIdx >= kNumReact) {
                const std::size_t k = rIdx - kNumReact;
                pNode = outProbes_[k].posNode;
                nNode = outProbes_[k].negNode;
                return;
            }
            pNode = -1;
            nNode = -1;
        };

        for (std::size_t r = 0; r < kRows; ++r) {
            int rp = -1, rn = -1;
            rowPort(r, rp, rn);
            if (rp < 0 && rn < 0) {
                continue;
            }
            for (std::size_t c = 0; c < kCols; ++c) {
                int cp = -1, cn = -1;
                double sc = 0.0;
                colPort(c, cp, cn, sc);
                if (std::abs(sc) < 1.0e-30) {
                    continue;
                }
                hPort_(r, c) = sc * mInvPort(rp, rn, cp, cn);
            }
        }
    }

    double dt_{1.0 / 96000.0};
    Mat<N_NODES, N_NODES> m_{};
    Mat<N_NODES, N_NODES> mInv_{};
    Mat<kRows, kCols> hPort_{};

    std::array<CapElem, N_CAPS> caps_{};
    std::array<IndElem, N_INDS> inds_{};
    std::array<CoupledIndElem, N_COUPLED_L> coupled_{};
    std::array<InBranch, N_IN> inBranches_{};
    std::array<OutProbe, N_OUT> outProbes_{};
    Vec<kNumReact> iEq_{};

    std::size_t numCaps_{0};
    std::size_t numInds_{0};
    std::size_t numCoupled_{0};
    std::size_t numIns_{0};
    std::size_t numOuts_{0};
};

} // namespace et5m::dsp
