#include "SwitchContext.hpp"
#include "HyprlandCompat.hpp"

#include <algorithm>
#include <any>
#include <chrono>
#include <cstdint>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <xkbcommon/xkbcommon.h>

using namespace movespace;

// ---------------------------------------------------------------------------
// Plugin state
// ---------------------------------------------------------------------------

namespace {

    HANDLE                           PHANDLE = nullptr;

    SP<Config::Values::CBoolValue>   g_followKeyboard;
    SP<Config::Values::CBoolValue>   g_followScroll;
    SP<Config::Values::CBoolValue>   g_followGesture;
    SP<Config::Values::CBoolValue>   g_followIpc;

    std::vector<CHyprSignalListener> g_listeners;

    // Origin of the input entry point currently on the stack. Empty means the
    // workspace change did not come from one of the hooked input paths.
    CSwitchContext g_context;

    // Set only while CKeybindManager::onKeyEvent is executing. The
    // ensureMouseBindState hook uses it to decide whether ending the drag must
    // be postponed until the keybind has been resolved.
    CKeyboardDragPreserve* g_activeKeyboardPreserve = nullptr;

#if defined(MOVESPACE_HYPRLAND_057)
    // CKeybindManager::onKeyEvent() calls CLayoutManager::endDragTarget() at
    // the start of every key event. The hook below suppresses that specific
    // call while a workspace bind (or a chord that already followed one) must
    // keep the drag.
    bool g_suppressDragEndInKeyEvent = false;
#endif

    // The target that was being dragged when the key event armed the
    // suppression. The hook and the post-event fallback must not touch a
    // different drag that a keybind handler may have started in the meantime.
    SP<Layout::ITarget> g_activeKeyboardPreserveTarget;

    // Physical pointer buttons, tracked because Hyprland clears
    // CInputManager::m_currentlyHeldButtons when a workspace change happens.
    std::set<uint32_t> g_pressedButtons;

    // The button that started the active drag. A workspace change clears
    // Hyprland's private held-button list, so the real release is ignored by
    // CInputManager::onMouseButton() and the plugin has to end the drag itself.
    // Only that button's release ends the drag, not another held button's.
    CDragButtonTracker g_dragButton;

    // Cross-monitor workspace changes need their cursor warp to finish before
    // the drag anchor can be corrected. Re-anchoring is deferred to an idle
    // callback, without ending the drag.
    struct SCrossMonitorFollow {
        SP<Layout::ITarget>       target;
        PHLWORKSPACEREF           workspace;
        Vector2D                  grabOffset;
        bool                      reposition = false;
        UP<SEventLoopDoLaterLock> lock;
    };

    SCrossMonitorFollow g_crossMonitorFollow;

    // Set when a workspace follow successfully preserved the active drag
    // during the current hooked input call. handleKeybinds() clears the drag
    // threshold at the end of scroll/key dispatches; that clear must not run
    // for a drag that is being kept alive.
    bool g_dragFollowedInInputCall = false;

    // Persists across key events for the drag that is currently being kept
    // alive by a keyboard workspace switch. A number key release and the
    // SUPER release must not re-end that drag.
    CKeyboardDragPolicy g_keyboardDragPolicy;

    // -----------------------------------------------------------------------
    // Hook originals
    // -----------------------------------------------------------------------

    using FnOnKeyEvent = bool (*)(compat::KeybindManager*, std::any, SP<IKeyboard>);
#if !defined(MOVESPACE_HYPRLAND_057)
    using FnEnsureMouseBind = bool (*)(compat::KeybindManager*);
#endif
    using FnMouseWheel      = void (*)(CInputManager*, IPointer::SAxisEvent, SP<IPointer>);
    using FnSwipeBegin      = void (*)(CInputManager*, IPointer::SSwipeBeginEvent);
    using FnSwipeUpdate     = void (*)(CInputManager*, IPointer::SSwipeUpdateEvent);
    using FnSwipeEnd        = void (*)(CInputManager*, IPointer::SSwipeEndEvent);
    using FnMoveMouse       = void (*)(Layout::CLayoutManager*, const Vector2D&);
    using FnResetThreshold  = void (*)(Layout::Supplementary::CDragStateController*);
    using FnBeginDrag       = void (*)(Layout::CLayoutManager*, SP<Layout::ITarget>, eMouseBindMode, std::optional<Layout::eRectCorner>, bool);
#if defined(MOVESPACE_HYPRLAND_057)
    using FnEndDragTarget   = bool (*)(Layout::CLayoutManager*);
#endif

    CFunctionHook*    g_hookKeyEvent       = nullptr;
#if !defined(MOVESPACE_HYPRLAND_057)
    CFunctionHook*    g_hookEnsureMouse    = nullptr;
#endif
    CFunctionHook*    g_hookMouseWheel     = nullptr;
    CFunctionHook*    g_hookSwipeBegin     = nullptr;
    CFunctionHook*    g_hookSwipeUpdate    = nullptr;
    CFunctionHook*    g_hookSwipeEnd       = nullptr;
    CFunctionHook*    g_hookMoveMouse      = nullptr;
    CFunctionHook*    g_hookResetThreshold = nullptr;
    CFunctionHook*    g_hookBeginDrag      = nullptr;

    FnOnKeyEvent      g_origOnKeyEvent = nullptr;
#if !defined(MOVESPACE_HYPRLAND_057)
    FnEnsureMouseBind g_origEnsureMouseBind = nullptr;
#endif
    FnMouseWheel      g_origMouseWheel      = nullptr;
    FnSwipeBegin      g_origSwipeBegin      = nullptr;
    FnSwipeUpdate     g_origSwipeUpdate     = nullptr;
    FnSwipeEnd        g_origSwipeEnd        = nullptr;
    FnMoveMouse       g_origMoveMouse       = nullptr;
    FnResetThreshold  g_origResetThreshold  = nullptr;
    FnBeginDrag       g_origBeginDrag       = nullptr;
#if defined(MOVESPACE_HYPRLAND_057)
    CFunctionHook*    g_hookEndDrag         = nullptr;
    FnEndDragTarget   g_origEndDragTarget   = nullptr;
#endif

    // -----------------------------------------------------------------------
    // Small helpers
    // -----------------------------------------------------------------------

    uint32_t currentDragButton() {
        const auto STARTED = g_dragButton.startedButton();
        if (STARTED != 0 && g_pressedButtons.contains(STARTED))
            return STARTED;

        return g_pressedButtons.empty() ? 0 : *g_pressedButtons.begin();
    }

    // CMonitor::changeWorkspace() calls CInputManager::releaseAllMouseButtons()
    // before workspace.active is emitted. The drag controller is not ended, so
    // from this point on the physical release has to be handled by the plugin,
    // even when the workspace change is not followed.
    void markCurrentDragForRelease() {
        if (!g_dragButton.managed())
            g_dragButton.manage(currentDragButton());
    }

    bool follows(ESwitchOrigin origin) {
        switch (origin) {
            case ESwitchOrigin::KEYBOARD: return g_followKeyboard && g_followKeyboard->value();
            case ESwitchOrigin::SCROLL: return g_followScroll && g_followScroll->value();
            case ESwitchOrigin::GESTURE: return g_followGesture && g_followGesture->value();
            case ESwitchOrigin::IPC: return g_followIpc && g_followIpc->value();
            default: return false;
        }
    }

    bool moveToWorkspace(const SP<Layout::ITarget>& target, const PHLWORKSPACE& workspace) {
        if (!target || !workspace || compat::isSpecialWorkspace(workspace))
            return false;

        const auto WINDOW = target->window();
        if (!Desktop::View::validMapped(WINDOW) || WINDOW->m_workspace == workspace)
            return false;

        Desktop::globalWindowController()->moveWindowToWorkspace(WINDOW, workspace);
        return WINDOW->m_workspace == workspace;
    }

    // -----------------------------------------------------------------------
    // Keyboard keybind matching
    //
    // Hyprland ends an active drag before the keybind that is about to fire is
    // resolved. Inspect the bind state and check whether the current key can
    // dispatch a workspace bind. This only arms the suppression; if no
    // workspace change actually follows, the wrapper restores the standard drag
    // end. 0.56 uses the legacy SKeybind list, 0.57 uses Keybinds::CRegistry.
    // -----------------------------------------------------------------------

#if defined(MOVESPACE_HYPRLAND_057)

    std::optional<Input::eKeyboardModifiers> modifierFromKeysym(xkb_keysym_t sym) {
        switch (sym) {
            case XKB_KEY_Super_L:
            case XKB_KEY_Super_R: return Input::HL_MODIFIER_META;
            case XKB_KEY_Alt_L:
            case XKB_KEY_Alt_R: return Input::HL_MODIFIER_ALT;
            case XKB_KEY_Control_L:
            case XKB_KEY_Control_R: return Input::HL_MODIFIER_CTRL;
            case XKB_KEY_Shift_L:
            case XKB_KEY_Shift_R: return Input::HL_MODIFIER_SHIFT;
            case XKB_KEY_Caps_Lock: return Input::HL_MODIFIER_CAPS;
            case XKB_KEY_Num_Lock: return Input::HL_MODIFIER_MOD2;
            default: return std::nullopt;
        }
    }

    std::optional<Keybinds::SResolvedKey> resolvedKeyFromEvent(const IKeyboard::SKeyEvent& event, const SP<IKeyboard>& keyboard) {
        const auto KEYCODE = sc<xkb_keycode_t>(event.keycode + 8);

        if (!keyboard)
            return Keybinds::SResolvedKey{.code = KEYCODE};

        for (auto* state : {keyboard->m_xkbState, keyboard->m_xkbSymState, keyboard->m_xkbStaticState}) {
            if (!state)
                continue;

            const auto SYM = xkb_state_key_get_one_sym(state, KEYCODE);
            if (SYM == XKB_KEY_NoSymbol)
                continue;

            return Keybinds::SResolvedKey{.sym = SYM, .code = KEYCODE, .modifier = modifierFromKeysym(SYM)};
        }

        return Keybinds::SResolvedKey{.code = KEYCODE};
    }

    std::optional<Input::eKeyboardModifiers> modifierForKey(const SP<IKeyboard>& keyboard, xkb_keycode_t keycode) {
        if (!keyboard)
            return std::nullopt;

        for (auto* state : {keyboard->m_xkbState, keyboard->m_xkbSymState, keyboard->m_xkbStaticState}) {
            if (!state)
                continue;

            const auto SYM = xkb_state_key_get_one_sym(state, keycode);
            if (SYM == XKB_KEY_NoSymbol)
                continue;

            if (const auto MODIFIER = modifierFromKeysym(SYM))
                return MODIFIER;
        }

        return std::nullopt;
    }

    bool workspaceBindMatches(const Keybinds::PBind& bind, const Keybinds::SBindEventContext& context, bool release, bool& deferred) {
        if (!bind || !bind->enabled() || bind->metadata().handler != "workspace")
            return false;

        if (bind->hasFlag(Keybinds::BIND_FLAG_MOUSE))
            return false;

        if (bind->hasFlag(Keybinds::BIND_FLAG_RELEASE) != release)
            return false;

        if (bind->matches(context) != Keybinds::BIND_MATCH_FULL)
            return false;

        deferred = bind->hasFlag(Keybinds::BIND_FLAG_LONG_PRESS);
        return true;
    }

    // True when the pressed modifier is part of at least one enabled workspace
    // bind. Such a modifier is a chord prefix: pressing it while dragging must
    // not end the drag before the workspace key arrives.
    bool modifierUsedByWorkspaceBind(const SP<IKeyboard>& keyboard, xkb_keycode_t keycode) {
        const auto MODIFIER = modifierForKey(keyboard, keycode);
        if (!MODIFIER)
            return false;

        const auto* MANAGER = compat::keybindManager();
        if (!MANAGER)
            return false;

        const auto MASK   = sc<uint32_t>(*MODIFIER);
        const auto SUBMAP = std::string{MANAGER->currentSubmap()};

        for (const auto& BIND : MANAGER->registry().binds()) {
            if (!BIND || !BIND->enabled() || BIND->metadata().handler != "workspace" || BIND->hasFlag(Keybinds::BIND_FLAG_MOUSE))
                continue;

            const bool UNIVERSAL = BIND->hasFlag(Keybinds::BIND_FLAG_SUBMAP_UNIVERSAL);
            if (!UNIVERSAL && BIND->metadata().submap != SUBMAP)
                continue;

            if (sc<uint32_t>(BIND->modifierMask()) & MASK)
                return true;
        }

        return false;
    }

    bool isModifierKey(const SP<IKeyboard>& keyboard, xkb_keycode_t keycode) {
        return modifierForKey(keyboard, keycode).has_value();
    }

    std::vector<uint32_t> pressedKeycodes() {
        std::vector<uint32_t> pressed;

        const auto* MANAGER = compat::keybindManager();
        if (!MANAGER)
            return pressed;

        for (const auto& INPUT : MANAGER->inputState().pressed()) {
            if (INPUT.key.code != 0)
                pressed.push_back(INPUT.key.code);
        }

        return pressed;
    }

    EWorkspaceBindMatch matchFollowedWorkspaceBind(const IKeyboard::SKeyEvent& event, const SP<IKeyboard>& keyboard) {
        if (!follows(ESwitchOrigin::KEYBOARD))
            return EWorkspaceBindMatch::NONE;

        const auto* MANAGER = compat::keybindManager();
        if (!MANAGER || !g_pInputManager || !g_layoutManager)
            return EWorkspaceBindMatch::NONE;

        const auto& DRAG = g_layoutManager->dragController();
        if (!DRAG || !DRAG->target() || DRAG->mode() != MBIND_MOVE)
            return EWorkspaceBindMatch::NONE;

        if (!Desktop::View::validMapped(DRAG->target()->window()))
            return EWorkspaceBindMatch::NONE;

        const auto KEY = resolvedKeyFromEvent(event, keyboard);
        if (!KEY)
            return EWorkspaceBindMatch::NONE;

        std::vector<Keybinds::SResolvedKey> held;
        for (const auto& INPUT : MANAGER->inputState().heldKeys())
            held.push_back(INPUT);

        const auto MODS = g_pInputManager->getModsFromAllKBs();

        if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
            const Keybinds::SPressedInput* PRESSED = nullptr;
            for (const auto& INPUT : MANAGER->inputState().pressed()) {
                if (INPUT.key.code == KEY->code && INPUT.device.lock() == keyboard) {
                    PRESSED = &INPUT;
                    break;
                }
            }

            if (!PRESSED)
                return EWorkspaceBindMatch::NONE;

            const auto CONTEXT = Keybinds::SBindEventContext{
                .heldKeys         = held,
                .trigger          = PRESSED->key,
                .modifiersNow     = MODS,
                .modifiersAtPress = PRESSED->modifiersAtPress,
                .pressed          = false,
                .device           = keyboard,
                .submap           = PRESSED->submapAtPress,
            };

            for (const auto& BIND : MANAGER->registry().binds()) {
                bool deferred = false;
                if (workspaceBindMatches(BIND, CONTEXT, true, deferred))
                    return EWorkspaceBindMatch::IMMEDIATE;
            }

            return EWorkspaceBindMatch::NONE;
        }

        held.push_back(*KEY);

        const auto CONTEXT = Keybinds::SBindEventContext{
            .heldKeys         = held,
            .trigger          = KEY,
            .modifiersNow     = MODS,
            .modifiersAtPress = MODS,
            .pressed          = true,
            .device           = keyboard,
            .submap           = std::string{MANAGER->currentSubmap()},
        };

        bool deferred = false;
        for (const auto& BIND : MANAGER->registry().binds()) {
            bool isDeferred = false;
            if (!workspaceBindMatches(BIND, CONTEXT, false, isDeferred))
                continue;

            if (!isDeferred)
                return EWorkspaceBindMatch::IMMEDIATE;

            deferred = true;
        }

        return deferred ? EWorkspaceBindMatch::DEFERRED : EWorkspaceBindMatch::NONE;
    }

    // Repeat/long-press workspace binds dispatch from an event-loop timer, not
    // from inside onKeyEvent. While such a bind is physically held, the key is
    // still the processing path for the workspace change.
    bool asyncKeyboardWorkspaceBindHeld() {
        const auto* MANAGER = compat::keybindManager();
        if (!MANAGER)
            return false;

        std::vector<Keybinds::SResolvedKey> held;
        for (const auto& INPUT : MANAGER->inputState().heldKeys())
            held.push_back(INPUT);

        for (const auto& INPUT : MANAGER->inputState().pressed()) {
            if (INPUT.key.code == 0 || INPUT.key.event)
                continue;

            const auto CONTEXT = Keybinds::SBindEventContext{
                .heldKeys         = held,
                .trigger          = INPUT.key,
                .modifiersNow     = g_pInputManager ? g_pInputManager->getModsFromAllKBs() : Input::HL_MODIFIER_NONE,
                .modifiersAtPress = INPUT.modifiersAtPress,
                .pressed          = true,
                .device           = INPUT.device.lock(),
                .submap           = INPUT.submapAtPress,
            };

            for (const auto& BIND : MANAGER->registry().binds()) {
                if (!BIND || !BIND->enabled() || BIND->metadata().handler != "workspace" || BIND->hasFlag(Keybinds::BIND_FLAG_MOUSE))
                    continue;
                if (!BIND->hasFlag(Keybinds::BIND_FLAG_REPEAT) && !BIND->hasFlag(Keybinds::BIND_FLAG_LONG_PRESS))
                    continue;
                if (BIND->isFullyHeld(CONTEXT))
                    return true;
            }
        }

        return false;
    }

#else

    bool keysymMatches(const SP<IKeyboard>& keyboard, xkb_keycode_t keycode, xkb_keysym_t wanted) {
        if (!keyboard || wanted == XKB_KEY_NoSymbol)
            return false;

        for (auto* state : {keyboard->m_xkbState, keyboard->m_xkbSymState, keyboard->m_xkbStaticState}) {
            if (state && xkb_state_key_get_one_sym(state, keycode) == wanted)
                return true;
        }

        return false;
    }

    bool keyMatchesBind(const SP<SKeybind>& bind, const SP<IKeyboard>& keyboard, xkb_keycode_t keycode, xkb_keysym_t keysym) {
        if (!bind->sMkKeys.empty()) {
            const auto& BACK = bind->sMkKeys.back();
            if (BACK.second != 0 && keycode == BACK.second)
                return true;
            if (BACK.first == 0)
                return false;
            if (keysym != XKB_KEY_NoSymbol && keysym == BACK.first)
                return true;
            return keysymMatches(keyboard, keycode, BACK.first);
        }

        if (bind->keycode != 0)
            return keycode == bind->keycode;

        if (!bind->key.empty()) {
            auto wanted = xkb_keysym_from_name(bind->key.c_str(), XKB_KEYSYM_CASE_INSENSITIVE);
            if (wanted == XKB_KEY_NoSymbol)
                wanted = xkb_keysym_from_name(bind->key.c_str(), XKB_KEYSYM_NO_FLAGS);
            if (wanted == XKB_KEY_NoSymbol)
                return false;
            if (keysym != XKB_KEY_NoSymbol && keysym == wanted)
                return true;
            return keysymMatches(keyboard, keycode, wanted);
        }

        return bind->catchAll;
    }

    bool bindMatches(const SP<SKeybind>& bind, const SP<IKeyboard>& keyboard, xkb_keycode_t keycode, xkb_keysym_t keysym, uint32_t modmask, const SSubmap& submap, bool release) {
        if (!bind || !bind->enabled || bind->mouse || bind->shadowed)
            return false;

        if (bind->handler != "workspace")
            return false;

        if (bind->release != release)
            return false;

        if (bind->submap.name != submap.name && !bind->submapUniversal)
            return false;

        if (!bind->ignoreMods && bind->modmask != modmask)
            return false;

        return keyMatchesBind(bind, keyboard, keycode, keysym);
    }

    const SPressedKeyWithMods* pressedKeyFor(xkb_keycode_t keycode) {
        if (!compat::keybindManager())
            return nullptr;

        for (const auto& KEY : compat::keybindManager()->m_pressedKeys) {
            if (KEY.keycode == keycode)
                return &KEY;
        }

        return nullptr;
    }

    // True when the pressed modifier is part of at least one enabled workspace
    // bind. Such a modifier is a chord prefix: pressing it while dragging must
    // not end the drag before the workspace key arrives.
    bool modifierUsedByWorkspaceBind(const SP<IKeyboard>& keyboard, xkb_keycode_t keycode) {
        if (!compat::keybindManager())
            return false;

        const auto MODIFIER = compat::keybindManager()->keycodeToModifier(keycode);
        if (MODIFIER == 0)
            return false;

        const auto SUBMAP = compat::keybindManager()->getCurrentSubmap();

        for (const auto& BIND : compat::keybindManager()->m_keybinds) {
            if (!BIND || !BIND->enabled || BIND->mouse || BIND->shadowed || BIND->handler != "workspace" || BIND->ignoreMods)
                continue;
            if (BIND->submap.name != SUBMAP.name && !BIND->submapUniversal)
                continue;
            if (BIND->modmask & MODIFIER)
                return true;
        }

        return false;
    }

    bool isModifierKey(const SP<IKeyboard>& keyboard, xkb_keycode_t keycode) {
        return compat::keybindManager() && compat::keybindManager()->keycodeToModifier(keycode) != 0;
    }

    std::vector<uint32_t> pressedKeycodes() {
        std::vector<uint32_t> pressed;

        if (!compat::keybindManager())
            return pressed;

        for (const auto& KEY : compat::keybindManager()->m_pressedKeys) {
            if (KEY.keycode != 0)
                pressed.push_back(KEY.keycode);
        }

        return pressed;
    }

    EWorkspaceBindMatch matchFollowedWorkspaceBind(const IKeyboard::SKeyEvent& event, const SP<IKeyboard>& keyboard) {
        if (!follows(ESwitchOrigin::KEYBOARD))
            return EWorkspaceBindMatch::NONE;

        if (!compat::keybindManager() || !g_pInputManager || !g_layoutManager)
            return EWorkspaceBindMatch::NONE;

        const auto& DRAG = g_layoutManager->dragController();
        if (!DRAG || !DRAG->target() || DRAG->mode() != MBIND_MOVE)
            return EWorkspaceBindMatch::NONE;

        if (!Desktop::View::validMapped(DRAG->target()->window()))
            return EWorkspaceBindMatch::NONE;

        const auto KEYCODE = sc<xkb_keycode_t>(event.keycode + 8);

        if (event.state == WL_KEYBOARD_KEY_STATE_RELEASED) {
            // A release bind fires on release, but the modifier and submap
            // state at press time is what Hyprland matches against.
            const auto* PRESSED = pressedKeyFor(KEYCODE);
            if (!PRESSED)
                return EWorkspaceBindMatch::NONE;

            for (const auto& BIND : compat::keybindManager()->m_keybinds) {
                if (bindMatches(BIND, keyboard, KEYCODE, PRESSED->keysym, PRESSED->modmaskAtPressTime, PRESSED->submapAtPress, true))
                    return EWorkspaceBindMatch::IMMEDIATE;
            }

            return EWorkspaceBindMatch::NONE;
        }

        const auto MODS   = g_pInputManager->getModsFromAllKBs();
        const auto SUBMAP = compat::keybindManager()->getCurrentSubmap();

        bool       deferred = false;
        for (const auto& BIND : compat::keybindManager()->m_keybinds) {
            if (!bindMatches(BIND, keyboard, KEYCODE, XKB_KEY_NoSymbol, MODS, SUBMAP, false))
                continue;

            // longPress binds do not dispatch from this event. Their dispatcher
            // runs from m_longPressTimer while the key is still held.
            if (!BIND->longPress)
                return EWorkspaceBindMatch::IMMEDIATE;

            deferred = true;
        }

        return deferred ? EWorkspaceBindMatch::DEFERRED : EWorkspaceBindMatch::NONE;
    }

    // Repeat/long-press workspace binds dispatch from an event-loop timer, not
    // from inside onKeyEvent. While such a bind is physically held, the key is
    // still the processing path for the workspace change.
    bool asyncKeyboardWorkspaceBindHeld() {
        if (!compat::keybindManager())
            return false;

        for (const auto& KEY : compat::keybindManager()->m_pressedKeys) {
            if (KEY.keycode == 0 || KEY.keyName.starts_with("mouse:"))
                continue;

            for (const auto& BIND : compat::keybindManager()->m_keybinds) {
                if (!BIND || !BIND->enabled || BIND->mouse || BIND->handler != "workspace")
                    continue;
                if (!BIND->repeat && !BIND->longPress)
                    continue;
                if (BIND->submap.name != KEY.submapAtPress.name && !BIND->submapUniversal)
                    continue;
                if (!BIND->ignoreMods && BIND->modmask != KEY.modmaskAtPressTime)
                    continue;

                const auto KEYBOARD = g_pSeatManager ? g_pSeatManager->m_keyboard.lock() : nullptr;
                if (keyMatchesBind(BIND, KEYBOARD, KEY.keycode, KEY.keysym))
                    return true;
            }
        }

        return false;
    }

#endif

    ESwitchOrigin currentOrigin() {
        const auto ORIGIN = g_context.active();
        if (ORIGIN == ESwitchOrigin::IPC && asyncKeyboardWorkspaceBindHeld())
            return ESwitchOrigin::KEYBOARD;

        return ORIGIN;
    }

    // -----------------------------------------------------------------------
    // Cross-monitor drag anchor correction
    // -----------------------------------------------------------------------

    void scheduleCrossMonitorFollow(const SP<Layout::ITarget>& target, const PHLWORKSPACE& workspace, const Vector2D& grabOffset, bool reposition) {
        if (!target || !workspace || !g_pEventLoopManager)
            return;

        g_crossMonitorFollow.target     = target;
        g_crossMonitorFollow.workspace  = workspace;
        g_crossMonitorFollow.grabOffset = grabOffset;
        g_crossMonitorFollow.reposition = reposition;

        // A newer cross-monitor switch replaces the pending correction.
        g_crossMonitorFollow.lock.reset();
        g_crossMonitorFollow.lock = g_pEventLoopManager->doLaterLock([] {
            const auto TARGET     = g_crossMonitorFollow.target;
            const auto WORKSPACE  = g_crossMonitorFollow.workspace.lock();
            const auto OFFSET     = g_crossMonitorFollow.grabOffset;
            const bool REPOSITION = g_crossMonitorFollow.reposition;

            g_crossMonitorFollow.target.reset();
            g_crossMonitorFollow.workspace.reset();
            g_crossMonitorFollow.grabOffset = {};
            g_crossMonitorFollow.reposition = false;
            g_crossMonitorFollow.lock.reset();

            if (!TARGET || !WORKSPACE || compat::isSpecialWorkspace(WORKSPACE))
                return;

            if (!Desktop::View::validMapped(TARGET->window()))
                return;

            if (TARGET->workspace() != WORKSPACE)
                return;

            const auto MONITOR = WORKSPACE->m_monitor.lock();
            if (!MONITOR || MONITOR->m_activeWorkspace != WORKSPACE)
                return;

            const auto& DRAG = g_layoutManager->dragController();
            if (!DRAG || DRAG->target() != TARGET || DRAG->mode() != MBIND_MOVE)
                return;

            if (!g_dragButton.managed() || !g_pressedButtons.contains(g_dragButton.managedButton()))
                return;

            if (REPOSITION && g_pInputManager) {
                // changeWorkspace() preserves the window's monitor-relative
                // position and then warps the cursor. Reapply the original
                // grab offset relative to the new cursor position so the
                // drag's existing anchor stays valid on the new monitor.
                const auto POS = TARGET->position();
                TARGET->setPositionGlobal(CBox{g_pInputManager->getMouseCoordsInternal() + OFFSET, POS.size()});
                TARGET->warpPositionSize();
                TARGET->damageEntire();
            }

            // The workspace action may focus the new workspace's last window
            // after workspace.active has fired. Keep the dragged window focused
            // once that action (and its cursor warp) has finished.
            Desktop::focusState()->fullWindowFocus(TARGET->window(), Desktop::FOCUS_REASON_DESKTOP_STATE_CHANGE);
        });
    }

    // -----------------------------------------------------------------------
    // Input hooks
    // -----------------------------------------------------------------------

    bool hookOnKeyEvent(compat::KeybindManager* self, std::any event, SP<IKeyboard> keyboard) {
        const auto            SCOPE             = g_context.enter(ESwitchOrigin::KEYBOARD);
        const bool            PREVIOUS_FOLLOWED = std::exchange(g_dragFollowedInInputCall, false);

        CKeyboardDragPreserve PRESERVE;
        SP<Layout::ITarget>   PRESERVE_TARGET;

        const auto*           KEYEVENT = std::any_cast<IKeyboard::SKeyEvent>(&event);
        if (KEYEVENT) {
            const auto& DRAG        = g_layoutManager->dragController();
            const bool  DRAG_ACTIVE = DRAG && DRAG->target() && DRAG->mode() == MBIND_MOVE && Desktop::View::validMapped(DRAG->target()->window());

            if (DRAG_ACTIVE) {
                const auto KEYCODE         = sc<xkb_keycode_t>(KEYEVENT->keycode + 8);
                const bool PRESSED         = KEYEVENT->state == WL_KEYBOARD_KEY_STATE_PRESSED;
                const bool IS_MODIFIER     = isModifierKey(keyboard, KEYCODE);
                const bool MODIFIER_PREFIX = IS_MODIFIER && modifierUsedByWorkspaceBind(keyboard, KEYCODE);
                const auto WORKSPACE_BIND  = matchFollowedWorkspaceBind(*KEYEVENT, keyboard);

                const auto ACTION = g_keyboardDragPolicy.onKeyEvent(true, follows(ESwitchOrigin::KEYBOARD), PRESSED, IS_MODIFIER, MODIFIER_PREFIX, WORKSPACE_BIND, KEYCODE);

                if (ACTION != EKeyboardDragAction::STANDARD) {
                    // A modifier prefix and the releases of an already followed
                    // chord must keep the drag even though no workspace change
                    // happens in this event. Only a workspace-bind event has to
                    // restore the standard end when the switch does not follow.
                    PRESERVE.arm(ACTION == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW);
                    PRESERVE_TARGET = DRAG->target();
                }
            } else {
                g_keyboardDragPolicy.reset();
            }
        }

        auto        PREVIOUS_TARGET    = std::exchange(g_activeKeyboardPreserveTarget, PRESERVE_TARGET);
        auto* const PREVIOUS           = std::exchange(g_activeKeyboardPreserve, &PRESERVE);
#if defined(MOVESPACE_HYPRLAND_057)
        const bool PREVIOUS_SUPPRESS = std::exchange(g_suppressDragEndInKeyEvent, PRESERVE.armed());
#endif
        const bool RESULT = g_origOnKeyEvent(self, std::move(event), std::move(keyboard));
#if defined(MOVESPACE_HYPRLAND_057)
        g_suppressDragEndInKeyEvent = PREVIOUS_SUPPRESS;
#endif
        g_activeKeyboardPreserve       = PREVIOUS;
        g_activeKeyboardPreserveTarget = PREVIOUS_TARGET;

        if (PRESERVE.shouldRestoreDragEnd()) {
            // The key did not dispatch a workspace change (bad target, same
            // workspace, bind conditions changed, ...). Restore the standard
            // behaviour: the drag ends as part of this key event.
            const auto& DRAG = g_layoutManager->dragController();
            if (DRAG && DRAG->target() && DRAG->target() == PRESERVE_TARGET && DRAG->mode() == MBIND_MOVE) {
                g_keyboardDragPolicy.reset();
                g_dragButton.reset();
#if defined(MOVESPACE_HYPRLAND_057)
                if (g_origEndDragTarget)
                    g_origEndDragTarget(g_layoutManager.get());
                else
                    g_layoutManager->endDragTarget();
#else
                g_layoutManager->endDragTarget();
#endif
            }
        }

        g_dragFollowedInInputCall = PREVIOUS_FOLLOWED;

        return RESULT;
    }

#if defined(MOVESPACE_HYPRLAND_057)
    bool hookEndDragTarget(Layout::CLayoutManager* self) {
        if (g_suppressDragEndInKeyEvent && g_activeKeyboardPreserve && g_activeKeyboardPreserve->armed()) {
            const auto& DRAG = g_layoutManager->dragController();
            if (DRAG && DRAG->target() == g_activeKeyboardPreserveTarget && DRAG->mode() == MBIND_MOVE && Desktop::View::validMapped(DRAG->target()->window())) {
                g_activeKeyboardPreserve->markSuppressed();
                return false;
            }
        }

        return g_origEndDragTarget(self);
    }
#else
    bool hookEnsureMouseBindState(compat::KeybindManager* self) {
        if (g_activeKeyboardPreserve && g_activeKeyboardPreserve->armed()) {
            const auto& DRAG = g_layoutManager->dragController();
            if (DRAG && DRAG->target() == g_activeKeyboardPreserveTarget && DRAG->mode() == MBIND_MOVE && Desktop::View::validMapped(DRAG->target()->window())) {
                g_activeKeyboardPreserve->markSuppressed();
                return true;
            }
        }

        return g_origEnsureMouseBind(self);
    }
#endif

    void hookMouseWheel(CInputManager* self, IPointer::SAxisEvent event, SP<IPointer> pointer) {
        const auto SCOPE             = g_context.enter(ESwitchOrigin::SCROLL);
        const bool PREVIOUS_FOLLOWED = std::exchange(g_dragFollowedInInputCall, false);

        g_origMouseWheel(self, std::move(event), std::move(pointer));

        g_dragFollowedInInputCall = PREVIOUS_FOLLOWED;
    }

    void hookMoveMouse(Layout::CLayoutManager* self, const Vector2D& position) {
        // A cross-monitor follow is waiting for changeWorkspace() to finish
        // its cursor warp. Hyprland may call simulateMouseMovement() before
        // that; using the still-old drag anchor then would make the window
        // jump. Skip drag updates until the idle correction re-anchors it.
        if (g_crossMonitorFollow.target) {
            const auto& DRAG = g_layoutManager->dragController();
            if (DRAG && DRAG->target() == g_crossMonitorFollow.target)
                return;
        }

        g_origMoveMouse(self, position);
    }

    void hookBeginDragTarget(Layout::CLayoutManager* self, SP<Layout::ITarget> target, eMouseBindMode mode, std::optional<Layout::eRectCorner> forcedEdge,
                             bool exclusiveDeviceGrab) {
        // A new drag is a new lifetime. Do not leak the chord, the release
        // button or a pending cross-monitor correction from the previous drag.
        g_dragButton.begin();
        g_keyboardDragPolicy.reset();

        g_crossMonitorFollow.lock.reset();
        g_crossMonitorFollow.target.reset();
        g_crossMonitorFollow.workspace.reset();
        g_crossMonitorFollow.grabOffset = {};
        g_crossMonitorFollow.reposition = false;

        g_origBeginDrag(self, std::move(target), mode, forcedEdge, exclusiveDeviceGrab);
    }

    void hookResetDragThreshold(Layout::Supplementary::CDragStateController* self) {
        // handleKeybinds() always clears the drag threshold after running a
        // bind. When a keyboard workspace bind kept the drag alive, clearing
        // it would make the next mouse move re-run updateDragWindow() and
        // lose the tiled-drag state. Keep the threshold for this drag.
        // A persistent keyboard preserve suppresses the standard drag end for
        // this event. Clearing the drag threshold here would make the next
        // mouse move re-run the drag setup even though the drag is still alive.
        if (g_layoutManager && self == g_layoutManager->dragController().get() &&
            (g_dragFollowedInInputCall || (g_activeKeyboardPreserve && g_activeKeyboardPreserve->suppressed())))
            return;

        g_origResetThreshold(self);
    }

    void hookSwipeBegin(CInputManager* self, IPointer::SSwipeBeginEvent event) {
        const auto SCOPE             = g_context.enter(ESwitchOrigin::GESTURE);
        const bool PREVIOUS_FOLLOWED = std::exchange(g_dragFollowedInInputCall, false);

        g_origSwipeBegin(self, std::move(event));

        g_dragFollowedInInputCall = PREVIOUS_FOLLOWED;
    }

    void hookSwipeUpdate(CInputManager* self, IPointer::SSwipeUpdateEvent event) {
        const auto SCOPE             = g_context.enter(ESwitchOrigin::GESTURE);
        const bool PREVIOUS_FOLLOWED = std::exchange(g_dragFollowedInInputCall, false);

        g_origSwipeUpdate(self, std::move(event));

        g_dragFollowedInInputCall = PREVIOUS_FOLLOWED;
    }

    void hookSwipeEnd(CInputManager* self, IPointer::SSwipeEndEvent event) {
        const auto SCOPE             = g_context.enter(ESwitchOrigin::GESTURE);
        const bool PREVIOUS_FOLLOWED = std::exchange(g_dragFollowedInInputCall, false);

        g_origSwipeEnd(self, std::move(event));

        g_dragFollowedInInputCall = PREVIOUS_FOLLOWED;
    }

    // -----------------------------------------------------------------------
    // Event listeners
    // -----------------------------------------------------------------------

    void onPointerButton(const IPointer::SButtonEvent& event, Event::SCallbackInfo&) {
        if (event.state == WL_POINTER_BUTTON_STATE_PRESSED) {
            const auto& DRAG = g_layoutManager->dragController();
            g_dragButton.press(DRAG && DRAG->target(), event.button);

            if (!DRAG || !DRAG->target())
                g_keyboardDragPolicy.reset();

            g_pressedButtons.insert(event.button);
            return;
        }

        // A workspace change calls CInputManager::releaseAllMouseButtons(),
        // which clears Hyprland's held-button list without ending the drag. When
        // the real release arrives, CInputManager::onMouseButton returns early
        // because the button is no longer in that list, so the drag would stay
        // active. End it here for the button that started the drag, using the
        // same CDragStateController::dragEnd() path a normal release uses.
        // Releasing another held button must not end the drag.
        const bool  MANAGED = g_dragButton.release(event.button);
        const auto& DRAG    = g_layoutManager->dragController();

        if (MANAGED && DRAG && DRAG->target()) {
            if (DRAG->mode() == MBIND_MOVE)
                g_keyboardDragPolicy.reset();

            g_layoutManager->endDragTarget();
        }

        g_pressedButtons.erase(event.button);
    }

    void onWorkspaceActive(const PHLWORKSPACE& workspace) {
        if (!workspace || compat::isSpecialWorkspace(workspace))
            return;

        const auto& DRAG = g_layoutManager->dragController();
        if (!DRAG || !DRAG->target())
            return;

        const auto TARGET = DRAG->target();
        const auto WINDOW = TARGET->window();
        if (!Desktop::View::validMapped(WINDOW))
            return;

        // changeWorkspace() has already called releaseAllMouseButtons() for this
        // external workspace change, whether the plugin follows it or not. The
        // physical release must end the drag even when follow_* is disabled;
        // otherwise the drag would remain active with Hyprland ignoring it.
        markCurrentDragForRelease();

        const auto ORIGIN = currentOrigin();
        if (!follows(ORIGIN) || DRAG->mode() != MBIND_MOVE)
            return;

        const auto OLD_MONITOR     = WINDOW->m_monitor;
        const auto NEW_MONITOR     = workspace->m_monitor.lock();
        const bool MONITOR_CROSSED = OLD_MONITOR && NEW_MONITOR && OLD_MONITOR != NEW_MONITOR;

        // The drag anchor is stored in global coordinates and is valid on the
        // same monitor. Across monitors the workspace move preserves the
        // monitor-relative position, so the grab offset has to be reapplied
        // after the cursor warp; the drag itself is never ended.
        const auto CURSOR      = g_pInputManager ? g_pInputManager->getMouseCoordsInternal() : Vector2D{};
        const auto POSITION    = TARGET->position();
        const auto GRAB_OFFSET = POSITION.pos() - CURSOR;

        if (!moveToWorkspace(TARGET, workspace))
            return;

        if (ORIGIN == ESwitchOrigin::KEYBOARD) {
            // Keep the keys that formed this switch as the chord whose release
            // must not end the drag. This includes SUPER and the workspace key.
            g_keyboardDragPolicy.recordFollow(pressedKeycodes());

            if (g_activeKeyboardPreserve)
                g_activeKeyboardPreserve->markFollowed();
        }

        if (g_context.depth() > 0)
            g_dragFollowedInInputCall = true;

        if (MONITOR_CROSSED) {
            scheduleCrossMonitorFollow(TARGET, workspace, GRAB_OFFSET, DRAG->dragThresholdReached());
            return;
        }

        // Same monitor: the drag's anchor remains valid. Move the target and
        // keep the existing drag untouched.
        Desktop::focusState()->fullWindowFocus(WINDOW, Desktop::FOCUS_REASON_DESKTOP_STATE_CHANGE);
    }

    // -----------------------------------------------------------------------
    // Hook installation
    // -----------------------------------------------------------------------

    void* findUniqueFunction(const char* name, const char* needle) {
        const auto MATCHES = HyprlandAPI::findFunctionsByName(PHANDLE, name);

        void*      found = nullptr;
        for (const auto& MATCH : MATCHES) {
            if (!MATCH.signature.contains(needle))
                continue;
            if (found)
                return nullptr; // ambiguous symbol
            found = MATCH.address;
        }

        return found;
    }

    bool installHook(const char* name, const char* needle, const void* destination, CFunctionHook** slot) {
        *slot = nullptr;

        void* const SOURCE = findUniqueFunction(name, needle);
        if (!SOURCE)
            return false;

        auto* const HOOK = HyprlandAPI::createFunctionHook(PHANDLE, SOURCE, destination);
        if (!HOOK)
            return false;

        if (!HOOK->hook()) {
            HyprlandAPI::removeFunctionHook(PHANDLE, HOOK);
            return false;
        }

        *slot = HOOK;
        return true;
    }

    void removeHooks() {
        auto remove = [](CFunctionHook*& hook) {
            if (!hook)
                return;
            HyprlandAPI::removeFunctionHook(PHANDLE, hook);
            hook = nullptr;
        };

        remove(g_hookBeginDrag);
        remove(g_hookResetThreshold);
        remove(g_hookMoveMouse);
        remove(g_hookSwipeEnd);
        remove(g_hookSwipeUpdate);
        remove(g_hookSwipeBegin);
        remove(g_hookMouseWheel);
#if defined(MOVESPACE_HYPRLAND_057)
        remove(g_hookEndDrag);
#else
        remove(g_hookEnsureMouse);
#endif
        remove(g_hookKeyEvent);

        g_origOnKeyEvent = nullptr;
#if defined(MOVESPACE_HYPRLAND_057)
        g_origEndDragTarget = nullptr;
#else
        g_origEnsureMouseBind = nullptr;
#endif
        g_origMouseWheel      = nullptr;
        g_origSwipeBegin      = nullptr;
        g_origSwipeUpdate     = nullptr;
        g_origSwipeEnd        = nullptr;
        g_origMoveMouse       = nullptr;
        g_origResetThreshold  = nullptr;
        g_origBeginDrag       = nullptr;
    }

    bool installHooks() {
        if (!installHook("onKeyEvent", "15CKeybindManager10onKeyEvent", reinterpret_cast<const void*>(&hookOnKeyEvent), &g_hookKeyEvent))
            return false;

        g_origOnKeyEvent = reinterpret_cast<FnOnKeyEvent>(g_hookKeyEvent->m_original);

#if defined(MOVESPACE_HYPRLAND_057)
        if (!installHook("endDragTarget", "CLayoutManager13endDragTarget", reinterpret_cast<const void*>(&hookEndDragTarget), &g_hookEndDrag))
            return false;

        g_origEndDragTarget = reinterpret_cast<FnEndDragTarget>(g_hookEndDrag->m_original);
#else
        if (!installHook("ensureMouseBindState", "15CKeybindManager20ensureMouseBindState", reinterpret_cast<const void*>(&hookEnsureMouseBindState), &g_hookEnsureMouse))
            return false;

        g_origEnsureMouseBind = reinterpret_cast<FnEnsureMouseBind>(g_hookEnsureMouse->m_original);
#endif

        if (!installHook("onMouseWheel", "13CInputManager12onMouseWheel", reinterpret_cast<const void*>(&hookMouseWheel), &g_hookMouseWheel))
            return false;

        g_origMouseWheel = reinterpret_cast<FnMouseWheel>(g_hookMouseWheel->m_original);

        if (!installHook("onSwipeBegin", "13CInputManager12onSwipeBegin", reinterpret_cast<const void*>(&hookSwipeBegin), &g_hookSwipeBegin))
            return false;

        g_origSwipeBegin = reinterpret_cast<FnSwipeBegin>(g_hookSwipeBegin->m_original);

        if (!installHook("onSwipeUpdate", "13CInputManager13onSwipeUpdate", reinterpret_cast<const void*>(&hookSwipeUpdate), &g_hookSwipeUpdate))
            return false;

        g_origSwipeUpdate = reinterpret_cast<FnSwipeUpdate>(g_hookSwipeUpdate->m_original);

        if (!installHook("onSwipeEnd", "13CInputManager10onSwipeEnd", reinterpret_cast<const void*>(&hookSwipeEnd), &g_hookSwipeEnd))
            return false;

        g_origSwipeEnd = reinterpret_cast<FnSwipeEnd>(g_hookSwipeEnd->m_original);

        if (!installHook("moveMouse", "14CLayoutManager9moveMouse", reinterpret_cast<const void*>(&hookMoveMouse), &g_hookMoveMouse))
            return false;

        g_origMoveMouse = reinterpret_cast<FnMoveMouse>(g_hookMoveMouse->m_original);

        if (!installHook("beginDragTarget", "14CLayoutManager15beginDragTarget", reinterpret_cast<const void*>(&hookBeginDragTarget), &g_hookBeginDrag))
            return false;

        g_origBeginDrag = reinterpret_cast<FnBeginDrag>(g_hookBeginDrag->m_original);

        if (!installHook("resetDragThresholdReached", "25resetDragThresholdReached", reinterpret_cast<const void*>(&hookResetDragThreshold), &g_hookResetThreshold))
            return false;

        g_origResetThreshold = reinterpret_cast<FnResetThreshold>(g_hookResetThreshold->m_original);

        return true;
    }

} // namespace

// ---------------------------------------------------------------------------
// Plugin entry points
// ---------------------------------------------------------------------------

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;

    const std::string SERVER = __hyprland_api_get_hash();
    const std::string CLIENT = __hyprland_api_get_client_hash();
    if (SERVER != CLIENT)
        throw std::runtime_error("movespace was built for a different Hyprland build (" + CLIENT + ", running " + SERVER + "); rebuild the plugin against this Hyprland");

    auto addBool = [&](const char* name, const char* description, bool defaultValue) -> SP<Config::Values::CBoolValue> {
        auto value = makeShared<Config::Values::CBoolValue>(name, description, defaultValue);
        if (!HyprlandAPI::addConfigValueV2(PHANDLE, value))
            return nullptr;
        return value;
    };

    g_followKeyboard = addBool("plugin:movespace:follow_keyboard", "move the grabbed window when the workspace is changed from the keyboard", true);
    g_followScroll   = addBool("plugin:movespace:follow_scroll", "move the grabbed window when the workspace is changed by mouse wheel", true);
    g_followGesture  = addBool("plugin:movespace:follow_gesture", "move the grabbed window when the workspace is changed by a touchpad swipe", true);
    g_followIpc      = addBool("plugin:movespace:follow_ipc", "move the grabbed window when the workspace is changed over IPC", false);

    if (!g_followKeyboard || !g_followScroll || !g_followGesture || !g_followIpc) {
        g_followKeyboard.reset();
        g_followScroll.reset();
        g_followGesture.reset();
        g_followIpc.reset();
        throw std::runtime_error("movespace failed to register its configuration values");
    }

    // Hooks are all-or-nothing. A partially installed hook set would leave
    // some workspace changes classified incorrectly, so fail the load and
    // remove everything that was already installed.
    if (!installHooks()) {
        removeHooks();
        g_followKeyboard.reset();
        g_followScroll.reset();
        g_followGesture.reset();
        g_followIpc.reset();
        throw std::runtime_error("movespace could not install its input hooks for this Hyprland build");
    }

    g_listeners.emplace_back(Event::bus()->m_events.input.mouse.button.listen(onPointerButton));
    g_listeners.emplace_back(Event::bus()->m_events.workspace.active.listen(onWorkspaceActive));

    return PLUGIN_DESCRIPTION_INFO{
        .name        = "movespace",
        .description = "Keeps a window grabbed across workspace changes",
        .author      = "movespace contributors",
        .version     = MOVESPACE_VERSION,
    };
}

APICALL EXPORT void PLUGIN_EXIT() {
    // Event callbacks, idle callbacks and function hooks all point into this
    // shared object. Drop them before Hyprland dlcloses it.
    g_listeners.clear();

    // If a workspace change already made Hyprland forget the held buttons, the
    // drag can no longer be finished by Hyprland's normal release path. Drop it
    // while the code that knows about it is still loaded instead of leaving a
    // permanently grabbed window behind.
    if (g_dragButton.managed() && g_layoutManager) {
        const auto& DRAG = g_layoutManager->dragController();
        if (DRAG && DRAG->target())
            g_layoutManager->endDragTarget();
    }

    removeHooks();

    g_crossMonitorFollow.lock.reset();
    g_crossMonitorFollow.target.reset();
    g_crossMonitorFollow.workspace.reset();
    g_crossMonitorFollow.grabOffset = {};
    g_crossMonitorFollow.reposition = false;

    // PLUGIN_EXIT is only called between input events, but never leave a
    // scope entry behind if a callback was interrupted.
    g_context.clear();

    g_activeKeyboardPreserve = nullptr;
    g_activeKeyboardPreserveTarget.reset();
    g_keyboardDragPolicy.reset();
    g_dragFollowedInInputCall = false;
    g_dragButton.reset();
    g_pressedButtons.clear();

    g_followKeyboard.reset();
    g_followScroll.reset();
    g_followGesture.reset();
    g_followIpc.reset();

    PHANDLE = nullptr;
}
