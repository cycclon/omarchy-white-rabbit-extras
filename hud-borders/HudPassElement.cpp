#include "HudPassElement.hpp"
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include "HudFrame.hpp"

CHudPassElement::CHudPassElement(const CHudPassElement::SHudData& data_) : data(data_) {
    ;
}

std::vector<UP<IPassElement>> CHudPassElement::draw(Render::CRenderContext& ctx) {
    data.deco->drawPass(ctx, ctx.m_data.pMonitor.lock(), data.a);
    return {};
}

bool CHudPassElement::needsLiveBlur(Render::CRenderContext& ctx) {
    return false;
}

bool CHudPassElement::needsPrecomputeBlur(Render::CRenderContext& ctx) {
    return false;
}
