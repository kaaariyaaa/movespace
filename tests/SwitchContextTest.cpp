#include "SwitchContext.hpp"

#include <cstdio>
#include <cstdlib>
#include <utility>

using namespace movespace;

namespace {

    int  g_failures = 0;

    void expect(bool condition, const char* message) {
        if (condition)
            return;

        std::fprintf(stderr, "FAIL: %s\n", message);
        ++g_failures;
    }

    void expectOrigin(ESwitchOrigin actual, ESwitchOrigin expected, const char* message) {
        expect(actual == expected, message);
    }

} // namespace

int main() {
    {
        CSwitchContext context;
        expectOrigin(context.active(), ESwitchOrigin::IPC, "no input context is IPC");
        expect(context.depth() == 0, "empty context has depth 0");
    }

    {
        CSwitchContext context;

        {
            auto scope = context.enter(ESwitchOrigin::KEYBOARD);
            expectOrigin(context.active(), ESwitchOrigin::KEYBOARD, "keyboard context is active");
            expect(context.depth() == 1, "keyboard context has depth 1");
        }

        expectOrigin(context.active(), ESwitchOrigin::IPC, "key context is not inherited after the call");
    }

    {
        CSwitchContext context;

        {
            auto keyboard = context.enter(ESwitchOrigin::KEYBOARD);
            {
                auto scroll = context.enter(ESwitchOrigin::SCROLL);
                expectOrigin(context.active(), ESwitchOrigin::SCROLL, "inner nested context wins");

                {
                    auto gesture = context.enter(ESwitchOrigin::GESTURE);
                    expectOrigin(context.active(), ESwitchOrigin::GESTURE, "deepest nested context wins");
                }

                expectOrigin(context.active(), ESwitchOrigin::SCROLL, "gesture scope restores scroll");
            }

            expectOrigin(context.active(), ESwitchOrigin::KEYBOARD, "scroll scope restores keyboard");
        }

        expectOrigin(context.active(), ESwitchOrigin::IPC, "all nested contexts restore IPC");
        expect(context.depth() == 0, "all nested contexts are removed");
    }

    {
        CSwitchContext context;

        auto           outer = context.enter(ESwitchOrigin::KEYBOARD);
        {
            auto inner = context.enter(ESwitchOrigin::GESTURE);
            expectOrigin(context.active(), ESwitchOrigin::GESTURE, "inner scope before move");
        }

        auto moved = std::move(outer);
        expectOrigin(context.active(), ESwitchOrigin::KEYBOARD, "moved scope keeps its entry");
        expect(context.depth() == 1, "moved scope does not duplicate its entry");

        {
            auto replacement = std::move(moved);
            expect(context.depth() == 1, "move-assigned scope does not duplicate its entry");
        }

        expectOrigin(context.active(), ESwitchOrigin::IPC, "moved scope is removed once");
        expect(context.depth() == 0, "moved scope leaves no entry");
    }

    {
        CSwitchContext context;

        auto           first  = context.enter(ESwitchOrigin::SCROLL);
        auto           second = context.enter(ESwitchOrigin::GESTURE);
        expect(context.depth() == 2, "two independent scopes");
        second = std::move(first);
        expect(context.depth() == 1, "move assignment releases the old scope");
        expectOrigin(context.active(), ESwitchOrigin::SCROLL, "move assignment keeps the source origin");
    }

    {
        CSwitchContext context;

        auto           keyboard = context.enter(ESwitchOrigin::KEYBOARD);
        auto           gesture  = context.enter(ESwitchOrigin::GESTURE);
        expect(context.depth() == 2, "clear test starts with two scopes");
        context.clear();
        expect(context.depth() == 0, "clear removes all scopes");
        expectOrigin(context.active(), ESwitchOrigin::IPC, "clear restores IPC");
    }

    {
        CKeyboardDragPreserve preserve;
        expect(!preserve.shouldRestoreDragEnd(), "unarmed guard does nothing");

        preserve.arm();
        expect(preserve.armed(), "guard is armed");
        expect(!preserve.shouldRestoreDragEnd(), "armed but untouched guard does nothing");

        preserve.markSuppressed();
        expect(preserve.suppressed(), "guard records the suppressed end");
        expect(preserve.shouldRestoreDragEnd(), "suppressed without a follow restores the standard end");

        preserve.markFollowed();
        expect(preserve.followed(), "guard records the followed switch");
        expect(!preserve.shouldRestoreDragEnd(), "suppressed with a follow keeps the drag");

        preserve.reset();
        expect(!preserve.armed() && !preserve.suppressed() && !preserve.followed(), "reset clears all state");
    }

    {
        CKeyboardDragPreserve preserve;
        preserve.markSuppressed();
        preserve.markFollowed();
        expect(!preserve.shouldRestoreDragEnd(), "marks before arming are ignored");
    }

    {
        CKeyboardDragPreserve preserve;
        preserve.arm(false);
        preserve.markSuppressed();
        expect(!preserve.shouldRestoreDragEnd(), "persistent preserve does not restore the drag end without a follow");
    }

    {
        // The whole SUPER+1 chord: SUPER press, 1 press/follow, 1 release and
        // SUPER release must all keep the same drag alive.
        constexpr uint32_t  SUPER = 133;
        constexpr uint32_t  ONE   = 10;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, true, true, false, SUPER) == EKeyboardDragAction::PRESERVE, "SUPER prefix preserves the drag before the workspace key");
        expect(!policy.followed(), "a modifier prefix alone is not a followed switch");

        expect(policy.onKeyEvent(true, true, true, false, false, true, ONE) == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW, "a workspace bind press waits for the actual switch");

        policy.recordFollow(ONE, {SUPER, ONE});
        expect(policy.followed(), "a successful switch marks the drag as followed");
        expect(policy.chordContains(SUPER) && policy.chordContains(ONE), "the chord records SUPER and the workspace key");

        expect(policy.onKeyEvent(true, true, false, false, false, false, ONE) == EKeyboardDragAction::PRESERVE, "releasing the workspace key keeps the drag");
        expect(policy.onKeyEvent(true, true, false, true, true, false, SUPER) == EKeyboardDragAction::PRESERVE, "releasing SUPER keeps the drag");
        expect(policy.followed(), "the followed state survives the key releases");
    }

    {
        // A second workspace key while the mouse is still held must also work.
        constexpr uint32_t  SUPER = 133;
        constexpr uint32_t  ONE   = 10;
        constexpr uint32_t  TWO   = 11;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, false, false, true, ONE) == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW, "the first workspace key waits for the switch");
        policy.recordFollow(ONE, {SUPER, ONE});
        expect(policy.onKeyEvent(true, true, false, false, false, false, ONE) == EKeyboardDragAction::PRESERVE, "the first workspace key release keeps the drag");

        expect(policy.onKeyEvent(true, true, true, false, false, true, TWO) == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW, "a second workspace key starts a new preserve");
        policy.recordFollow(TWO, {SUPER, TWO});
        expect(policy.onKeyEvent(true, true, false, false, false, false, TWO) == EKeyboardDragAction::PRESERVE, "releasing the second workspace key keeps the drag");
        expect(policy.chordContains(TWO), "the second workspace key joins the chord");
    }

    {
        // Unrelated keys must still get Hyprland's standard drag end.
        constexpr uint32_t  SUPER = 133;
        constexpr uint32_t  Q     = 24;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, true, true, false, SUPER) == EKeyboardDragAction::PRESERVE, "modifier prefix keeps the drag");
        expect(policy.onKeyEvent(true, true, true, false, false, false, Q) == EKeyboardDragAction::STANDARD, "an unrelated key after a modifier prefix uses the standard end");
        expect(!policy.followed(), "the aborted prefix is cleared");
    }

    {
        constexpr uint32_t  SUPER = 133;
        constexpr uint32_t  ONE   = 10;
        constexpr uint32_t  Q     = 24;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, false, false, true, ONE) == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW, "the workspace key press starts a preserve");
        policy.recordFollow(ONE, {SUPER, ONE});

        expect(policy.onKeyEvent(true, true, true, false, false, false, Q) == EKeyboardDragAction::STANDARD, "an unrelated key after a followed switch still ends the drag");
        expect(!policy.followed(), "an unrelated key clears the followed state");
    }

    {
        // Releasing a modifier without ever pressing a workspace key ends the
        // drag in the same way the standard path would.
        constexpr uint32_t  SUPER = 133;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, true, true, false, SUPER) == EKeyboardDragAction::PRESERVE, "the modifier prefix is preserved on press");
        expect(policy.onKeyEvent(true, true, false, true, true, false, SUPER) == EKeyboardDragAction::STANDARD, "an aborted modifier prefix ends the drag on release");
        expect(!policy.followed(), "an aborted modifier prefix leaves no followed state");
    }

    {
        // A modifier that no workspace bind uses is not a chord prefix.
        constexpr uint32_t  ALT = 64;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, true, false, false, ALT) == EKeyboardDragAction::STANDARD, "an unrelated modifier uses the standard end");
    }

    {
        // follow_keyboard = false and non-drag states never arm any preserve.
        constexpr uint32_t  ONE = 10;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, false, true, false, false, true, ONE) == EKeyboardDragAction::STANDARD, "keyboard follow disabled uses the standard end");
        expect(policy.onKeyEvent(false, true, true, false, false, true, ONE) == EKeyboardDragAction::STANDARD, "no active drag uses the standard end");
    }

    {
        // release binds dispatch on release and must also be preserved.
        constexpr uint32_t  SUPER = 133;
        constexpr uint32_t  ONE   = 10;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, false, false, false, true, ONE) == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW,
               "a release workspace bind waits for the switch on release");
        policy.recordFollow(ONE, {SUPER, ONE});
        expect(policy.onKeyEvent(true, true, false, true, true, false, SUPER) == EKeyboardDragAction::PRESERVE, "the release bind chord can release SUPER without ending the drag");
    }

    {
        constexpr uint32_t  SUPER = 133;
        constexpr uint32_t  ONE   = 10;

        CKeyboardDragPolicy policy;
        expect(policy.onKeyEvent(true, true, true, false, false, true, ONE) == EKeyboardDragAction::PRESERVE_UNTIL_FOLLOW, "the workspace press before reset is preserved");
        policy.recordFollow(ONE, {SUPER, ONE});
        policy.reset();
        expect(!policy.followed(), "reset clears the followed state");
        expect(!policy.chordContains(SUPER), "reset clears the chord");
        expect(policy.onKeyEvent(true, true, false, false, false, false, ONE) == EKeyboardDragAction::STANDARD, "a release after reset uses the standard end");
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }

    std::puts("all switch context tests passed");
    return EXIT_SUCCESS;
}
