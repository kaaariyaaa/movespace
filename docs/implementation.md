# Implementation details

## Behavior

The plugin uses Hyprland's drag controller to detect windows being dragged through the native move binding (e.g. `bindm = SUPER, mouse:272, movewindow`).

When a workspace switch emits a `workspace.active` event, the plugin moves the dragged window to the destination workspace.

- **Tiled windows:** Hyprland temporarily floats tiled windows while dragging. The plugin preserves this state on the destination workspace and lets Hyprland restore tiling on drop.
- **Floating windows:** Remain floating throughout the move.
- **Consecutive switches:** The window follows each workspace switch, including repeated scroll-wheel input.
- **Cross-monitor moves:** The plugin preserves the existing drag and corrects the drag anchor after the cursor warp to the destination monitor. Hyprland handles the drop.
- **Keyboard switches:** Hyprland normally ends a drag at the beginning of a key event. The plugin defers this only for eligible `workspace` bindings. The same drag continues after the switch; releasing the initiating mouse button invokes the native `dragEnd()`. If the workspace does not change (e.g. the destination is the current workspace or is invalid), normal drag termination resumes at the end of the key event. For `longPress` workspace bindings, the drag is preserved until the timer invokes the dispatcher.
  - On 0.56.1, the termination in `CKeybindManager::ensureMouseBindState()` is deferred.
  - On 0.57.2, the call to `CLayoutManager::endDragTarget()` at the beginning of `CKeybindManager::onKeyEvent()` is suppressed only during the relevant key event.
- **Scroll and gestures:** The window moves while the drag remains active.
- **IPC:** Includes commands such as `hyprctl dispatch workspace`. Following is disabled by default.

When no drag is active, the plugin only observes input events; it does not modify workspaces or windows. It does not follow switches from input sources whose `follow_*` option is disabled.

However, workspace switches clear the held-button list through Hyprland's `releaseAllMouseButtons()`. If a drag was active at that point, the plugin detects the release of the mouse button that initiated it and invokes the native `dragEnd()`, regardless of the `follow_*` settings. This prevents a drag from getting stuck when a release is ignored. Releasing any other held button does not end the drag.

### Identifying the input source

Hyprland's `workspace.active` event does not indicate what caused the switch. The plugin identifies the source using Hyprland's input processing paths rather than timestamps or a TTL.

| Option | Processing path |
| --- | --- |
| `follow_keyboard` | During `CKeybindManager::onKeyEvent()` |
| `follow_scroll` | During `CInputManager::onMouseWheel()` |
| `follow_gesture` | During `CInputManager::onSwipeBegin()`, `onSwipeUpdate()`, or `onSwipeEnd()` |
| `follow_ipc` | A `workspace.active` event outside those paths |

The input context is maintained through nested RAII scopes. When an inner scope exits, the previous input source is restored. An IPC switch after an input callback returns does not inherit the previous input source.

Key-repeat and long-press bindings invoke dispatchers from event-loop timers, so their `workspace.active` events occur outside `onKeyEvent()`. The plugin treats these events as keyboard input only while the physical key for the relevant `workspace` binding is held. On the initial press of a long-press binding, no switch has occurred yet. The plugin preserves the drag until the timer fires (following) or the key is released (no following).

## Internal APIs

### Shared

- Drag state: `target()`, `mode()`, `dragThresholdReached()`, and `draggingTiled()` on `Layout::CLayoutManager::dragController()`.
- Window movement: `Desktop::globalWindowController()->moveWindowToWorkspace()`.
- Workspace switch notification: `Event::bus()->m_events.workspace.active`.
- Native drop handling: `Layout::CLayoutManager::endDragTarget()` → `Layout::Supplementary::CDragStateController::dragEnd()`.
- Drag initiation (establishing the initiating mouse button and drag lifetime): `CLayoutManager::beginDragTarget()`.
- Mouse-button release during workspace switches: `CMonitor::changeWorkspace()` → `CInputManager::releaseAllMouseButtons()`.

### Hyprland 0.56.1

- Drag termination on keyboard input: `CKeybindManager::ensureMouseBindState()`.
- Drag threshold reset after handling a binding: `CKeybindManager::handleKeybinds()` → `CDragStateController::resetDragThresholdReached()`.

### Hyprland 0.57.2

- Drag termination on keyboard input: `g_layoutManager->endDragTarget()` at the beginning of `Keybinds::CKeybindManager::onKeyEvent()`. The hook on `CLayoutManager::endDragTarget` suppresses only this call.
- Binding matching: `CBind` entries from `Keybinds::mgr()->registry()`, together with `inputState()` and `currentSubmap()`. The plugin checks `handler == "workspace"`, the release and longPress flags, the submap, and modifiers to identify eligible key events.
- In 0.57.2, the drag threshold is reset only when no drag target exists (in `processEvent()`). Suppressing the reset is therefore not essential as it is in 0.56.1, but the hook is retained for compatibility.

When `follow_keyboard` is enabled and an `MBIND_MOVE` drag is active, the plugin defers the termination described above for:

- A key matching a `workspace` dispatcher binding (press or release). A `longPress` binding waits for its timer (`PRESERVE`); other bindings wait for the switch within the current event (`PRESERVE_UNTIL_FOLLOW`).
- Pressing a modifier used in a workspace binding (e.g. SUPER), so the drag does not end before the number key is pressed.
- Releasing keys in the chord associated with a successfully followed switch (e.g. a number key or SUPER).

After a successful follow, the preserved state is tied to the drag and the physical mouse button that started it, rather than to a single key event. Releasing number keys or SUPER does not end the drag, and the user can switch again using another number key. Only releasing the initiating mouse button calls `endDragTarget()` and completes native placement. The initiating button is established in `CLayoutManager::beginDragTarget()`; releasing another held button does not terminate the drag.

If a workspace binding does not result in a followed switch, the plugin calls `endDragTarget()` to restore normal drag termination. Unrelated keys before following, releasing a modifier pressed on its own, resizing, and disabled following retain Hyprland's native behavior. However, if a workspace switch occurs during a drag, the plugin records the initiating button regardless of whether following is enabled and calls the native `dragEnd()` on its release, because Hyprland's held-button list has already been cleared.

For cross-monitor switches, `changeWorkspace()` warps the cursor while preserving the window's monitor-relative position. The plugin records the original grab offset and reapplies it to the new cursor position in an idle callback after the warp. It temporarily skips `CLayoutManager::moveMouse()` to prevent `simulateMouseMovement()` from moving the dragged window during the warp. Since the drag never ends, tiled drag state is preserved.

`CMonitor::changeWorkspace()` clears `m_currentlyHeldButtons` without terminating the drag controller. Consequently, `CInputManager::onMouseButton()` may return early on physical button release, leaving the drag active. If a drag is active during a switch, the plugin records the initiating button and invokes `endDragTarget()` on its physical release to complete placement through Hyprland's native `dragEnd()`. This also applies when the window did not follow the switch, preventing stuck drags with `follow_* = false`.

## Hooks

The plugin uses `HyprlandAPI::findFunctionsByName()` and `HyprlandAPI::createFunctionHook()` to hook the following functions for input-source detection and keyboard following:

- `CKeybindManager::onKeyEvent`
- `CInputManager::onMouseWheel`
- `CInputManager::onSwipeBegin`, `onSwipeUpdate`, and `onSwipeEnd`
- `CLayoutManager::moveMouse`
- `CLayoutManager::beginDragTarget`
- `CDragStateController::resetDragThresholdReached`

Version-specific hooks:

- 0.56.1: `CKeybindManager::ensureMouseBindState`
- 0.57.2: `CLayoutManager::endDragTarget`

Each symbol is checked for uniqueness using its mangled name, including the class name. If any lookup or hook installation fails, the plugin removes previously installed hooks and fails to load instead of operating partially. During `PLUGIN_EXIT`, event listeners, pending idle callbacks, and all hooks are removed before the shared library is unloaded. If a drag remains active because Hyprland cleared the held-button list during a workspace switch, the plugin first terminates it with `endDragTarget()`.

## Limitations

- Following switches to special workspaces is not supported.
- Keyboard following applies to `workspace` dispatcher bindings. Bindings using `exec` or another process to switch through IPC are treated as IPC.
- If an external IPC switch occurs while a key-repeat or long-press `workspace` binding is held, it may also be classified as keyboard input. This is a limitation of using the held key as input context.
- Workspace switches bound to mouse buttons are not a separate input source. Without another active input context, they are classified as IPC and follow the `follow_ipc` setting.
- Matching multi-key, catch-all, and shadowed bindings does not fully reproduce Hyprland's binding resolution. If a drag is preserved for an eligible binding but no switch occurs, normal drag termination resumes at the end of the key event.
- The 0.57 adapter uses the new `Keybinds` API instead of the 0.56.1 `SKeybind` matching path. Other 0.57.x releases have not been verified.
- 0.56.2 can use the 0.56.1 adapter, but has not been runtime-tested.
- If the initiating button was not observed (e.g. the plugin was loaded after a drag started), it is inferred from the held buttons. If multiple buttons are held, releasing a different button from the actual initiating button may end the drag. Avoid loading or unloading the plugin during a drag.
- Grouped windows have not been specifically tested.
