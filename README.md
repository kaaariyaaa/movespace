# movespace

Hyprland でウィンドウを掴んだままワークスペースを切り替えると、そのウィンドウも切り替え先へ移動するプラグインです。既存のキーバインドやウィンドウの配置方法は変更する必要がありません。

## デモ

1. `SUPER + 左クリック` など、普段の操作でウィンドウを掴みます。
2. 掴んだままキーボード、スクロール、ジェスチャでワークスペースを切り替えます。
3. マウスボタンを離すと、Hyprland の標準処理でウィンドウが配置されます。

Tiling と Floating の両方に対応する設計です。連続したワークスペース切替やモニターをまたぐ移動にも対応していますが、v0.3.0 の GUI 操作は未検証です。

## 対応バージョン

| Hyprland | ビルド・ABI 検証 | GUI 操作 |
| --- | --- | --- |
| 0.57.2 | 済 | 未検証 |
| 0.56.1 | 済 | 未検証 |

上記以外のパッチ版は検証対象外です。0.58 以降には対応していません。

実行中の Hyprland と同じコミットの開発ヘッダを使ってビルドしてください。ABI が一致しない場合、プラグインはロードを拒否します。

詳しくは [検証結果](docs/testing.md) を参照してください。

## インストール

### Nix / NixOS

`flake.nix` に追加します。

```nix
inputs.movespace = {
  url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
  inputs.nixpkgs.follows = "nixpkgs";
};
```

Home Manager の設定例（nixpkgs の Hyprland を使う場合）:

```nix
{ inputs, pkgs, ... }:
let
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs;
    hyprland = pkgs.hyprland;
  };
in
{
  home.packages = [ pkgs.binutils ];

  wayland.windowManager.hyprland = {
    enable = true;
    package = null;
    portalPackage = null;
    plugins = [ "${movespace}/lib/movespace.so" ];
  };
}
```

この例は NixOS 側で `programs.hyprland.enable = true;` を設定し、`pkgs.hyprland` を使う場合のものです。別の Hyprland パッケージを使う場合は、そのパッケージを `mkMovespace` に渡してください。

- [Hyprland flake を使う設定例](examples/nixos-hyprland-flake.nix)
- [認証・overlay・ビルドの詳細](docs/installation.md)

### 手動

必要なもの: 対象 Hyprland の開発ヘッダ、CMake 3.19 以上、C++26 対応コンパイラ、pkg-config、binutils（実行中の Hyprland の PATH に `nm` が必要）。

```sh
git clone git@github.com:kaaariyaaa/movespace.git
cd movespace
git checkout v0.3.0
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure

mkdir -p ~/.config/hypr/plugins
install_tmp=$(mktemp ~/.config/hypr/plugins/.movespace.XXXXXX)
cp build/movespace.so "$install_tmp" &&
    mv -T "$install_tmp" ~/.config/hypr/plugins/movespace.so
```

下の設定例を追加し、Hyprland を再起動してください。ロード済みの `.so` を直接上書きするとクラッシュする可能性があります。

## 設定

| 設定 | 既定値 | 追従する操作 |
| --- | --- | --- |
| `follow_keyboard` | `true` | キーボード |
| `follow_scroll` | `true` | スクロール |
| `follow_gesture` | `true` | タッチパッドのスワイプ |
| `follow_ipc` | `false` | IPC（`hyprctl dispatch workspace` など） |

### hyprlang

```ini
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

### Lua

```lua
hl.plugin.load("/home/USER/.config/hypr/plugins/movespace.so")

hl.config({
    plugin = {
        movespace = {
            follow_keyboard = true,
            follow_scroll = true,
            follow_gesture = true,
            follow_ipc = false,
        },
    },
})
```

Nix の `plugins` でロードする場合は、上記のロード行を重ねて指定する必要はありません。Lua で初回ロード時に設定キーが未登録と表示された場合は、設定を再読み込みしてください。

## 制約

- Special workspace には追従しません。
- キーボード操作は `workspace` dispatcher の bind が対象です。IPC 経由の切替は `follow_ipc` に従います。
- 複雑なキーバインドや複数ボタンの操作には制約があります。
- グループ化されたウィンドウは専用の検証を行っていません。
- ドラッグ中にプラグインをロード・アンロードしないでください。

詳しい動作と制約は [実装の詳細](docs/implementation.md) を参照してください。

## ライセンス

ライセンスは未指定です。
