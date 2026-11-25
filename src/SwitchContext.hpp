#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace movespace {

    // How the active workspace change was requested.
    //
    // Hyprland does not tag workspace changes with their input source. The plugin
    // therefore keeps a context for the duration of the Hyprland input entry point
    // that can synchronously dispatch a workspace change:
    //
    //   CKeybindManager::onKeyEvent
    //   CInputManager::onMouseWheel
    //   CInputManager::onSwipeBegin / onSwipeUpdate / onSwipeEnd
    //
    // Event::bus()->m_events.workspace.active is emitted from inside those calls.
    // A workspace change emitted with no active context did not come from one of
    // those paths (IPC, startup, monitor changes, ...). Nothing is inferred from
    // timestamps, so an IPC switch immediately after an input is still IPC.
    enum class ESwitchOrigin : unsigned char {
        IPC = 0,
        KEYBOARD,
        SCROLL,
        GESTURE,
    };

    // Nested-safe stack of input contexts. CScope is move-only and always removes
    // its own entry, so nesting (for example a key handler that dispatches input)
    // restores the outer origin instead of leaking the inner one.
    class CSwitchContext {
      public:
        class CScope {
          public:
            CScope(CSwitchContext& owner, ESwitchOrigin origin);
            ~CScope();

            CScope(const CScope&)            = delete;
            CScope& operator=(const CScope&) = delete;

            CScope(CScope&& other) noexcept;
            CScope& operator=(CScope&& other) noexcept;

          private:
            CSwitchContext* m_owner = nullptr;
            std::size_t     m_token = 0;
        };

        [[nodiscard]] CScope        enter(ESwitchOrigin origin);
        [[nodiscard]] ESwitchOrigin active() const;
        [[nodiscard]] std::size_t   depth() const;

        void                        clear();

      private:
        struct SEntry {
            std::size_t   token  = 0;
            ESwitchOrigin origin = ESwitchOrigin::IPC;
        };

        std::vector<SEntry> m_entries;
        std::size_t         m_nextToken = 1;

        void                leave(std::size_t token);

        friend class CScope;
    };

    // State machine for the keyboard drag-end suppression.
    //
    // CKeybindManager::ensureMouseBindState() ends the drag before the keybind is
    // resolved. When a key may dispatch a workspace bind we arm this guard. Its
    // hook skips the drag end, and the key event wrapper afterwards either keeps
    // the drag (the workspace switch followed it) or restores the normal end (the
    // key did not actually change workspace).
    class CKeyboardDragPreserve {
      public:
        // restoreOnMiss: when true and no workspace change follows this event, the
        // caller must end the drag itself to restore Hyprland's standard ending.
        // Persistent preserves (a modifier prefix or a key release belonging to a
        // drag that already followed a workspace change) pass false.
        void               arm(bool restoreOnMiss = true);
        void               markSuppressed();
        void               markFollowed();

        [[nodiscard]] bool armed() const;
        [[nodiscard]] bool suppressed() const;
        [[nodiscard]] bool followed() const;

        // True when the drag end was skipped but no following workspace change
        // happened, so the caller must end the drag itself.
        [[nodiscard]] bool shouldRestoreDragEnd() const;

        void               reset();

      private:
        bool m_armed         = false;
        bool m_restoreOnMiss = true;
        bool m_suppressed    = false;
        bool m_followed      = false;
    };

    // What the key event wrapper should do with Hyprland's standard drag end.
    enum class EKeyboardDragAction : unsigned char {
        // Let CKeybindManager::ensureMouseBindState() end the drag as usual.
        STANDARD = 0,
        // Suppress the drag end for this event and keep the drag. Used for a
        // modifier that prefixes workspace binds, and for releases of keys that
        // were part of an already followed workspace switch.
        PRESERVE,
        // Suppress the drag end and expect a workspace change in this event. If it
        // does not happen, the wrapper restores the standard drag end.
        PRESERVE_UNTIL_FOLLOW,
    };

    // State that outlives a single key event.
    //
    // Hyprland's ensureMouseBindState() ends the active drag on every key event,
    // including releases. A workspace switch fired by SUPER+1 therefore survives
    // the press, but the release of 1 (and of SUPER) ends the drag even though the
    // pointer button is still held. Once a keyboard workspace switch has followed
    // a drag, the keys that formed the chord must be allowed to release without
    // ending that drag. The real pointer button release remains the only event
    // that finishes it.
    //
    // Before a switch, a modifier that is used by a workspace bind may be pressed
    // while the drag is active. That modifier press must not end the drag either;
    // the drag is kept while waiting for the actual workspace key. An unrelated
    // key still ends the drag through Hyprland's standard path.
    class CKeyboardDragPolicy {
      public:
        [[nodiscard]] EKeyboardDragAction onKeyEvent(bool dragActive, bool followKeyboard, bool pressed, bool isModifier, bool modifierUsedByWorkspaceBind,
                                                     bool matchesWorkspaceBind, uint32_t keycode);

        // Called after the grabbed window was moved to the new workspace. Keeps
        // the keys held at that moment as the chord that may release without
        // ending the drag.
        void               recordFollow(const std::vector<uint32_t>& heldKeys);
        void               recordFollow(uint32_t activatedKeycode, const std::vector<uint32_t>& heldKeys);

        void               reset();

        [[nodiscard]] bool followed() const;
        [[nodiscard]] bool chordContains(uint32_t keycode) const;

      private:
        bool               m_followed             = false;
        bool               m_modifierPrefix       = false;
        uint32_t           m_lastWorkspaceKeycode = 0;

        std::set<uint32_t> m_chordKeys;
    };

} // namespace movespace
