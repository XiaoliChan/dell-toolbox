#include "core/SceneDetector.h"

#include "core/Logger.h"

#include <algorithm>

namespace dtb {

SceneDetector::SceneDetector(SceneParams p) : m_params(std::move(p)) {
    rebuildNormalizedProcesses();
}

void SceneDetector::reset() {
    m_inScene = false;
    m_streak = 0;
    m_trigger.clear();
}

void SceneDetector::setParams(SceneParams p) {
    m_params = std::move(p);
    rebuildNormalizedProcesses();
    if (!m_params.enabled) {
        // Disabling must leave the scene immediately: the control loop skips
        // onTick() while disabled, so without this reset G-Mode would stay
        // pinned instead of falling back to the selected profile.
        reset();
    }
}

QString SceneDetector::normalizeProcessName(const QString& pathOrName) {
    QString s = pathOrName.trimmed();
    if (s.size() >= 2 && s.front() == QLatin1Char('"') && s.back() == QLatin1Char('"'))
        s = s.mid(1, s.size() - 2).trimmed();
    const int slash = std::max(s.lastIndexOf(QLatin1Char('/')), s.lastIndexOf(QLatin1Char('\\')));
    if (slash >= 0)
        s = s.mid(slash + 1).trimmed();
    return s.toLower();
}

void SceneDetector::rebuildNormalizedProcesses() {
    m_normalizedProcesses.clear();
    m_normalizedProcesses.reserve(m_params.gameProcesses.size());
    for (const QString& entry : m_params.gameProcesses) {
        const QString norm = normalizeProcessName(entry);
        if (!norm.isEmpty())
            m_normalizedProcesses.append(norm);
    }
}

QString SceneDetector::matchProcess(const QString& normalized) const {
    if (normalized.isEmpty())
        return {};
    for (const QString& want : m_normalizedProcesses) {
        if (want == normalized)
            return want;
    }
    return {};
}

void SceneDetector::onTick(const SystemSnapshot& s) {
    const QString proc = normalizeProcessName(s.foregroundProcess);
    const QString procHit = matchProcess(proc);
    const bool gpuEnter = s.gpu.utilPercent >= m_params.gpuEnterThreshold;
    const bool gpuSustain = s.gpu.utilPercent >= m_params.gpuExitThreshold;
    const int enterTicks = std::max(1, m_params.enterDebounceS);
    const int exitTicks = std::max(1, m_params.exitDebounceS);

    if (!m_inScene) {
        if (gpuEnter || !procHit.isEmpty())
            ++m_streak;
        else
            m_streak = 0;
        if (m_streak >= enterTicks) {
            m_inScene = true;
            m_streak = 0;
            m_trigger = procHit.isEmpty() ? QStringLiteral("gpu") : QStringLiteral("process:") + procHit;
            dtbLog(info) << "scene: game detected (" << m_trigger << ", gpu load"
                         << s.gpu.utilPercent << ")";
        }
    } else {
        if (gpuSustain || !procHit.isEmpty())
            m_streak = 0;
        else
            ++m_streak;
        if (m_streak >= exitTicks) {
            m_inScene = false;
            m_trigger.clear();
            m_streak = 0;
            dtbLog(info) << "scene: game over";
        }
    }
}

} // namespace dtb
