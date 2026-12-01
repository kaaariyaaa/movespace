# 実装の詳細

## 動作

標準のウィンドウ移動（例: `bindm = SUPER, mouse:272, movewindow`）でウィンドウを
掴んでいる状態を、Hyprland のドラッグコントローラから判定します。

ワークスペースが切り替わると、`workspace.active` イベントで掴んでいるウィンドウを
切り替え先へ移動します。

- **Tiling**: ドラッグ中は Hyprland が一時的にフローティング化します。移動先でも
  その状態を維持し、離したときに Hyprland が元の Tiling に戻します。
- **Floating**: フローティングのまま移動します。
- **連続切替**: スクロールなどで複数のワークスペースへ続けて切り替えても、
  その都度追従します。
- **モニター跨ぎ**: 既存のドラッグを終了せず、移動先モニターでカーソルワープが
  完了した後にドラッグのアンカーを補正します。ドロップは Hyprland の標準処理です。
- **キーボード切替**: キーイベントの先頭で Hyprland がドラッグを終了する処理を、
  追従対象の `workspace` bind のときだけ保留します。ワークスペース切替後も同じ
  ドラッグを継続し、実際のマウスボタン release だけが Hyprland 標準の `dragEnd()`
  を実行します。切替が実際に起きなかった場合（同じワークスペース、無効な移動先
  など）は、キーイベントの終了時に通常どおりドラッグを終了します。
  `longPress` を指定した `workspace` bind は、タイマーが dispatcher を呼ぶまで
  ドラッグを保持します。
  - 0.56.1 では `CKeybindManager::ensureMouseBindState()` の終了処理を保留します。
  - 0.57.2 では `CKeybindManager::onKeyEvent()` が先頭で呼ぶ
    `CLayoutManager::endDragTarget()` を、対象のキーイベント中だけ抑止します。
- **スクロール / ジェスチャ**: ドラッグを維持したまま移動します。
- **IPC**: `hyprctl dispatch workspace` など。既定では追従しません。

掴んでいないときは、入力イベントを観測するだけでワークスペースやウィンドウには
一切触りません。`follow_*` が無効な操作元ではウィンドウの追従は行いません。
ただし、ワークスペース切替は Hyprland の `releaseAllMouseButtons()` を経由して
保持ボタン一覧を消すため、その時点でドラッグ中だった場合は、プラグインがドラッグを
開始したボタンの release を検出して標準の `dragEnd()` を実行します。これは
`follow_*` の値にかかわらず、ボタン release が無視されてドラッグが残るのを防ぐためです。
他の保持ボタンの release ではドラッグを終了しません。

### 操作元の判定

Hyprland の `workspace.active` イベントには「どの操作で切り替わったか」の情報が
ありません。このプラグインは時刻や TTL ではなく、**Hyprland の入力処理経路**で
操作元を判定します。

| 設定 | 判定に使う処理経路 |
| --- | --- |
| `follow_keyboard` | `CKeybindManager::onKeyEvent()` の実行中 |
| `follow_scroll` | `CInputManager::onMouseWheel()` の実行中 |
| `follow_gesture` | `CInputManager::onSwipeBegin()` / `onSwipeUpdate()` / `onSwipeEnd()` の実行中 |
| `follow_ipc` | 上記のどの経路でもない `workspace.active` |

入力経路のコンテキストはネスト可能な RAII スコープで保持し、内側のスコープが
終了すると外側の操作元へ戻ります。入力コールバックを抜けた後に IPC で
ワークスペースを切り替えても、直前の入力を引き継ぎません。

キーリピート bind と long-press bind はイベントループのタイマーから dispatcher を
呼ぶため、`onKeyEvent()` の外で `workspace.active` が発生します。この経路は、
該当する `workspace` bind が物理キーで押されている間だけキーボード由来として
扱います。long-press bind の初回押下ではまだ切替が起きないため、プラグインは
その時点でドラッグを終了せず、タイマー発火（追従）かキー release（追従なし）まで
保持します。

## 実装上の根拠

### 共通

- ドラッグ状態: `Layout::CLayoutManager::dragController()` の
  `target()` / `mode()` / `dragThresholdReached()` / `draggingTiled()`
- ウィンドウ移動: `Desktop::globalWindowController()->moveWindowToWorkspace()`
- ワークスペース切替通知: `Event::bus()->m_events.workspace.active`
- 標準のドロップ処理: `Layout::CLayoutManager::endDragTarget()` →
  `Layout::Supplementary::CDragStateController::dragEnd()`
- ドラッグ開始（開始ボタンとドラッグ寿命の確定）:
  `CLayoutManager::beginDragTarget()`
- ワークスペース切替時のマウスボタン解放:
  `CMonitor::changeWorkspace()` → `CInputManager::releaseAllMouseButtons()`

### Hyprland 0.56.1

- キー入力でドラッグが終了する挙動:
  `CKeybindManager::ensureMouseBindState()`
- キー bind 後のドラッグ閾値クリア:
  `CKeybindManager::handleKeybinds()` →
  `CDragStateController::resetDragThresholdReached()`

### Hyprland 0.57.2

- キー入力でドラッグが終了する挙動:
  `Keybinds::CKeybindManager::onKeyEvent()` の先頭にある
  `g_layoutManager->endDragTarget()`。この呼び出しだけを
  `CLayoutManager::endDragTarget` のフックで抑止します。
- キー bind の照合:
  `Keybinds::mgr()->registry()` の `CBind` と
  `Keybinds::mgr()->inputState()` / `currentSubmap()`。
  `handler == "workspace"`、release / longPress フラグ、submap、修飾キーを
  見て、追従対象のキーイベントかどうかを判定します。
- ドラッグ閾値のクリアは、0.57.2 ではドラッグ対象が存在しない場合に限られます
  （`processEvent()`）。そのため 0.56.1 のような閾値クリアの抑止は必須では
  ありませんが、フック自体は互換のため残しています。

キーボード追従では、`follow_keyboard` が有効で `MBIND_MOVE` のドラッグが存在する
ときに、上記の終了処理を保留します。対象は次の場合です。

- 現在のキーが `workspace` dispatcher の bind に一致する（press / release bind）。
  `longPress` bind はタイマー発火まで待つ（`PRESERVE`）、それ以外はこのイベント内の
  切替を待つ（`PRESERVE_UNTIL_FOLLOW`）として区別します。
- ワークスペース bind に使われている modifier の押下（例: SUPER）。まだ数字キーが
  押されていない段階でドラッグを終了させないためです。
- 追従に成功したドラッグの chord に含まれるキーの release（数字キー、SUPER など）。

追従成功後の保留状態は 1 イベント限りではなく、同じドラッグと、そのドラッグを
開始した物理ボタンに紐づけて保持します。数字キーを離しても SUPER を離しても
ドラッグは続き、別の数字キーで続けてワークスペースを切り替えられます。開始ボタンの
release を検出したときだけ `endDragTarget()` を呼び、標準の配置処理を実行します。
開始ボタンは `CLayoutManager::beginDragTarget()` の時点で確定するため、ドラッグ中に
別のボタンが保持されていても、その release でドラッグを終了しません。

ワークスペース bind の押下で切替が実際に追従されなかった場合は、プラグイン自身が
`endDragTarget()` を呼んで標準の終了動作を復元します。追従前の無関係なキー、
modifier だけを押して離した場合、リサイズ、follow 無効時は Hyprland の標準処理を
そのまま呼びます。ただし、ワークスペース切替が成立した時点でドラッグ中だった
場合は、follow の有無にかかわらず開始ボタンを記録し、その release で標準の
`dragEnd()` を実行します（Hyprland の保持ボタン一覧が既にクリアされているため）。

モニター跨ぎでは `changeWorkspace()` がウィンドウのモニター相対位置を保ったまま
カーソルをワープします。プラグインは元のグラブオフセットを記録し、ワープ完了後の
idle コールバックで新しいカーソル位置に再適用します。ワープ中に
`simulateMouseMovement()` がドラッグを動かしてしまう経路は、
`CLayoutManager::moveMouse()` を一時的にスキップして防ぎます。ドラッグ自体は
終了しないため、Tiling のドラッグ状態も維持されます。

`CMonitor::changeWorkspace()` は `m_currentlyHeldButtons` をクリアする一方で
ドラッグコントローラを終了しません。そのため実際のボタン解放時に
`CInputManager::onMouseButton()` が早期 return し、ドラッグが残る可能性があります。
プラグインは、ワークスペース切替時にドラッグが有効なら開始ボタンを記録し、
そのボタンの physical release を検出したときに `endDragTarget()` を呼んで
Hyprland 標準の `dragEnd()` で配置を完了します。追従しなかった場合も同じ経路で
ドラッグを終了するため、`follow_* = false` で切替えても掴んだまま残りません。

## フック

入力経路の識別とキーボード追従のため、`HyprlandAPI::findFunctionsByName()` と
`HyprlandAPI::createFunctionHook()` で次の関数をフックします。

- `CKeybindManager::onKeyEvent`
- `CInputManager::onMouseWheel`
- `CInputManager::onSwipeBegin` / `onSwipeUpdate` / `onSwipeEnd`
- `CLayoutManager::moveMouse`
- `CLayoutManager::beginDragTarget`
- `CDragStateController::resetDragThresholdReached`

バージョン固有:

- 0.56.1: `CKeybindManager::ensureMouseBindState`
- 0.57.2: `CLayoutManager::endDragTarget`

各シンボルはクラス名を含むマングル名で一意性を確認します。1 つでも検索・フックに
失敗した場合は部分的に稼働させず、それまでにインストールしたフックを解除して
プラグインのロードを失敗させます。`PLUGIN_EXIT` ではイベントリスナー、保留中の
idle コールバック、全フックを解除してから `.so` がアンロードされるようにします。
解除時点で、切替によって Hyprland が保持ボタンを忘れたドラッグが残っている場合は、
先に `endDragTarget()` でドラッグを終了させます。

## 制約・未対応

- **Special workspace への追従は対象外**です。
- キーボード切替の追従対象は `workspace` dispatcher の bind です。`exec` などで
  別プロセスから IPC 経由で切り替える bind は IPC 扱いです。
- キーリピート / long-press の `workspace` bind を押している最中に、外部 IPC で
  別のワークスペースへ切り替えた場合は、その IPC 切替もキーボード由来と
  判定され得ます。押下中のキーが処理経路として存在するための制約です。
- マウスボタンに割り当てたワークスペース切替は、独立した操作元としては扱いません。
  直近の入力経路がなければ IPC 扱いになり、`follow_ipc` の設定に従います。
- マルチキー bind や catch-all bind、shadowed bind の一致判定は、実際の bind 解決を
  完全に再現していません。追従対象と判定してドラッグ終了を保留したが実際には
  切り替わらなかった場合、キーイベント終了時に標準のドラッグ終了へ戻します。
- 0.57 系の bind 照合は新しい `Keybinds` API を使う実装で、0.56.1 の
  `SKeybind` 照合とはコードパスが異なります。0.57.2 以外の 0.57.x は未検証です。
- 0.56.2 は 0.56.1 と同じアダプタでビルドできますが、実機検証はしていません。
- ドラッグ開始後にプラグインをロードした場合など、開始ボタンを観測できなかった
  ドラッグでは、保持ボタンの中から開始ボタンを推定します。複数ボタンを保持して
  いた場合は、実際の開始ボタンと異なるボタンの release で終了する可能性があります。
  ドラッグ中の unload/load は避けてください。
- グループ化されたウィンドウは専用の検証をしていません。
- **GUI 入力の end-to-end 検証は 0.3.0 では行っていません。** 特に 0.57.2 の
  キーボード追従は、ビルド・シンボル・単体テスト・コード上の入力経路に基づく
  検証で、実際のキー操作とウィンドウドラッグの組み合わせは未確認です。
