# movespace

Hyprland でウィンドウを掴んだままワークスペースを切り替えたとき、
掴んでいるウィンドウを切り替え先のワークスペースへ追従させるプラグインです。

既存のキーバインドやワークスペース切替、描画、アニメーション、Tiling/Floating の
配置処理を置き換えません。ウィンドウの移動には Hyprland 自身の
`CGlobalWindowController::moveWindowToWorkspace()` を使い、ドロップ時の配置は
Hyprland の `CDragStateController::dragEnd()` に任せます。

## 対象バージョン

- **ビルド・検証対象: Hyprland 0.56.1**
  - コミット: `5c9377c15f85c50648f35ca5a213754f95b93ca0`
  - ABI: `5c9377c15f85c50648f35ca5a213754f95b93ca0_aq_0.14_hu_0.14_hg_0.5_hc_0.1_hlg_0.6`
- 0.56.x 系を対象にした実装ですが、**0.56.1 以外のパッチ版は未検証**です。
- Hyprland のプラグイン ABI はコミット単位です。別の 0.56.x や 0.57 系で使う場合は、
  その Hyprland のヘッダに対して再ビルドしてください。バイナリの使い回しはできません。
- 0.57 系は対象外です。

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
- **キーボード切替**: Hyprland 0.56.1 では `CKeybindManager::ensureMouseBindState()` が
  キーイベントの先頭でドラッグを終了します。追従対象のワークスペース bind のときだけ
  この終了を保留し、ワークスペース切替後も同じドラッグを継続します。
  切替に成功した後は、ワークスペースキーの release と SUPER などの modifier release
  でもドラッグを終了しません。実際のマウスボタン release だけが Hyprland 標準の
  `dragEnd()` を実行します。切替が実際に起きなかった場合（同じワークスペース、
  無効な移動先など）は、キーイベントの終了時に通常どおりドラッグを終了します。
  `longPress` を指定した `workspace` bind は、タイマーが dispatcher を呼ぶまで
  ドラッグを保持します。タイマー発火前にキーを離した場合は標準どおり終了します。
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

## 設定

設定値はすべて `plugin:movespace:*` です。既定値は次の通りです。

| キー | 既定値 | 意味 |
| --- | --- | --- |
| `follow_keyboard` | `true` | キーボードでのワークスペース切替に追従 |
| `follow_scroll` | `true` | マウスホイールでのワークスペース切替に追従 |
| `follow_gesture` | `true` | タッチパッドのワークスペーススワイプに追従 |
| `follow_ipc` | `false` | IPC など入力以外のワークスペース切替に追従 |

### hyprlang（0.56.1 で検証）

```ini
# 絶対パスでプラグインを読み込む
plugin = /home/USER/.config/hypr/plugins/movespace.so

plugin {
    movespace {
        follow_keyboard = true
        follow_scroll = true
        follow_gesture = true
        follow_ipc = false
    }
}
```

サンプル: [`examples/movespace.conf`](examples/movespace.conf)

### Lua 設定

```lua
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
```

Lua 設定は 0.56 系の `hl.plugin.load` / `hl.config` を使う例です。初回読込時に
プラグインの設定キーが未登録と判定される場合は、プラグイン読込後に一度
設定を再読込してください。サンプル: [`examples/movespace.lua`](examples/movespace.lua)

### 実行中の変更

```sh
hyprctl keyword plugin:movespace:follow_ipc true
hyprctl getoption plugin:movespace:follow_ipc
```

## ビルド

必要なもの:

- Hyprland 0.56.1 の開発ヘッダ（`pkg-config --cflags hyprland` が通ること）
- CMake 3.19 以上
- C++26 対応コンパイラ（Hyprland 0.56.1 の Nix ビルドは GCC 16 系）
- pkg-config / pkgconf
- 実行時に `nm`（binutils）。`HyprlandAPI::findFunctionsByName()` が
  Hyprland 本体の動的シンボルを `nm` で列挙するため、Hyprland プロセスの
  `PATH` から `nm` を実行できる必要があります。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

生成物は `build/movespace.so` です。プラグインは Hyprland のヘッダだけを利用し、
Hyprland 本体やその依存ライブラリのシンボルはロード時に本体から解決します。
依存ライブラリの別バージョンにリンクして ABI がずれるのを避けるためです。

NixOS などで Hyprland を Nix 管理している場合は、**動作中の Hyprland と同じ
derivation の `dev` 出力**の `share/pkgconfig` を `PKG_CONFIG_PATH` に追加して
ビルドしてください。別バージョンの dev 出力を使うと ABI が一致しません。

```sh
export PKG_CONFIG_PATH=/path/to/hyprland-0.56.1-dev/share/pkgconfig
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

## 導入

```sh
mkdir -p ~/.config/hypr/plugins
install_tmp=$(mktemp ~/.config/hypr/plugins/.movespace.XXXXXX)
cp build/movespace.so "$install_tmp" &&
    mv -T "$install_tmp" ~/.config/hypr/plugins/movespace.so
```

上の設定例のように `plugin = /home/USER/.config/hypr/plugins/movespace.so` を
`hyprland.conf` に追加します。既存の `bind` / `bindm` / `gesture` を変更する必要は
ありません。設定後は Hyprland を再起動するか、設定を再読込してください。

一時的に試す場合:

```sh
hyprctl plugin load /absolute/path/to/movespace.so
hyprctl plugin list
hyprctl plugin unload /absolute/path/to/movespace.so
```

### ロード済みファイルを上書きしない

**ロード済みの `.so` に `cp` したり、そのファイルを再ビルドしてはいけません。**
`cp` がロード中の inode を切り詰めると、実行中のコードやデータのマッピングが
壊れて Hyprland がクラッシュする可能性があります。unload 後でも GNU unique
symbol によりマッピングが残ることがあるため、そのセッションで一度でも
ロードしたファイルは上書きしないでください。

インストール例は一時ファイルを作成してから rename するため、既存の inode を
直接上書きしません。ただし同じパスの再ロードでは古いバイナリが再利用される
場合があります。通常の更新はインストール後に Hyprland を再起動してください。

開発中に同じセッションで試す場合は、毎回 `mktemp` で未使用ファイルを作ります。
`build/movespace.so` 自体はロードせず、ビルド出力専用にしてください。

```sh
plugin_copy=$(mktemp /tmp/movespace.XXXXXXXX.so)
cp build/movespace.so "$plugin_copy" && echo "$plugin_copy"
```

コピー成功後、`hyprctl plugin list` で現在の版を確認し、ロード時に使った
正確なパスで古いプラグインを unload してから、`"$plugin_copy"` を load します。
**同じ版がすでにロードされていれば、再ロードは不要です。**
ドラッグ中に unload/load しないでください。

クラッシュ後の safe mode ではプラグインを自動的に再ロードせず、まずログと
原因を確認してください。ロード成功だけではドラッグ処理の安全性は確認できません。

## 実装上の根拠（Hyprland 0.56.1）

- ドラッグ状態: `Layout::CLayoutManager::dragController()` の
  `target()` / `mode()` / `dragThresholdReached()` / `draggingTiled()`
- ウィンドウ移動: `Desktop::globalWindowController()->moveWindowToWorkspace()`
- ワークスペース切替通知: `Event::bus()->m_events.workspace.active`
- 標準のドロップ処理: `Layout::CLayoutManager::endDragTarget()` →
  `Layout::Supplementary::CDragStateController::dragEnd()`
- キー入力でドラッグが終了する挙動: `CKeybindManager::ensureMouseBindState()`
- キー bind 後のドラッグ閾値クリア:
  `CKeybindManager::handleKeybinds()` →
  `CDragStateController::resetDragThresholdReached()`
- ドラッグ開始（開始ボタンとドラッグ寿命の確定）:
  `CLayoutManager::beginDragTarget()`
- ワークスペース切替時のマウスボタン解放:
  `CMonitor::changeWorkspace()` → `CInputManager::releaseAllMouseButtons()`

キーボード追従では、`follow_keyboard` が有効で `MBIND_MOVE` のドラッグが存在する
ときに `ensureMouseBindState()` のドラッグ終了を保留します。対象は次の場合です。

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
modifier だけを押して離した場合、リサイズ、follow 無効時は `ensureMouseBindState()`
をそのまま呼びます。ただし、ワークスペース切替が成立した時点でドラッグ中だった
場合は、follow の有無にかかわらず開始ボタンを記録し、その release で標準の
`dragEnd()` を実行します（Hyprland の保持ボタン一覧が既にクリアされているため）。

`handleKeybinds()` は key / scroll bind の実行後にドラッグ閾値をクリアします。
入力経路の追従でドラッグを継続した場合は、このクリアだけをスキップして
`dragThresholdReached()` と Tiling のドラッグ状態を維持します。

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

### フック

入力経路の識別とキーボード追従のため、`HyprlandAPI::findFunctionsByName()` と
`HyprlandAPI::createFunctionHook()` で次の関数をフックします。

- `CKeybindManager::onKeyEvent`
- `CKeybindManager::ensureMouseBindState`
- `CInputManager::onMouseWheel`
- `CInputManager::onSwipeBegin` / `onSwipeUpdate` / `onSwipeEnd`
- `CLayoutManager::moveMouse`
- `CLayoutManager::beginDragTarget`
- `CDragStateController::resetDragThresholdReached`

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
- マルチキー bind や catch-all bind の一致判定は、実際の bind 解決を完全に再現して
  いません。追従対象と判定してドラッグ終了を保留したが実際には切り替わらなかった
  場合、キーイベント終了時に標準のドラッグ終了へ戻します。
- ドラッグ開始後にプラグインをロードした場合など、開始ボタンを観測できなかった
  ドラッグでは、保持ボタンの中から開始ボタンを推定します。複数ボタンを保持して
  いた場合は、実際の開始ボタンと異なるボタンの release で終了する可能性があります。
  ドラッグ中の unload/load は避けてください。
- グループ化されたウィンドウは専用の検証をしていません。
- 0.56.1 以外のバージョンは未検証です。特に 0.57 系は対象外です。

## 検証状況

- ビルド: Hyprland 0.56.1 の dev ヘッダ、GCC 16.2.0、CMake 4.4.4 で成功。
- 単体テスト: 入力コンテキストのネスト復元、スコープ終了後の IPC 判定、
  キーボード追従の保留状態（保留のみ / 追従成功 / 追従失敗時の終了復元）に加え、
  modifier prefix、ワークスペースキー押下、追従後のワークスペースキー release、
  SUPER release、2 つ目のワークスペースキー、無関係キー、中断した modifier、
  release bind、long-press bind の遅延発火、開始ボタンの追跡（複数保持ボタンの
  release で終了しないこと）を `ctest` で 1/1 成功。
- 実機: 動作中の Hyprland 0.56.1 で、ロード済みの 0.2.1 をアンロードし、
  別名の `movespace-0.2.2.so` から 0.2.2 をロード。`hyprctl plugin list` で
  Version 0.2.2、4 つの設定値の登録と `hyprctl getoption` の既定値を確認。
  9 個のフックがすべてインストールできたことも、このロード成功で確認しています。
- GUI 入力: 0.2.2 では実キーを使った end-to-end 検証を行っていません。
  0.2.1 時点で、一時的な headless 出力に隔離したテストウィンドウを
  `zwlr_virtual_pointer_v1` でドラッグしてポインタ追従までは確認しましたが、
  `zwp_virtual_keyboard_v1` の SUPER+1 注入は Hyprland の dynamic keyboard
  permission に拒否されました。そのため、**キーボード切替、キー release 後の
  ドラッグ維持、複数ボタン、follow 無効時の release は実機 end-to-end 未確認**
  です。既存ウィンドウは動かしていません。この部分は上記の単体テストと
  Hyprland 0.56.1 の入力経路に基づく検証です。
