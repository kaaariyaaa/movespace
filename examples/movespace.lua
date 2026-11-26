-- movespace example for Hyprland 0.56.1 / 0.57.2 (Lua config)
--
-- Lua plugin values are normal config values: plugin.movespace.<key>.
-- If the values are reported as unknown on the first load, reload the config
-- once after the plugin has been loaded.

hl.plugin.load("/home/USER/.config/hypr/plugins/movespace.so")

hl.config({
    plugin = {
        movespace = {
            follow_keyboard = true,
            follow_scroll   = true,
            follow_gesture  = true,
            follow_ipc      = false,
        },
    },
})
