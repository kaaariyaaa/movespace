# インストールの詳細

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

サンプル: [`examples/movespace.conf`](../examples/movespace.conf)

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
設定を再読込してください。サンプル: [`examples/movespace.lua`](../examples/movespace.lua)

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

Home Manager モジュールの例: [`examples/nixos-home-manager.nix`](../examples/nixos-home-manager.nix)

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

Home Manager モジュールの例: [`examples/nixos-hyprland-flake.nix`](../examples/nixos-hyprland-flake.nix)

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
