#include "core/FanCurve.h"

#include <algorithm>

namespace dtb {

namespace {
constexpr int kMinCurveTempC = -50;
constexpr int kMaxCurveTempC = 150;
} // namespace

FanCurve FanCurve::defaultCurve() {
    FanCurve c;
    c.setPoints({{40, 30}, {60, 45}, {75, 65}, {85, 85}, {95, 100}});
    return c;
}

void FanCurve::setPoints(QList<QPair<int, int>> pts) {
    std::sort(pts.begin(), pts.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    if (pts.size() < 2) {
        m_points.clear();
        return;
    }
    for (int i = 0; i < pts.size(); ++i) {
        if (pts[i].first < kMinCurveTempC || pts[i].first > kMaxCurveTempC) {
            m_points.clear();
            return;
        }
        if (pts[i].second < 0 || pts[i].second > 100) {
            m_points.clear();
            return;
        }
        if (i > 0 && pts[i].first == pts[i - 1].first) {
            m_points.clear();
            return;
        }
    }
    m_points = std::move(pts);
}

const QList<QPair<int, int>>& FanCurve::points() const { return m_points; }

bool FanCurve::valid() const {
    // setPoints() is the sole mutator and clears m_points on any range or
    // strict-monotonicity violation, so >= 2 stored points implies validity.
    return m_points.size() >= 2;
}

int FanCurve::percentFor(int tempC, bool fallingEdge) const {
    if (!valid())
        return 100; // a broken curve must never stall the fans
    const int t = fallingEdge ? tempC + hysteresisC : tempC;
    if (t <= m_points.first().first)
        return m_points.first().second;
    for (int i = 1; i < m_points.size(); ++i) {
        if (t <= m_points[i].first) {
            const int dx = m_points[i].first - m_points[i - 1].first;
            const int dy = m_points[i].second - m_points[i - 1].second;
            const int num = dy * (t - m_points[i - 1].first);
            const int rounded = dy >= 0 ? (num + dx / 2) / dx : (num - dx / 2) / dx;
            return m_points[i - 1].second + rounded;
        }
    }
    return m_points.last().second;
}

} // namespace dtb
