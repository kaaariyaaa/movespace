#pragma once

// Hyprland moved several internal types between 0.56 and 0.57. The plugin
// hooks those internals directly, so the include paths and a few type names
// have to follow the headers it is built against. CMake selects the branch
// from the pkg-config version of the running Hyprland headers.

#include <hyprland/src/version.h>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/plugins/HookSystem.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/layout/LayoutManager.hpp>
#include <hyprland/src/layout/target/Target.hpp>
#include <hyprland/src/desktop/state/GlobalWindowController.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/managers/SeatManager.hpp>
#include <hyprland/src/config/values/types/BoolValue.hpp>

#if defined(MOVESPACE_HYPRLAND_057)
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>
#include <hyprland/src/keybinds/Manager.hpp>
#include <hyprland/src/keybinds/Registry.hpp>
#include <hyprland/src/keybinds/InputState.hpp>
#else
#include <hyprland/src/desktop/view/Window.hpp>
#include <hyprland/src/desktop/Workspace.hpp>
#include <hyprland/src/managers/KeybindManager.hpp>
#endif

namespace movespace::compat {

#if defined(MOVESPACE_HYPRLAND_057)
    using KeybindManager = Keybinds::CKeybindManager;

    inline KeybindManager* keybindManager() {
        return Keybinds::mgr().get();
    }

    inline bool isSpecialWorkspace(const PHLWORKSPACE& workspace) {
        return workspace && workspace->type() == Workspace::eWorkspaceType::SPECIAL;
    }
#else
    using KeybindManager = ::CKeybindManager;

    inline KeybindManager* keybindManager() {
        return g_pKeybindManager.get();
    }

    inline bool isSpecialWorkspace(const PHLWORKSPACE& workspace) {
        return workspace && workspace->m_isSpecialWorkspace;
    }
#endif

} // namespace movespace::compat
