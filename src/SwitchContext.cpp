#include "SwitchContext.hpp"

#include <algorithm>
#include <utility>

namespace movespace {

    CSwitchContext::CScope::CScope(CSwitchContext& owner, ESwitchOrigin origin) : m_owner(&owner), m_token(owner.m_nextToken++) {
        m_owner->m_entries.push_back({.token = m_token, .origin = origin});
    }

    CSwitchContext::CScope::~CScope() {
        if (m_owner)
            m_owner->leave(m_token);
    }

    CSwitchContext::CScope::CScope(CScope&& other) noexcept : m_owner(std::exchange(other.m_owner, nullptr)), m_token(std::exchange(other.m_token, 0)) {
        ;
    }

    CSwitchContext::CScope& CSwitchContext::CScope::operator=(CScope&& other) noexcept {
        if (this == &other)
            return *this;

        if (m_owner)
            m_owner->leave(m_token);

        m_owner = std::exchange(other.m_owner, nullptr);
        m_token = std::exchange(other.m_token, 0);

        return *this;
    }

    CSwitchContext::CScope CSwitchContext::enter(ESwitchOrigin origin) {
        return CScope{*this, origin};
    }

    ESwitchOrigin CSwitchContext::active() const {
        if (m_entries.empty())
            return ESwitchOrigin::IPC;

        return m_entries.back().origin;
    }

    std::size_t CSwitchContext::depth() const {
        return m_entries.size();
    }

    void CSwitchContext::clear() {
        m_entries.clear();
    }

    void CSwitchContext::leave(std::size_t token) {
        std::erase_if(m_entries, [token](const SEntry& entry) { return entry.token == token; });
    }

    void CKeyboardDragPreserve::arm(bool restoreOnMiss) {
        m_armed         = true;
        m_restoreOnMiss = restoreOnMiss;
    }

    void CKeyboardDragPreserve::markSuppressed() {
        if (m_armed)
            m_suppressed = true;
    }

    void CKeyboardDragPreserve::markFollowed() {
        if (m_armed)
            m_followed = true;
    }

    bool CKeyboardDragPreserve::armed() const {
        return m_armed;
    }

    bool CKeyboardDragPreserve::suppressed() const {
        return m_suppressed;
    }

    bool CKeyboardDragPreserve::followed() const {
        return m_followed;
    }

    bool CKeyboardDragPreserve::shouldRestoreDragEnd() const {
        return m_armed && m_restoreOnMiss && m_suppressed && !m_followed;
    }

    void CKeyboardDragPreserve::reset() {
        *this = CKeyboardDragPreserve{};
    }

    EKeyboardDragAction CKeyboardDragPolicy::onKeyEvent(bool dragActive, bool followKeyboard, bool pressed, bool isModifier, bool modifierUsedByWorkspaceBind,
                                                        EWorkspaceBindMatch workspaceBind, uint32_t keycode) {
        if (!dragActive || !followKeyboard) {
            reset();
            return EKeyboardDragAction::STANDARD;
        }

        if (pressed) {
            if (workspaceBind != EWorkspaceBindMatch::NONE) {
                m_modifierPrefix       = false;
                m_lastWorkspaceKeycode = keycode;

                // A long-press bind dispatches from a timer after this event, so
                // there is no workspace change to wait for yet. Keep the drag
                // until the timer follows it or the key is released.
                return workspaceBind == EWorkspaceBindMatch::DEFERRED ? EKeyboardDragAction::PRESERVE : EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW;
            }

            // A modifier used by a workspace bind is a chord prefix. Keep the drag
            // alive until the actual workspace key arrives (or the modifier is
            // released without one).
            if (isModifier && modifierUsedByWorkspaceBind) {
                m_modifierPrefix = true;
                return EKeyboardDragAction::PRESERVE;
            }

            // Auto-repeat of a key that already belongs to the followed chord.
            if (m_followed && chordContains(keycode))
                return EKeyboardDragAction::PRESERVE;

            // Any other key keeps Hyprland's standard behaviour: end the drag.
            reset();
            return EKeyboardDragAction::STANDARD;
        }

        if (workspaceBind == EWorkspaceBindMatch::IMMEDIATE) {
            m_modifierPrefix       = false;
            m_lastWorkspaceKeycode = keycode;
            return EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW;
        }

        // Releasing a key that was part of the followed workspace chord (the
        // workspace key itself, a modifier held when it fired, or a later
        // workspace key) must not end the drag. The pointer button is still held.
        if (m_followed && chordContains(keycode))
            return EKeyboardDragAction::PRESERVE;

        // An aborted modifier prefix: no workspace key was pressed. Let Hyprland
        // end the drag now, as it would have done on the modifier press.
        if (m_modifierPrefix && isModifier && modifierUsedByWorkspaceBind) {
            reset();
            return EKeyboardDragAction::STANDARD;
        }

        // An unrelated key release is not a chord member. Restore the standard end.
        if (m_followed) {
            reset();
            return EKeyboardDragAction::STANDARD;
        }

        return EKeyboardDragAction::STANDARD;
    }

    void CKeyboardDragPolicy::recordFollow(const std::vector<uint32_t>& heldKeys) {
        recordFollow(m_lastWorkspaceKeycode, heldKeys);
    }

    void CKeyboardDragPolicy::recordFollow(uint32_t activatedKeycode, const std::vector<uint32_t>& heldKeys) {
        m_followed       = true;
        m_modifierPrefix = false;

        if (activatedKeycode != 0)
            m_lastWorkspaceKeycode = activatedKeycode;

        for (const auto KEYCODE : heldKeys) {
            if (KEYCODE != 0)
                m_chordKeys.insert(KEYCODE);
        }

        if (m_lastWorkspaceKeycode != 0)
            m_chordKeys.insert(m_lastWorkspaceKeycode);
    }

    void CKeyboardDragPolicy::reset() {
        *this = CKeyboardDragPolicy{};
    }

    bool CKeyboardDragPolicy::followed() const {
        return m_followed;
    }

    bool CKeyboardDragPolicy::chordContains(uint32_t keycode) const {
        return m_chordKeys.contains(keycode);
    }

    void CDragButtonTracker::press(bool dragActive, uint32_t button) {
        m_lastPressedButton = button;

        if (!dragActive) {
            m_startedButton = button;
            m_managedButton = 0;
        }
    }

    void CDragButtonTracker::begin() {
        if (m_lastPressedButton != 0)
            m_startedButton = m_lastPressedButton;

        m_managedButton = 0;
    }

    void CDragButtonTracker::manage(uint32_t button) {
        if (button != 0)
            m_managedButton = button;
    }

    bool CDragButtonTracker::release(uint32_t button) {
        if (button == 0 || button != m_managedButton)
            return false;

        m_managedButton = 0;
        return true;
    }

    void CDragButtonTracker::reset() {
        m_lastPressedButton = 0;
        m_startedButton     = 0;
        m_managedButton     = 0;
    }

    uint32_t CDragButtonTracker::startedButton() const {
        return m_startedButton;
    }

    uint32_t CDragButtonTracker::managedButton() const {
        return m_managedButton;
    }

    bool CDragButtonTracker::managed() const {
        return m_managedButton != 0;
    }

} // namespace movespace
