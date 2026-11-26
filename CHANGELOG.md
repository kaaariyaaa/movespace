# Changelog

## 0.3.0

- Hyprland 0.57.2 に対応。0.57 系で移動した内部クラス
  (`Keybinds::CKeybindManager`、`Workspace::CHLWorkspace`、
  `desktop/view/window/Window.hpp`) に合わせたアダプタを追加。
- 0.57 系のキーボード追従を `CLayoutManager::endDragTarget` のフックで実装。
  `Keybinds::mgr()->registry()` / `inputState()` から `workspace` bind を照合し、
  対象のキーイベント中だけドラッグ終了を保留する。
- 0.56.1 向けの既存実装を維持。CMake が `pkg-config` の Hyprland バージョンから
  0.56 / 0.57 アダプタを選択する。
- Nix flake を追加。`lib.mkMovespace`、overlay、`packages`、`checks`、
  `devShells` を提供し、利用者の Hyprland と同じ derivation からビルドできる。
- Home Manager / NixOS 向けの導入例と、private リポジトリを SSH で flake input に
  する手順を追加。
- Nix store の不変パスを使うことで、ロード済み `.so` の上書きを避ける導線を追加。
- ビルド検証: Hyprland 0.57.2 / 0.56.1、`nix flake check`、CTest 1/1。

## 0.2.2

- 同一セッションでロード済みのプラグインを上書きしないよう、インストール手順を
  一時ファイル + rename に変更。
- long-press bind と複数ボタン保持時のドラッグ寿命を修正。
- キーボード追従後の数字キー / SUPER release でドラッグが終了しないよう修正。

## 0.2.1

- キーボードでワークスペースを切り替えた後もドラッグを維持するよう修正。
- 入力コンテキストとキーボード追従の回帰テストを追加。

## 0.2.0

- キーボード / スクロール / ジェスチャ / IPC の操作元別設定を追加。
- モニター跨ぎのドラッグアンカー補正を追加。
