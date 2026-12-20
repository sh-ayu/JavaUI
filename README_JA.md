<img src="assets/icon.png" width="84" alt="">

# JavaUI

[English](README.md) · [リリース](https://github.com/sh-ayu/JavaUI/releases) · [変更履歴](CHANGELOG.md)

統合版で、Java版に近いメニューとインベントリ操作を使えるWindows向けクライアントModです。ワールドの作成、サーバーの選択、ゲームルールの編集、リソースパックの並べ替えを同じ画面構成で操作できます。

**対象環境**　Minecraft Bedrock 1.26.60.05 / Windows x64 / LeviLamina Client 26.60 系（ビルド時 26.60.10）

**おすすめの併用Mod**　チャットも揃えるなら [JavaChat](https://github.com/sh-ayu/JavaChat)、ローカルワールドで「完了」を押したときにリソースパックを反映したい場合は [PackPriorityOverride](https://github.com/sh-ayu/PackPriorityOverride)（PPO）v0.3.0-beta.1 以降を使えます。どちらも別配布で、JavaUI単体でも動作します。

![ワールドに入るときの地形読み込み画面](assets/loading.png)

## 導入

1. ゲームを終了し、リリースから `JavaUI-client-windows-x64.zip` をダウンロードします。
2. ZIP内の `JavaUI` フォルダーを対象インスタンスの `mods` に展開します。`mods/JavaUI/JavaUI.dll` と `mods/JavaUI/resource_packs/JavaUI_Pack/` があることを確認してください。
3. LeviLauncherで起動します。メニューを統合版に戻したい場合は **F9** を押します。もう一度押すと切り替わります。

更新時は `mods/JavaUI/config/` と `mods/JavaUI/data/` を残してください。起動できない場合は、ゲーム終了後に `JavaUI` フォルダーを `mods` の外に移すと無効化できます。

## 設定と操作

ゲーム内の JavaUI Settings または `mods/JavaUI/config/config.json` で調整できます。設定ファイルを直接編集する場合はゲームを終了してください。

| 項目 | 操作・初期設定 |
| --- | --- |
| メニュー | モダン（1.20.5以降）。クラシックは一時休止中です。以前の設定値は保持されます。 |
| ワールド新規作成 | シード、難易度、スーパーフラット、ゲームルール、ビヘイビアーパック |
| マルチプレイ | サーバー一覧、応答時間、接続と切断。Tab長押しでプレイヤー一覧 |
| HUD | ボスバー、ステータス効果、スコアボード、オフハンドを表示。ホットバー、体力などのステータスバー、経験値バー、手持ちアイテム名の置き換えは初期状態でオフ |
| インベントリ | スロットにカーソルを合わせ、ホットバーキーで交換、Fでオフハンドと交換。ダブルクリックで同種を回収 |
| ドロップ | 捨てるキーで1個、Ctrlとの同時押しで1スタック。ホットバーと捨てるキーは統合版の割り当てに従います |

## 互換性と制限

- 「データパック」で選べるのは統合版のビヘイビアーパックです。Java版のデータパックは読み込めません。アドオンのリソース側は `resource_packs`、ビヘイビアー側は `behavior_packs` に導入してください。依存パックの動作はアドオンによって異なります。
- 実験的な機能は統合版の作成画面で設定します。その画面に移るとJavaUIで入力した作成条件は引き継がれません。
- ワールドを出ずに反映するには、PPO を導入し、PPO の `config/config.json` で `hotReload.allowExternalRestack` と `hotReload.diagComposeTrace` を `true` にしてゲームを再起動します。この即時反映は実験機能で、ローカルワールド限定です。サーバー接続中や、PPO が無い・依頼を受け付けなかった場合は、ワールドに入り直すと反映されます。
- MercuryUIを検出した場合、既定ではメニュー表示をそちらに任せます。HUDなどは個別に設定できます。
- サーバー一覧や最近のワールド情報が設定ファイルに含まれる場合があります。不具合報告で共有する前に取り除いてください。

ビルド方法は [英語版の手順](README.md#build) を参照してください。[MIT License](LICENSE)。本Modは非公式で、MojangやMicrosoftの承認・提供を受けた製品ではありません。
