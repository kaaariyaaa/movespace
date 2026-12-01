# 検証結果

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
