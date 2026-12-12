#include "viewmodels/AppSettings.hpp"

#include "core/algorithms/LineupValidator.hpp"
#include "core/domain/Permissions.hpp"
#include "services/Session.hpp"
#include "viewmodels/ErrorPresenter.hpp"
#include "viewmodels/ServiceRegistry.hpp"

#include <QSettings>

#include <algorithm>
#include <string>

namespace fdss::viewmodels {

namespace {
constexpr auto kDarkThemeKey = "ui/darkTheme";
constexpr auto kYellowCardThresholdKey = "rules/yellowCardThreshold";
// The threshold that switching suspensions on again restores (P20).
constexpr auto kSuspensionThresholdKey = "rules/suspensionThreshold";
constexpr auto kShowAdvancedModulesKey = "ui/showAdvancedModules";

int clampedThreshold(int threshold) {
    return std::clamp(threshold, core::kMinYellowCardThreshold, core::kMaxYellowCardThreshold);
}

bool inRange(int threshold) {
    return threshold >= core::kMinYellowCardThreshold && threshold <= core::kMaxYellowCardThreshold;
}

// A stored 0 stays off; anything else is clamped as before P20.
int storedThreshold() {
    const int stored =
        QSettings().value(kYellowCardThresholdKey, core::kDefaultYellowCardThreshold).toInt();
    return stored == 0 ? 0 : clampedThreshold(stored);
}

int storedSuspensionThreshold(int threshold) {
    if (threshold != 0) {
        return threshold;
    }
    return clampedThreshold(
        QSettings().value(kSuspensionThresholdKey, core::kDefaultYellowCardThreshold).toInt());
}

// The singleton also lives where no registry is installed (the component tests): nobody may
// change the rules there.
bool mayManageSettings() {
    return ServiceRegistry::isInstalled() &&
           ServiceRegistry::instance().session().isAllowed(core::Permission::ManageSettings);
}
} // namespace

AppSettings::AppSettings(QObject* parent)
    : QObject(parent), m_darkTheme(QSettings().value(kDarkThemeKey, true).toBool()),
      m_yellowCardThreshold(storedThreshold()),
      m_suspensionThreshold(storedSuspensionThreshold(m_yellowCardThreshold)),
      m_showAdvancedModules(QSettings().value(kShowAdvancedModulesKey, false).toBool()) {}

bool AppSettings::darkTheme() const { return m_darkTheme; }

void AppSettings::setDarkTheme(bool darkTheme) {
    if (m_darkTheme == darkTheme) {
        return;
    }
    m_darkTheme = darkTheme;
    QSettings().setValue(kDarkThemeKey, m_darkTheme);
    emit darkThemeChanged();
}

int AppSettings::yellowCardThreshold() const { return m_yellowCardThreshold; }

bool AppSettings::yellowCardSuspensions() const { return m_yellowCardThreshold != 0; }

int AppSettings::suspensionThreshold() const { return m_suspensionThreshold; }

bool AppSettings::setYellowCardThreshold(int threshold) {
    if (!mayManageSettings()) {
        emit errorOccurred(ErrorPresenter::message(
            core::Error{core::ErrorCode::PermissionDenied, "yellow card threshold", {}}));
        return false;
    }
    if (threshold != 0 && !inRange(threshold)) {
        emit errorOccurred(ErrorPresenter::message(core::Error{
            core::ErrorCode::InvalidInput, "yellow card threshold " + std::to_string(threshold),
            "yellow_card_threshold"}));
        return false;
    }
    if (threshold == m_yellowCardThreshold) {
        return true;
    }
    m_yellowCardThreshold = threshold;
    QSettings().setValue(kYellowCardThresholdKey, m_yellowCardThreshold);
    if (threshold != 0) {
        m_suspensionThreshold = threshold;
        QSettings().setValue(kSuspensionThresholdKey, m_suspensionThreshold);
    }
    emit yellowCardThresholdChanged();
    return true;
}

bool AppSettings::setYellowCardSuspensions(bool on) {
    return setYellowCardThreshold(on ? m_suspensionThreshold : 0);
}

int AppSettings::minYellowCardThreshold() const { return core::kMinYellowCardThreshold; }

int AppSettings::maxYellowCardThreshold() const { return core::kMaxYellowCardThreshold; }

bool AppSettings::showAdvancedModules() const { return m_showAdvancedModules; }

void AppSettings::setShowAdvancedModules(bool show) {
    if (m_showAdvancedModules == show) {
        return;
    }
    m_showAdvancedModules = show;
    QSettings().setValue(kShowAdvancedModulesKey, m_showAdvancedModules);
    emit showAdvancedModulesChanged();
}

} // namespace fdss::viewmodels
