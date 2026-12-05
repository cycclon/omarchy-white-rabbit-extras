-- White Rabbit: green console text inside a cyan HUD frame.
--
-- The theme's Hyprland config. It lives here in the extras, not in the theme
-- repo, because Omarchy's gallery takes no code in a theme; install.sh copies
-- it to ~/.config/omarchy/themes/white-rabbit/hyprland.lua, together with the
-- hud-borders plugin and cursors it sets up.
--
-- rounding_power controls the superellipse exponent used for corners:
-- 2.0 is a circular arc, >2 is a squircle, and 1.0 collapses the curve into
-- a straight 45-degree line -- a true chamfer. That is what gives the frame
-- its angled corners while costing far less window area than round corners.

local active_border_color = { colors = { "rgba(378999ff)", "rgba(06506bff)" }, angle = 45 }
local inactive_border_color = "rgba(0d3b4acc)"

hl.config({
  general = {
    -- hud-borders draws the entire frame, including the thick inner line. If
    -- Hyprland drew its own border too it would trace a uniformly-chamfered
    -- path across the asymmetric corners. The colours below still matter as a
    -- fallback: restore border_size = 2 if the plugin ever stops loading.
    border_size = 0,

    col = {
      active_border = active_border_color,
      inactive_border = inactive_border_color,
    },
  },

  group = {
    col = {
      border_active = active_border_color,
      border_inactive = inactive_border_color,
    },
  },

  plugin = {
    -- hud-borders: our own plugin. Draws the whole frame in cairo, so corners
    -- can differ from one another and carry ornaments.
    hud_borders = {
      outer_thickness = 1,
      gap             = 1,
      inner_thickness = 2,

      col = {
        active         = "rgba(378999ff)",
        inactive       = "rgba(0d3b4acc)",
        outer_active   = "rgba(06506bcc)",
        outer_inactive = "rgba(0d3b4a66)",
        -- Painted into the corner cuts. Hyprland rounds window content
        -- uniformly and a decoration cannot clip it, so a chamfer deeper than
        -- decoration:rounding would otherwise show content in the cut.
        mask           = "rgba(020d06f2)",
      },

      -- Shrink window content clear of every cut and notch instead of
      -- painting over it. The cuts and notches then show whatever is behind
      -- the window, and col.mask fills the band between the content and the
      -- frame so each window still reads as one panel.
      fit_content = true,

      chamfer_top_left     = 24,
      chamfer_top_right    = 0,
      chamfer_bottom_right = 36,
      chamfer_bottom_left  = 0,

      -- A step cut into the right edge: in at 45 degrees at 20% of the height,
      -- down, and back out by 50%. Length is a share of the window height and
      -- includes both slopes; depth is how far in it steps.
      notch_right_start  = 20,
      notch_right_length = 30,
      notch_right_depth  = 16,

      -- A smaller, shallower one lower on the left edge, from 70% to 85%.
      notch_left_start  = 70,
      notch_left_length = 15,
      notch_left_depth  = 8,

      -- Ornaments off: ticks sit at all four corners, the tab rides the
      -- top-right cut and the hatch the bottom-right one. The frame keeps its
      -- chamfers -- only the marks inside them are gone. Lengths are left in
      -- place so turning any one back on restores its former shape.
      ticks       = false,
      tick_length = 16,
      tick_inset  = 5,

      tab         = false,
      tab_length  = 34,

      hatch       = false,
      hatch_count = 3,
      hatch_size  = 18,

      -- Gauge riding the inside of the bottom line from 60% across: a slanted
      -- bar and three slashes, leaning at the bottom-right cut's 45 degrees.
      -- gauge_fill stretches the bar so the last slash stops one gauge_gap
      -- short of that cut; gauge_length only applies with it off.
      gauge              = true,
      gauge_fill         = true,
      gauge_start        = 60,
      gauge_height       = 12,
      gauge_length       = 72,
      gauge_inset        = 2,
      gauge_stripes      = 3,
      gauge_stripe_width = 10,
      gauge_gap          = 4,

      -- Name plate: the program's name (app id without its reverse-domain
      -- prefix) on a solid bar down the inside of the right line, from the
      -- top to the notch, its bottom end cut along the notch's slope. It
      -- needs title_height plus twice gauge_inset of room on that side,
      -- which is why notch_right_depth is 16.
      title        = true,
      title_height = 12,
      title_font   = "Terminess Nerd Font",
    },
  },

  decoration = {
    -- Square content. hud-borders now leaves top-right and bottom-left at a
    -- clean 90 degrees, and any rounding here would cut those corners of the
    -- window content away, leaving a wallpaper-coloured notch inside the
    -- square frame. The chamfered corners are covered by the plugin's mask.
    rounding = 0,
    rounding_power = 1.0,

    -- Frosted glass, not a see-through window. The surface keeps a sliver of
    -- translucency so the backdrop still lights it, but the blur below is wide
    -- enough that what comes through is a diffuse wash rather than readable
    -- rain. Inactive windows used to be the worst offenders at 0.80.
    active_opacity = 0.94,
    inactive_opacity = 0.93,
    fullscreen_opacity = 1.0,

    blur = {
      enabled = true,
      -- Frosting is mostly these two. size widens the sample radius, passes
      -- spread it further each time; at 8/3 the rain glyphs behind a window
      -- were still legible, and legible backdrop is what stops a surface
      -- reading as glass.
      size = 4,
      passes = 1,
      new_optimizations = true,
      ignore_opacity = true,
      -- The grain in etched glass. Heavy blur on its own comes out as flat
      -- paint; a little noise is what puts a surface back on the pane.
      noise = 0.02,
      -- Sink the wallpaper back so the text keeps its contrast, and pull the
      -- little remaining structure toward the theme's green.
      brightness = 1.2,
      contrast = 1.1,
      vibrancy = 0.6,
      vibrancy_darkness = 0.0,
      -- Dropdowns and context menus are panes of the same glass.
      popups = true,
      popups_ignorealpha = 0.2,
    },

    -- Off: Hyprland's shadow traces the window's rectangle, so it ran
    -- straight past the notches and cuts and outlined them on the focused
    -- window. The other values are kept for turning it back on.
    shadow = {
      enabled = false,
      range = 4,
      render_power = 4,
      color = "rgba(3789991a)",
      color_inactive = "rgba(00080410)",
    },
  },
})

-- The shell's surfaces -- bar, menu, notifications, OSD, the polkit card -- are
-- layer-shell, not windows, so decoration:blur never reaches them. Without
-- these rules they stay plainly see-through while every window around them is
-- glass, which is exactly the mismatch the frosting is meant to remove.
--
-- ignore_alpha is the important half: a layer surface spans its whole anchored
-- rectangle, most of which is fully transparent padding around a small card.
-- Blurring that too would hang a frosted slab across the screen, so anything
-- below 0.2 alpha is left alone and only the card itself frosts.
local glass_layers = table.concat({
  "omarchy-bar",
  "omarchy-menu",
  "omarchy-dock-apps",
  "omarchy-notifications",
  "omarchy-osd",
  "omarchy-polkit",
  "omarchy-reminders",
  "omarchy-clipboard",
  "omarchy-emojis",
  "omarchy-image-selector",
  "omarchy-keyboard-panel",
  "omarchy-network-qr",
}, "|")

hl.layer_rule({ match = { namespace = "^(" .. glass_layers .. ")$" }, blur = true })
hl.layer_rule({ match = { namespace = "^(" .. glass_layers .. ")$" }, ignore_alpha = 0.2 })
-- Bar popouts (audio, network, battery) are popups of the bar surface.
hl.layer_rule({ match = { namespace = "^omarchy-bar$" }, blur_popups = true })

-- The screensaver's digital rain (cycclon.rain) is a layer surface on Top
-- rather than Overlay, so that omarchy-crt keeps passing over it and the rain
-- picks up the same scanlines and vignette as everything else. Top's only
-- other tenant is the bar, and a screensaver that leaves the bar showing is
-- not a screensaver, so `order` has to lift the rain over it.
--
-- Note the sign: on 0.56.2 a *lower* order draws nearer the top of its layer,
-- which is the opposite of the way the option reads. Measured, not assumed --
-- order = 1 left the bar sitting on top of the rain.
--
-- The phosphor glow needs no rule at all: it is a screen shader and receives
-- the finished frame, rain included.
hl.layer_rule({ match = { namespace = "^(omarchy-rain)$" }, order = -1 })

-- The CRT tube shares Overlay with surfaces the shell opens later -- the dock's
-- app grid, notifications -- and a surface mapped after it draws over it,
-- dodging the scanlines. Keep the tube on top of its own layer.
hl.layer_rule({ match = { namespace = "^(omarchy-crt)$" }, order = -10 })

-- A window alone on a workspace is shown as a centred 16:9 panel with 50px
-- above and below, rather than filling the screen, so the frame's outline
-- stays visible. With two or more windows the rule stops matching and the
-- normal gaps and layout take over again.
--
-- w[tv1] matches workspaces with exactly one tiled, visible window. The
-- aspect ratio only ever applies to a lone window, and the tolerance is
-- lowered because Hyprland leaves anything within 10% of the target alone:
-- the 50px gaps already bring a lone window to about 1.94:1, inside that.
hl.workspace_rule({ workspace = "w[tv1]", gaps_out = { top = 50, right = 10, bottom = 50, left = 10 } })

hl.config({
  layout = {
    single_window_aspect_ratio = { 16, 9 },
    single_window_aspect_ratio_tolerance = 0.01,
  },
})

-- Cursors. XCURSOR_THEME picks the White Rabbit pointer set that the extras
-- installer copies to ~/.local/share/icons/WhiteRabbit (without it installed, apps fall
-- back to your usual cursor). no_hardware_cursors draws the pointer in
-- software so it passes through the glow screen shader like everything
-- else, instead of floating on a hardware plane above it; set it back to 2
-- if the pointer ever feels laggy.
hl.env("XCURSOR_THEME", "WhiteRabbit")
hl.config({
  cursor = {
    no_hardware_cursors = 1,
  },
})

-- Omarchy 4.6 puts a titlebar on every floating window (omarchy-hyprland-
-- titlebars, the hyprbars plugin). The HUD frame already carries the program's
-- name, so a bar inside it is a second header: keep it off. Omarchy loads the
-- plugin after this file, so the first config pass skips this; the plugin
-- reloads the config once it is in, and that pass adds the rule.
if hl.plugin and hl.plugin.hyprbars then
  hl.window_rule({ match = { class = ".*" }, ["hyprbars:no_bar"] = true })
end
