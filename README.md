# movespace

Hyprland でウィンドウを掴んだままワークスペースを切り替えたとき、
掴んでいるウィンドウを切り替え先のワークスペースへ追従させるプラグインです。

既存のキーバインドやワークスペース切替、描画、アニメーション、Tiling/Floating の
配置処理を置き換えません。ウィンドウの移動には Hyprland 自身の
`CGlobalWindowController::moveWindowToWorkspace()` を使い、ドロップ時の配置は
Hyprland の `CDragStateController::dragEnd()` に任せます。

## 対象バージョン

| Hyprland | 状態 | コミット | ABI |
| --- | --- | --- | --- |
| **0.57.2** | ビルド・ABI 検証済み | `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947` | `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947_aq_0.16_hu_0.14_hg_0.6_hc_0.1_hlg_0.6` |
| **0.56.1** | ビルド・ABI 検証済み | `5c9377c15f85c50648f35ca5a213754f95b93ca0` | `5c9377c15f85c50648f35ca5a213754f95b93ca0_aq_0.14_hu_0.14_hg_0.5_hc_0.1_hlg_0.6` |

- 0.57 系は 0.57.2、0.56 系は 0.56.1 で確認しています。同じ系列のパッチ版
  （0.57.0 / 0.57.1 / 0.56.0 / 0.56.2 など）は同じアダプタでビルドできる想定ですが、
  このリポジトリでは実機・ビルドとも未確認です。
- 0.58 以降は対象外です。Hyprland の内部ヘッダやシンボルが変わった場合は、
  そのバージョン用のアダプタを追加する必要があります。
- **Hyprland のプラグイン ABI はコミット単位です。** 別のコミットの Hyprland で
  ビルドした `.so` を使い回すことはできません。プラグインは起動時に
  `__hyprland_api_get_hash()` と `__hyprland_api_get_client_hash()` を比較し、
  不一致ならロードを拒否します。
- 固定の配布バイナリは提供しません。Nix でも手動ビルドでも、**実際に使う
  Hyprland のヘッダ**に対してビルドしてください。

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

## 設定

設定値はすべて `plugin:movespace:*` です。既定値は次の通りです。

| キー | 既定値 | 意味 |
| --- | --- | --- |
| `follow_keyboard` | `true` | キーボードでのワークスペース切替に追従 |
| `follow_scroll` | `true` | マウスホイールでのワークスペース切替に追従 |
| `follow_gesture` | `true` | タッチパッドのワークスペーススワイプに追従 |
| `follow_ipc` | `false` | IPC など入力以外のワークスペース切替に追従 |

### hyprlang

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

## Nix / NixOS からの導入

NixOS では、**動作中の Hyprland と同じ derivation** からプラグインをビルドする
必要があります。このリポジトリの flake は、そのための `lib.mkMovespace`、
overlay、パッケージを提供します。

```nix
inputs.movespace.lib.mkMovespace {
  inherit pkgs;
  hyprland = <実際にセッションで使う Hyprland パッケージ>;
}
```

`hyprland` を省略すると `pkgs.hyprland` を使います。生成される
`$out/lib/movespace.so` は、渡した Hyprland の dev ヘッダと依存ライブラリに
対してビルドされます。**nixpkgs の `pkgs.hyprland` と Hyprland flake の
`packages.<system>.hyprland` は別 derivation です。** セッションで使う方と
同じものを渡してください。

### 1. リポジトリを flake input に追加する

リポジトリは private のままです。Nix の flake input には SSH URL を使うのが
確実です。トークンを `flake.nix` や NixOS 設定に直書きしないでください。

```nix
inputs.movespace = {
  url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
  inputs.nixpkgs.follows = "nixpkgs";
};
```

- `git+ssh://` は、Nix を実行するユーザーの SSH 鍵 / ssh-agent を使います。
  `nixos-rebuild` は通常 root で動くため、root から GitHub に読める鍵
  （read-only deploy key など）が必要です。
- HTTPS を使う場合、private リポジトリには認証が必要です。Nix の
  `access-tokens = github.com=<token>` を**システムの `nix.conf`** に置く方法は
  ありますが、このリポジトリの設定ファイルや `flake.nix` には書かないでください。
- `github:kaaariyaaa/movespace` の短縮形は、認証設定がない private リポジトリでは
  失敗します。
- flake input の取得はビルド時ではなく Nix クライアントが行います。リモートの
  Nix daemon やビルドマシンを使う場合は、そのマシンにも同じ読み取り権限が必要です。

### 2. nixpkgs の Hyprland を使う場合（最小例）

NixOS 側:

```nix
programs.hyprland.enable = true;
# programs.hyprland.package は既定で pkgs.hyprland。
# 別の Hyprland を使う場合は、下の Home Manager 例と同じ値を明示する。
environment.systemPackages = with pkgs; [
  binutils # plugin が Hyprland 本体のシンボルを nm で探すため
];
```

Home Manager 側:

```nix
{ inputs, pkgs, ... }:
let
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs;
    hyprland = pkgs.hyprland;
  };
in
{
  wayland.windowManager.hyprland = {
    enable = true;

    # NixOS の programs.hyprland がコンポジタを提供する場合。
    # Home Manager に Hyprland も管理させるなら package = pkgs.hyprland; にする。
    package = null;
    portalPackage = null;

    plugins = [
      "${movespace}/lib/movespace.so"
    ];
  };
}
```

`package = null` を使わず Home Manager に Hyprland を管理させる場合は、
NixOS の `programs.hyprland.package` と Home Manager の
`wayland.windowManager.hyprland.package` を**同じ `pkgs.hyprland`** にしてください。
片方だけ別 derivation にすると ABI が一致しません。

Home Manager モジュールの例: [`examples/nixos-home-manager.nix`](examples/nixos-home-manager.nix)

### 3. Hyprland flake を使う場合

`inputs.hyprland` を使う場合は、NixOS と Home Manager の両方に同じパッケージを
渡し、プラグインもそのパッケージからビルドします。

```nix
inputs.hyprland.url = "github:hyprwm/Hyprland";
inputs.hyprland.inputs.nixpkgs.follows = "nixpkgs";

inputs.movespace = {
  url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
  inputs.nixpkgs.follows = "nixpkgs";
};
```

```nix
{ inputs, pkgs, ... }:
let
  system = pkgs.stdenv.hostPlatform.system;
  hyprland = inputs.hyprland.packages.${system}.hyprland;
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs hyprland;
  };
in
{
  # NixOS モジュール側
  programs.hyprland.package = hyprland;

  # Home Manager モジュール側
  wayland.windowManager.hyprland.package = hyprland;
  wayland.windowManager.hyprland.plugins = [
    "${movespace}/lib/movespace.so"
  ];
}
```

`inputs.hyprland.inputs.nixpkgs.follows = "nixpkgs"` を指定しない場合、
Hyprland flake が別の nixpkgs を使います。その場合は `movespace` をビルドする
`pkgs` も Hyprland flake 側の nixpkgs に合わせる必要があります。単純に
`pkgs.hyprland` と混在させないでください。

Home Manager モジュールの例: [`examples/nixos-hyprland-flake.nix`](examples/nixos-hyprland-flake.nix)

### overlay を使う場合

```nix
nixpkgs.overlays = [
  inputs.movespace.overlays.default
];

# pkgs.movespace が pkgs.hyprland に対してビルドされる。
```

Hyprland flake の overlay も併用する場合は、`final.hyprland` がセッションで使う
Hyprland になるように overlay の順序と `follows` を確認してください。

### Nix でビルドだけ確認する

```sh
nix build
ls -l result/lib/movespace.so
```

この `nix build` は flake の nixpkgs（現在は Hyprland 0.57.2）に対する
サニティビルドです。実際に導入するときは、必ず上記の `mkMovespace` に
**自分のセッションの Hyprland** を渡してください。

0.56.1 など別の nixpkgs で確認する例:

```sh
nix build \
  --override-input nixpkgs github:NixOS/nixpkgs/f13ff45afd1bb73e640eaa08a7066dbed07e3238 \
  --no-update-lock-file
```

### Nix の store パスと上書き

Nix が作る `movespace.so` は `/nix/store/...-movespace-0.3.0/lib/movespace.so`
のような不変パスに置かれます。ソースやバージョンが変わると store パスも変わるため、
ロード済みの古い inode を新しいビルドで上書きしません。Home Manager の設定も
新しい store パスを指すようになります。

ただし、**実行中のセッションで `hyprctl plugin load` したパスを、同じセッション中に
別の `.so` で置き換えないでください。** 新しい store パスを読み込む場合も、
設定を反映するには Hyprland を再起動するのが安全です。`~/.config` などに
コピーして使う場合は、下記の「ロード済みファイルを上書きしない」を守ってください。

## 手動ビルド

必要なもの:

- 対象 Hyprland の開発ヘッダ（`pkg-config --cflags hyprland` が通ること）
- CMake 3.19 以上
- C++26 対応コンパイラ
- pkg-config / pkgconf
- 実行時に `nm`（binutils）。`HyprlandAPI::findFunctionsByName()` が
  Hyprland 本体の動的シンボルを `nm` で列挙するため、Hyprland プロセスの
  `PATH` から `nm` を実行できる必要があります。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

CMake は `pkg-config --modversion hyprland` を見て、0.57 以降なら 0.57 用
アダプタ、それ以前なら 0.56 用アダプタを選びます。

生成物は `build/movespace.so` です。プラグインは Hyprland のヘッダだけを利用し、
Hyprland 本体やその依存ライブラリのシンボルはロード時に本体から解決します。
依存ライブラリの別バージョンにリンクして ABI がずれるのを避けるためです。

NixOS などで Hyprland を Nix 管理している場合は、**動作中の Hyprland と同じ
derivation の `dev` 出力**の `share/pkgconfig` を `PKG_CONFIG_PATH` に追加して
ビルドしてください。別バージョンの dev 出力を使うと ABI が一致しません。

```sh
export PKG_CONFIG_PATH=/path/to/hyprland-0.57.2-dev/share/pkgconfig
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

flake の開発シェルを使う場合:

```sh
nix develop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## 手動導入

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

## 検証状況

- `nix flake check`: 成功（Hyprland 0.57.2 の Nix パッケージビルドと CTest）。
- `nix build`（Hyprland 0.57.2）: 成功。
- Hyprland 0.56.1 の dev ヘッダ / GCC 15.3.0 での手動 CMake ビルド: 成功。
- `ctest`: 1/1 成功（入力コンテキスト、キーボード追従の保留状態、modifier prefix、
  release bind、long-press、開始ボタン追跡）。
- ABI: 0.57.2 ビルドのプラグインに `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`
  を含むクライアントハッシュが埋め込まれることを確認。0.56.1 ビルドも
  `5c9377c15f85c50648f35ca5a213754f95b93ca0` を含みます。
- フックシンボル: 0.57.2 の `.Hyprland-wrapped` に
  `Keybinds::CKeybindManager::onKeyEvent`、`CLayoutManager::endDragTarget`、
  `CInputManager::onMouseWheel`、swipe 系、`CLayoutManager::moveMouse`、
  `beginDragTarget`、`resetDragThresholdReached` が動的シンボルとして存在することを
  `nm -D` で確認。0.56.1 では `ensureMouseBindState` も存在します。
- GUI 入力: 未検証。ローカルの NixOS 設定変更、実行中セッションへのプラグイン
  ロード、ウィンドウ操作は 0.3.0 の作業では行っていません。
