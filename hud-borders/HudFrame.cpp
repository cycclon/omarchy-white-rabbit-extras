#include "HudFrame.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

#include <libdrm/drm_fourcc.h>

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprutils/memory/Casts.hpp>

using namespace Hyprutils::Memory;
using namespace Render::GL;

#include "HudPassElement.hpp"
#include "globals.hpp"

CHudFrame::CHudFrame(PHLWINDOW pWindow) : IHyprWindowDecoration(pWindow), m_pWindow(pWindow) {
    m_lastWindowPos  = pWindow->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    m_lastWindowSize = pWindow->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
}

CHudFrame::~CHudFrame() {
    damageEntire();
}

static double ringThickness() {
    return std::max<Config::INTEGER>(0, hudVars.outerThickness->value()) + std::max<Config::INTEGER>(0, hudVars.gap->value()) +
        std::max<Config::INTEGER>(0, hudVars.innerThickness->value());
}

// Space reserved on each edge, in logical px. Normally just the ring. With
// fit_content, also enough to keep the window content out of every cut and
// notch, so those show whatever is behind the window.
static SBoxExtents frameExtents() {
    const double t = ringThickness();
    if (!hudVars.fitContent->value())
        return {{t, t}, {t, t}};

    auto val = [](const SP<Config::Values::CIntValue>& v) { return static_cast<double>(std::max<Config::INTEGER>(0, v->value())); };

    // A notch steps in by its depth, so that edge gives up the same.
    const double L = val(hudVars.notchLeftLength) > 0 ? val(hudVars.notchLeftDepth) : 0.0;
    const double R = val(hudVars.notchRightLength) > 0 ? val(hudVars.notchRightDepth) : 0.0;

    // A 45-degree cut of depth c clears the content corner once the insets on
    // its two edges add up to c, less what the ring already gives: the ring's
    // inner edge sits t in from both edges, which is (2 - sqrt 2) * t further
    // along the cut's normal than the cut itself.
    const double RING = (2.0 - std::sqrt(2.0)) * t;
    auto         need = [RING](double c) { return std::max(0.0, c - RING); };

    double       top = std::max({0.0, need(val(hudVars.chamferTL)) - L, need(val(hudVars.chamferTR)) - R});
    double       bot = std::max({0.0, need(val(hudVars.chamferBL)) - L, need(val(hudVars.chamferBR)) - R});

    // The gauge rides the inside of the bottom line; keep it off the content.
    if (hudVars.gauge->value())
        bot = std::max(bot, val(hudVars.gaugeHeight) + val(hudVars.gaugeInset));

    // The name plate rides the inside of the right line, inset on both sides.
    double right = R;
    if (hudVars.title->value())
        right = std::max(right, val(hudVars.titleHeight) + 2 * val(hudVars.gaugeInset));

    return {{t + L, t + std::ceil(top)}, {t + right, t + std::ceil(bot)}};
}

// The program's name for the plate, as the app launcher shows it: the Name of
// the desktop entry whose StartupWMClass is the window's class (web apps such
// as chrome-web.whatsapp.com__-Default only match this way), else of the
// entry named after the class (org.telegram.desktop.desktop). Without either,
// the class minus its reverse-domain prefix, then the title.
namespace {
    struct SDesktopIndex {
        std::unordered_map<std::string, std::string> byWmClass, byFileId; // lowercase keys
        std::chrono::steady_clock::time_point       scanned{};
        bool                                        valid = false;
    };

    std::string lower(std::string s) {
        std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
        return s;
    }

    // ~/.local/share first so user entries win, then the XDG data dirs.
    std::vector<std::filesystem::path> applicationDirs() {
        std::vector<std::filesystem::path> dirs;
        if (const char* home = std::getenv("XDG_DATA_HOME"); home && *home)
            dirs.emplace_back(std::filesystem::path(home) / "applications");
        else if (const char* h = std::getenv("HOME"); h && *h)
            dirs.emplace_back(std::filesystem::path(h) / ".local/share/applications");

        const char*        env = std::getenv("XDG_DATA_DIRS");
        std::stringstream  ss(env && *env ? env : "/usr/local/share:/usr/share");
        std::string        dir;
        while (std::getline(ss, dir, ':'))
            if (!dir.empty())
                dirs.emplace_back(std::filesystem::path(dir) / "applications");
        return dirs;
    }

    void scan(SDesktopIndex& idx) {
        idx.byWmClass.clear();
        idx.byFileId.clear();
        for (const auto& dir : applicationDirs()) {
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
                if (e.path().extension() != ".desktop")
                    continue;
                std::ifstream in(e.path());
                std::string   line, name, wmClass;
                bool          main = false;
                while (std::getline(in, line)) {
                    if (line.starts_with('[')) {
                        // Actions follow the main entry and have Names of their own.
                        if (main)
                            break;
                        main = line == "[Desktop Entry]";
                    } else if (main && name.empty() && line.starts_with("Name="))
                        name = line.substr(5);
                    else if (main && line.starts_with("StartupWMClass="))
                        wmClass = line.substr(15);
                }
                if (name.empty())
                    continue;
                // emplace keeps the first one seen, i.e. the user's.
                if (!wmClass.empty())
                    idx.byWmClass.emplace(lower(wmClass), name);
                idx.byFileId.emplace(lower(e.path().stem().string()), name);
            }
        }
        idx.scanned = std::chrono::steady_clock::now();
        idx.valid   = true;
    }

    std::string launcherName(SDesktopIndex& idx, const std::string& cls) {
        const auto key  = lower(cls);
        auto       find = [&]() -> std::string {
            if (auto it = idx.byWmClass.find(key); it != idx.byWmClass.end())
                return it->second;
            if (auto it = idx.byFileId.find(key); it != idx.byFileId.end())
                return it->second;
            return {};
        };
        if (!idx.valid)
            scan(idx);
        auto name = find();
        // A miss may be an app installed since the last scan.
        if (name.empty() && std::chrono::steady_clock::now() - idx.scanned > std::chrono::seconds(30)) {
            scan(idx);
            name = find();
        }
        return name;
    }
}

static std::string programName(const PHLWINDOW& w) {
    static SDesktopIndex                                index;
    static std::unordered_map<std::string, std::string> cache;

    const std::string cls = !w->metadata().appID().empty() ? w->metadata().appID() : w->metadata().initialAppID();

    std::string name;
    if (auto it = cache.find(cls); it != cache.end())
        name = it->second;
    else if (!cls.empty()) {
        name = launcherName(index, cls);
        if (!name.empty())
            cache.emplace(cls, name);
    }

    if (name.empty()) {
        name = cls;
        if (const auto dot = name.find_last_of('.'); dot != std::string::npos && dot + 1 < name.size())
            name = name.substr(dot + 1);
    }
    if (name.empty())
        name = w->metadata().title();
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::toupper(c); });
    return name;
}

static bool sameExtents(const SBoxExtents& a, const SBoxExtents& b) {
    return a.topLeft == b.topLeft && a.bottomRight == b.bottomRight;
}

SDecorationPositioningInfo CHudFrame::getPositioningInfo() {
    SDecorationPositioningInfo info;
    info.policy   = DECORATION_POSITION_STICKY;
    info.reserved = true;
    info.priority = 9990;
    info.edges    = DECORATION_EDGE_BOTTOM | DECORATION_EDGE_LEFT | DECORATION_EDGE_RIGHT | DECORATION_EDGE_TOP;

    if (!m_hasExtents) {
        m_lastExtents = frameExtents();
        m_hasExtents  = true;
    }
    info.desiredExtents = m_lastExtents;

    return info;
}

void CHudFrame::onPositioningReply(const SDecorationPositioningReply& reply) {
    m_bAssignedGeometry = reply.assignedGeometry;
}

uint64_t CHudFrame::getDecorationFlags() {
    return DECORATION_PART_OF_MAIN_WINDOW;
}

eDecorationLayer CHudFrame::getDecorationLayer() {
    return DECORATION_LAYER_OVER;
}

std::string CHudFrame::getDisplayName() {
    return "HUD Frame";
}

eDecorationType CHudFrame::getDecorationType() {
    return DECORATION_CUSTOM;
}

void CHudFrame::draw(Render::CRenderContext& ctx, PHLMONITOR pMonitor, const float& a, const Render::SWindowRenderPresentation& presentation) {
    if (!validMapped(m_pWindow))
        return;

    const auto PWINDOW = m_pWindow.lock();

    if (!PWINDOW->m_ruleApplicator->decorate().valueOrDefault())
        return;

    CHudPassElement::SHudData data;
    data.deco = this;
    data.a    = a;

    g_pHyprRenderer->addPassElement(ctx, makeUnique<CHudPassElement>(data));
}

void CHudFrame::rebuildTexture(const SFrameParams& p) {
    auto* surf = renderHudFrame(p);
    if (!surf) {
        m_tex = nullptr;
        return;
    }

    auto* data   = cairo_image_surface_get_data(surf);
    auto  stride = cairo_image_surface_get_stride(surf);

    // Cairo's ARGB32 is premultiplied BGRA in memory on little-endian, which is
    // exactly DRM_FORMAT_ARGB8888.
    m_tex = g_pHyprRenderer->createTexture(DRM_FORMAT_ARGB8888, data, stride, Vector2D{(double)p.w, (double)p.h});

    cairo_surface_destroy(surf);

    m_lastParams = p;
    m_hasParams  = true;
}

void CHudFrame::drawPass(Render::CRenderContext& ctx, PHLMONITOR pMonitor, const float& a) {
    const auto PWINDOW = m_pWindow.lock();
    if (!PWINDOW || !pMonitor)
        return;

    const double thickness = ringThickness();
    if (thickness <= 0)
        return;

    const auto PWORKSPACE      = PWINDOW->m_workspace;
    const auto WORKSPACEOFFSET = PWORKSPACE && !(PWINDOW->m_state & Desktop::View::WINDOW_STATE_PINNED) ? PWORKSPACE->m_renderOffset->value() : Vector2D();

    CBox       fullBox = m_bAssignedGeometry;
    fullBox.translate(g_pDecorationPositioner->getEdgeDefinedPoint(DECORATION_EDGE_BOTTOM | DECORATION_EDGE_LEFT | DECORATION_EDGE_RIGHT | DECORATION_EDGE_TOP, PWINDOW));
    fullBox.translate(PWINDOW->presentation().floatingOffset() - pMonitor->m_position + WORKSPACEOFFSET);

    if (fullBox.width < 1 || fullBox.height < 1)
        return;

    fullBox.scale(pMonitor->m_scale).round();

    const double SCALE   = pMonitor->m_scale;
    const bool   FOCUSED = Desktop::focusState()->window() == PWINDOW;

    const CHyprColor INNERCOL{static_cast<uint64_t>(FOCUSED ? hudVars.colActive->value() : hudVars.colInactive->value())};
    const CHyprColor OUTERCOL{static_cast<uint64_t>(FOCUSED ? hudVars.colOuterActive->value() : hudVars.colOuterInactive->value())};
    const CHyprColor MASKCOL{static_cast<uint64_t>(hudVars.colMask->value())};
    const uint64_t   TITLEVAL = static_cast<uint64_t>(FOCUSED ? hudVars.colTitleActive->value() : hudVars.colTitleInactive->value());
    // A fully transparent title colour (the default) means "use col.mask, opaque".
    CHyprColor       TITLECOL{TITLEVAL};
    if (TITLECOL.a <= 0.0)
        TITLECOL = CHyprColor{static_cast<float>(MASKCOL.r), static_cast<float>(MASKCOL.g), static_cast<float>(MASKCOL.b), 1.0f};

    SFrameParams p;
    p.w          = static_cast<int>(fullBox.width);
    p.h          = static_cast<int>(fullBox.height);
    p.outer      = std::max<Config::INTEGER>(0, hudVars.outerThickness->value()) * SCALE;
    p.gap        = std::max<Config::INTEGER>(0, hudVars.gap->value()) * SCALE;
    p.inner      = std::max<Config::INTEGER>(0, hudVars.innerThickness->value()) * SCALE;
    p.chamTL     = std::max<Config::INTEGER>(0, hudVars.chamferTL->value()) * SCALE;
    p.chamTR     = std::max<Config::INTEGER>(0, hudVars.chamferTR->value()) * SCALE;
    p.chamBR     = std::max<Config::INTEGER>(0, hudVars.chamferBR->value()) * SCALE;
    p.chamBL     = std::max<Config::INTEGER>(0, hudVars.chamferBL->value()) * SCALE;
    p.notchRStart  = std::clamp<Config::INTEGER>(hudVars.notchRightStart->value(), 0, 100) / 100.0;
    p.notchRLength = std::clamp<Config::INTEGER>(hudVars.notchRightLength->value(), 0, 100) / 100.0;
    p.notchRDepth  = std::max<Config::INTEGER>(0, hudVars.notchRightDepth->value()) * SCALE;
    p.notchLStart  = std::clamp<Config::INTEGER>(hudVars.notchLeftStart->value(), 0, 100) / 100.0;
    p.notchLLength = std::clamp<Config::INTEGER>(hudVars.notchLeftLength->value(), 0, 100) / 100.0;
    p.notchLDepth  = std::max<Config::INTEGER>(0, hudVars.notchLeftDepth->value()) * SCALE;
    p.ticks      = hudVars.ticks->value();
    p.tickLength = std::max<Config::INTEGER>(0, hudVars.tickLength->value()) * SCALE;
    p.tickInset  = std::max<Config::INTEGER>(0, hudVars.tickInset->value()) * SCALE;
    p.tab        = hudVars.tab->value();
    p.tabLength  = std::max<Config::INTEGER>(0, hudVars.tabLength->value()) * SCALE;
    p.hatch      = hudVars.hatch->value();
    p.hatchCount = static_cast<int>(hudVars.hatchCount->value());
    p.hatchSize  = std::max<Config::INTEGER>(0, hudVars.hatchSize->value()) * SCALE;
    p.gauge            = hudVars.gauge->value();
    p.gaugeFill        = hudVars.gaugeFill->value();
    p.gaugeStart       = std::clamp<Config::INTEGER>(hudVars.gaugeStart->value(), 0, 100) / 100.0;
    p.gaugeHeight      = std::max<Config::INTEGER>(0, hudVars.gaugeHeight->value()) * SCALE;
    p.gaugeLength      = std::max<Config::INTEGER>(0, hudVars.gaugeLength->value()) * SCALE;
    p.gaugeInset       = std::max<Config::INTEGER>(0, hudVars.gaugeInset->value()) * SCALE;
    p.gaugeStripes     = static_cast<int>(hudVars.gaugeStripes->value());
    p.gaugeStripeWidth = std::max<Config::INTEGER>(0, hudVars.gaugeStripeWidth->value()) * SCALE;
    p.gaugeGap         = std::max<Config::INTEGER>(0, hudVars.gaugeGap->value()) * SCALE;
    p.mask       = hudVars.mask->value();
    p.title       = hudVars.title->value();
    p.titleHeight = std::max<Config::INTEGER>(0, hudVars.titleHeight->value()) * SCALE;
    if (p.title) {
        p.titleText = programName(PWINDOW);
        p.titleFont    = hudVars.titleFont->value();
        p.fontGeneration = g_hudFontGeneration;
        p.titleWeight  = static_cast<int>(hudVars.titleWeight->value());
        p.titleStroke  = std::max<Config::INTEGER>(0, hudVars.titleStroke->value()) / 100.0;
        p.titleSpacing = std::max<Config::INTEGER>(0, hudVars.titleSpacing->value()) / 100.0;
    }

    const auto EXTENTS = frameExtents();
    p.fitContent       = hudVars.fitContent->value();
    p.padL             = EXTENTS.topLeft.x * SCALE;
    p.padT             = EXTENTS.topLeft.y * SCALE;
    p.padR             = EXTENTS.bottomRight.x * SCALE;
    p.padB             = EXTENTS.bottomRight.y * SCALE;
    p.mr         = MASKCOL.r;
    p.mg         = MASKCOL.g;
    p.mb         = MASKCOL.b;
    p.ma         = MASKCOL.a;
    p.ir         = INNERCOL.r;
    p.ig         = INNERCOL.g;
    p.ib         = INNERCOL.b;
    p.ia         = INNERCOL.a;
    p.or_        = OUTERCOL.r;
    p.og         = OUTERCOL.g;
    p.ob         = OUTERCOL.b;
    p.oa         = OUTERCOL.a;
    p.tr_        = TITLECOL.r;
    p.tg         = TITLECOL.g;
    p.tb         = TITLECOL.b;
    p.ta         = TITLECOL.a;

    if (p.w < 2 || p.h < 2)
        return;

    if (!m_hasParams || !(p == m_lastParams) || !m_tex || m_tex->m_texID == 0)
        rebuildTexture(p);

    if (!m_tex)
        return;

    g_pHyprOpenGL->scissor(ctx, nullptr);
    g_pHyprOpenGL->renderTexture(ctx, m_tex, fullBox, {.a = a});

    m_seExtents        = EXTENTS;
    m_bLastRelativeBox = CBox{0, 0, m_lastWindowSize.x, m_lastWindowSize.y}.addExtents(m_seExtents);

    // A config change that moves the insets has to re-lay-out the window.
    if (!sameExtents(EXTENTS, m_lastExtents)) {
        m_lastExtents = EXTENTS;
        g_pDecorationPositioner->repositionDeco(this);
    }
}

void CHudFrame::updateWindow(PHLWINDOW pWindow) {
    m_lastWindowPos  = pWindow->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    m_lastWindowSize = pWindow->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT);

    damageEntire();
}

void CHudFrame::damageEntire() {
    CBox dm = m_bLastRelativeBox.copy().translate(m_lastWindowPos).expand(2);
    g_pHyprRenderer->damageBox(dm);
}
