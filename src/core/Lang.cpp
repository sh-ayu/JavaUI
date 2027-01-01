#include "core/Lang.h"

#include <atomic>
#include <cctype>

namespace javaui {
namespace {

struct LangEntry {
    std::string_view key;
    std::string_view en;
    std::string_view ja;
    std::string_view zhHans;
    std::string_view zhHant;
};

// Vanilla keys: Java 26.3 official translations (en text kept as JavaUI already showed it).
// "javaui.*" keys: JavaUI's own labels, translated for this mod.
constexpr LangEntry kEntries[] = {
    // Title screen
    {"menu.singleplayer", "Singleplayer", "シングルプレイ", "单人游戏", "單人遊戲"},
    {"menu.multiplayer", "Multiplayer", "マルチプレイ", "多人游戏", "多人遊戲"},
    {"menu.options", "Options...", "設定…", "选项…", "選項..."},
    {"menu.quit", "Quit Game", "終了", "退出游戏", "離開遊戲"},
    {"javaui.menu.vanilla_ui", "Vanilla Bedrock UI", "統合版の標準UI", "基岩版原版界面", "基岩版原版介面"},
    {"javaui.menu.vanilla_ui_hint", "F9: Vanilla UI", "F9: 統合版の標準UI", "F9: 基岩版原版界面", "F9: 基岩版原版介面"},

    // Death screen
    {"deathScreen.title", "You Died!", "死んでしまった！", "你死了！", "你死了！"},
    {"deathScreen.title.hardcore", "Game Over!", "ゲームオーバー！", "游戏结束！", "遊戲結束！"},
    {"deathScreen.respawn", "Respawn", "リスポーン", "重生", "重生"},
    {"deathScreen.spectate", "Spectate World", "ワールドを観覧", "旁观世界", "旁觀世界"},
    {"deathScreen.titleScreen", "Title Screen", "タイトル画面", "标题屏幕", "標題畫面"},
    {"deathScreen.quit.confirm", "Are you sure you want to quit?", "終了しますか？", "你确定要退出吗？", "您確定要離開了嗎？"},
    {"selectWorld.deleteQuestion", "Are you sure you want to delete this world?", "このワールドを削除しますか？", "你确定要删除这个世界吗？", "你確定要刪除這個世界嗎？"},
    {"selectWorld.deleteWarning", "'%s' will be lost forever! (A long time!)", "「%s」は完全に削除され、復元ができなくなります。", "“%s”将会永久消失！（真的很久！）", "「%s」將會永遠消失！（非常久！）"},
    {"selectWorld.deleteButton", "Delete", "削除", "删除", "刪除"},
    {"selectWorld.resource_load", "Preparing Resources...", "リソースを準備中…", "准备资源中…", "正在準備資源..."},

    // Pause screen
    {"menu.game", "Game Menu", "ゲームメニュー", "游戏菜单", "遊戲選單"},
    {"menu.returnToGame", "Back to Game", "ゲームに戻る", "回到游戏", "繼續遊戲"},
    {"menu.returnToMenu", "Save and Quit to Title", "セーブしてタイトルへ戻る", "保存并退回到标题屏幕", "儲存並回到標題畫面"},
    {"menu.disconnect", "Disconnect", "切断", "断开连接", "中斷連線"},
    {"javaui.menu.vanilla_pause", "Vanilla Pause", "標準のポーズ画面", "原版暂停菜单", "原版暫停選單"},

    // Loading / saving / connecting
    {"menu.savingLevel", "Saving world", "ワールドを保存中", "保存世界中", "正在儲存世界"},
    {"connect.connecting", "Connecting to the server...", "サーバーに接続中…", "正在连接至服务器…", "正在連線到伺服器..."},
    {"multiplayer.downloadingTerrain", "Loading terrain...", "地形情報を読み込み中…", "加载地形中…", "正在載入地形..."},

    // Disconnected screen
    {"javaui.createWorld.busy", "World creation is busy. Try again shortly.", "現在ワールドを作成できません。少し待って再試行してください。", "暂时无法创建世界，请稍后重试。", "暫時無法建立世界，請稍後再試。"},
    {"connect.failed", "Failed to connect to the server", "サーバーへの接続に失敗しました", "无法连接至服务器", "與伺服器連線失敗"},
    {"disconnect.lost", "Connection Lost", "接続を維持できません", "连接已丢失", "失去連線"},
    {"multiplayer.disconnect.generic", "Disconnected", "切断されました", "连接中断", "連線中斷"},
    {"gui.toMenu", "Back to Server List", "サーバーリストへ戻る", "返回到服务器列表", "返回伺服器清單"},
    {"multiplayer.disconnect.server_full", "The server is full!", "サーバーは満員です", "服务器已满！", "伺服器已滿！"},
    {"disconnect.timeout", "Timed out", "タイムアウトしました", "连接超时", "連線逾時"},
    {"multiplayer.status.cannot_connect", "Can't connect to server", "サーバーに接続できません", "无法连接至服务器", "無法連線到伺服器"},
    {"selectWorld.incompatible.title", "Incompatible version", "互換性のないバージョン", "版本不兼容", "版本不相容"},
    {"multiplayer.disconnect.duplicate_login", "You logged in from another location", "あなたは別の場所で既にログインしています", "你已在异地登录", "您已從其他位置登入"},
    {"multiplayer.disconnect.not_whitelisted", "You are not white-listed on this server!", "あなたはこのサーバーのホワイトリストに含まれていません", "你不在此服务器的白名单中！", "你不在這個伺服器的白名單中！"},
    {"multiplayer.disconnect.kicked", "Kicked by an operator", "管理者に退出させられました", "被管理员踢出游戏", "已被管理員踢出"},
    {"multiplayer.disconnect.idling", "You have been idle for too long!", "無操作時間が長すぎました", "你的未操作时间过长！", "您的閒置時間過長！"},
    {"multiplayer.disconnect.server_shutdown", "Server closed", "サーバーが閉鎖されました", "服务器已关闭", "伺服器已關閉"},
    {"multiplayer.disconnect.banned", "You are banned from this server.", "このサーバーへのアクセスは禁止されています", "你已被此服务器封禁", "您已經被這個伺服器封鎖"},

    // Multiplayer
    {"multiplayer.title", "Play Multiplayer", "マルチプレイで遊ぶ", "多人游戏", "進行多人遊戲"},
    {"selectServer.select", "Join Server", "サーバーに接続", "加入服务器", "加入伺服器"},
    {"selectServer.direct", "Direct Connection", "ダイレクト接続", "直接连接", "直接連線"},
    {"selectServer.add", "Add Server", "サーバーを追加", "添加服务器", "新增伺服器"},
    {"selectServer.edit", "Edit", "編集", "编辑", "編輯"},
    {"selectServer.delete", "Delete", "削除", "删除", "刪除"},
    {"selectServer.deleteQuestion", "Are you sure you want to remove this server?", "このサーバーを削除しますか？", "你确定要删除此服务器吗？", "你確定要移除這個伺服器嗎？"},
    {"selectServer.deleteWarning", "'%s' will be lost forever! (A long time!)", "「%s」は完全に削除され、二度と元に戻せません！", "“%s”将会永久消失！（真的很久！）", "「%s」將會永遠消失！（非常久！）"},
    {"selectServer.deleteButton", "Delete", "削除", "删除", "刪除"},
    {"selectServer.refresh", "Refresh", "更新", "刷新", "重新整理"},
    {"multiplayer.status.pinging", "Pinging...", "応答待機中…", "检测中…", "Pinging..."},
    {"addServer.title", "Edit Server Info", "サーバー情報の編集", "编辑服务器信息", "編輯伺服器資訊"},
    {"addServer.enterName", "Server Name", "サーバー名", "服务器名称", "伺服器名稱"},
    {"addServer.enterIp", "Server Address", "サーバーアドレス", "服务器地址", "伺服器位址"},

    // Singleplayer
    {"selectWorld.title", "Select World", "ワールドを選択", "选择世界", "選擇世界"},
    {"selectWorld.select", "Play Selected World", "選択したワールドで遊ぶ", "进入选中的世界", "進入所選的世界"},
    {"selectWorld.create", "Create New World", "ワールド新規作成", "创建新的世界", "建立新的世界"},
    {"selectWorld.newWorld", "New World", "新規ワールド", "新的世界", "新的世界"},
    {"selectWorld.enterName", "World Name", "ワールド名", "世界名称", "世界名稱"},
    {"selectWorld.gameMode", "Game Mode", "ゲームモード", "游戏模式", "遊戲模式"},
    {"selectWorld.gameMode.survival", "Survival", "サバイバル", "生存", "生存"},
    {"selectWorld.gameMode.hardcore", "Hardcore", "ハードコア", "极限", "極限"},
    {"selectWorld.gameMode.creative", "Creative", "クリエイティブ", "创造", "創造"},
    {"options.difficulty", "Difficulty", "難易度", "难度", "難易度"},
    {"options.difficulty.peaceful", "Peaceful", "ピースフル", "和平", "和平"},
    {"options.difficulty.easy", "Easy", "イージー", "简单", "簡單"},
    {"options.difficulty.normal", "Normal", "ノーマル", "普通", "普通"},
    {"options.difficulty.hard", "Hard", "ハード", "困难", "困難"},
    {"options.difficulty.hardcore", "Hardcore", "ハードコア", "极限", "極限"},
    {"selectWorld.allowCommands.new", "Allow Commands", "コマンドの許可", "允许命令", "允許指令"},
    {"selectWorld.mapType", "World Type", "ワールドタイプ", "世界类型", "世界類型"},
    {"generator.minecraft.normal", "Default", "デフォルト", "默认", "預設"},
    {"generator.minecraft.flat", "Superflat", "スーパーフラット", "超平坦", "超平坦"},
    {"selectWorld.customizeType", "Customize", "カスタマイズ", "自定义", "自訂"},
    // Superflat customization (Java 1.21.11 CreateFlatWorldScreen / PresetFlatWorldScreen; en from the 1.21.11
    // jar, ja/zh from Java's lang files)
    {"createWorld.customize.flat.title", "Superflat Customization", "スーパーフラットのカスタマイズ", "自定义超平坦世界", "自訂超平坦世界"},
    {"createWorld.customize.flat.tile", "Layer Material", "地層の構成物", "各层的材料", "地層組成"},
    {"createWorld.customize.flat.height", "Height", "高さ", "高度", "高度"},
    {"createWorld.customize.flat.removeLayer", "Remove Layer", "地層を削除", "移除层面", "移除地層"},
    {"createWorld.customize.flat.layer.top", "Top - %s", "最上層 - %s", "顶层 - %s", "頂層 - %s"},
    {"createWorld.customize.flat.layer.bottom", "Bottom - %s", "最下層 - %s", "底层 - %s", "底層 - %s"},
    {"createWorld.customize.flat.layer", "%s", "%s", "%s", "%s"},
    {"createWorld.customize.presets", "Presets", "プリセット", "预设", "方案集"},
    {"createWorld.customize.presets.title", "Select a Preset", "プリセットの選択", "选择一种预设", "選擇一種方案"},
    {"createWorld.customize.presets.share", "Want to share your preset with someone? Use the box below!", "プリセットを共有する場合、この入力欄をご使用ください", "想要与别人分享你的预设方案吗？使用下面的输入框吧！", "想與人分享您的地形方案嗎？請使用下方的文字框！"},
    {"createWorld.customize.presets.list", "Alternatively, here are some we made earlier!", "もしくは、次のプリセットから選んでください！", "另外，这里是些我们早期制作好的！", "您也可以選擇預先設定的地形！"},
    {"createWorld.customize.presets.select", "Use Preset", "プリセットを使用", "使用预设", "使用此方案"},
    {"flat_world_preset.minecraft.classic_flat", "Classic Flat", "クラシックフラット", "经典平坦", "經典平坦"},
    {"flat_world_preset.minecraft.tunnelers_dream", "Tunnelers' Dream", "採掘家の夢", "挖掘工的梦想", "隧道工人的夢想"},
    {"flat_world_preset.minecraft.water_world", "Water World", "水の世界", "水世界", "水世界"},
    {"flat_world_preset.minecraft.overworld", "Overworld", "オーバーワールド", "主世界", "主世界"},
    {"flat_world_preset.minecraft.snowy_kingdom", "Snowy Kingdom", "雪の王国", "雪之王国", "雪之王國"},
    {"flat_world_preset.minecraft.bottomless_pit", "Bottomless Pit", "底無し穴", "无底深渊", "無底深淵"},
    {"flat_world_preset.minecraft.desert", "Desert", "砂漠", "沙漠", "沙漠"},
    {"flat_world_preset.minecraft.redstone_ready", "Redstone Ready", "レッドストーン実験所", "红石俱备", "為紅石準備"},
    {"flat_world_preset.minecraft.the_void", "The Void", "奈落", "虚空", "虛空"},
    {"block.minecraft.bedrock", "Bedrock", "岩盤", "基岩", "基岩"},
    {"block.minecraft.dirt", "Dirt", "土", "泥土", "泥土"},
    {"block.minecraft.grass_block", "Grass Block", "草ブロック", "草方块", "草地"},
    {"block.minecraft.stone", "Stone", "石", "石头", "石頭"},
    {"block.minecraft.sand", "Sand", "砂", "沙子", "沙"},
    {"block.minecraft.sandstone", "Sandstone", "砂岩", "砂岩", "砂岩"},
    {"block.minecraft.gravel", "Gravel", "砂利", "沙砾", "礫石"},
    {"block.minecraft.deepslate", "Deepslate", "深層岩", "深板岩", "深板岩"},
    {"block.minecraft.cobblestone", "Cobblestone", "丸石", "圆石", "鵝卵石"},
    {"block.minecraft.snow", "Snow", "雪", "雪", "雪"},
    {"block.minecraft.short_grass", "Short Grass", "背の低い草", "矮草丛", "矮草"},
    {"block.minecraft.air", "Air", "空気", "空气", "空氣"},
    {"item.minecraft.water_bucket", "Water Bucket", "水入りバケツ", "水桶", "水桶"},
    {"item.minecraft.lava_bucket", "Lava Bucket", "溶岩入りバケツ", "熔岩桶", "熔岩桶"},
    // Java 1.21.11 PackSelectionScreen
    {"options.resourcepack", "Resource Packs...", "リソースパック…", "资源包…", "資源包..."},
    {"resourcePack.title", "Select Resource Packs", "リソースパックの選択", "选择资源包", "選擇資源包"},
    {"pack.available.title", "Available", "利用可能", "可用", "可用"},
    {"pack.selected.title", "Selected", "選択中", "已选", "已選擇"},
    {"pack.openFolder", "Open Pack Folder", "パックフォルダーを開く", "打开包文件夹", "開啟資料夾"},
    {"pack.folderInfo", "(Place pack files here)", "（パックファイルをここへ）", "（请将包放在这里）", "（請將檔案置於此處）"},
    {"gui.packSelection.search", "Search...", "検索…", "搜索…", "搜尋..."},
    // JavaUI: a change made in a world without PackPriorityOverride's live reload
    {"javaui.pack.global", "Global Resources", "グローバル リソース", "全局资源", "全域資源"},
    {"javaui.pack.common", "PPO: Common", "PPO: 共通", "PPO：通用", "PPO：通用"},
    {"javaui.pack.own", "PPO: %s", "PPO: %s 専用", "PPO：%s 专用", "PPO：%s 專用"},
    {"javaui.pack.ownActive", "\"%s\" has its own packs, so this page is not used here", "ここでは「%s 専用」の設定が使われます（この画面の変更は反映されません）", "此处使用“%s 专用”设置，本页更改不会生效", "此處使用「%s 專用」設定，本頁變更不會生效"},
    {"javaui.pack.rejoin", "Changes apply on rejoin", "再参加時に反映されます", "重新加入后生效", "重新加入後生效"},
    {"javaui.pack.applyOnLeave", "Changes apply after you leave the world", "変更はワールドを出たあとに反映されます", "更改将在退出世界后生效", "變更將在離開世界後生效"},
    {"resourcePack.vanilla.name", "Default", "デフォルト", "默认", "預設"},
    {"resourcePack.vanilla.description", "The default look and feel of Minecraft", "Minecraftのデフォルトの見た目と雰囲気", "Minecraft的默认观感", "Minecraft 預設的視覺與環境效果"},
    {"selectWorld.enterSeed", "Seed for the world generator", "ワールド生成のシード値", "世界生成器的种子", "世界生成種子碼"},
    {"selectWorld.seedInfo", "Leave blank for a random seed", "空白でランダムシード値", "留空以生成随机种子", "若不填則隨機生成種子碼"},
    {"selectWorld.bonusItems", "Bonus Chest", "ボーナスチェスト", "奖励箱", "獎勵箱"},
    {"createWorld.tab.game.title", "Game", "ゲーム設定", "游戏", "遊戲"},
    {"createWorld.tab.world.title", "World", "ワールド設定", "世界", "世界"},
    {"createWorld.tab.more.title", "More", "その他の設定", "更多", "更多"},
    {"javaui.createWorld.bedrockSettingsNote", "Worlds created from Bedrock's settings do not use the options chosen here", "統合版のワールド設定から作成したワールドには、ここで選んだ設定は引き継がれません", "通过基岩版世界设置创建的世界不会沿用此处所选的设置", "透過基岩版世界設定建立的世界不會沿用此處所選的設定"},
    // More tab: Game Rules (Java EditGameRulesScreen) and Data Packs (Java PackSelectionScreen for data packs)
    {"selectWorld.gameRules", "Game Rules", "ゲームルール", "游戏规则", "遊戲規則"},
    {"selectWorld.dataPacks", "Data Packs", "データパック", "数据包", "資料包"},
    {"editGamerule.title", "Edit Game Rules", "ゲームルールを編集", "编辑游戏规则", "編輯遊戲規則"},
    {"editGamerule.default", "Default: %s", "デフォルト値：%s", "默认：%s", "預設值：%s"},
    {"dataPack.title", "Select Data Packs", "データパックの選択", "选择数据包", "選擇資料包"},
    {"dataPack.vanilla.name", "Default", "デフォルト", "默认", "預設"},
    {"dataPack.vanilla.description", "The default data for Minecraft", "Minecraftのデフォルトデータパック", "Minecraft的默认数据包", "Minecraft 預設的資料包"},
    {"gamerule.category.player", "Player", "プレイヤー", "玩家", "玩家"},
    {"gamerule.category.mobs", "Mobs", "Mob", "生物", "生物"},
    {"gamerule.category.spawning", "Spawning", "スポーン", "生成", "生成"},
    {"gamerule.category.drops", "Drops", "ドロップ", "掉落", "掉落"},
    {"gamerule.category.updates", "World Updates", "ワールドの更新", "世界更新", "世界更新"},
    {"gamerule.category.chat", "Chat", "チャット", "聊天", "聊天欄"},
    {"gamerule.category.misc", "Miscellaneous", "その他", "杂项", "雜項"},
    {"gamerule.doImmediateRespawn", "Respawn immediately", "即時リスポーン", "立即重生", "立即重生"},
    {"gamerule.drowningDamage", "Deal drowning damage", "溺水ダメージ", "溺水伤害", "造成溺水傷害"},
    {"gamerule.fallDamage", "Deal fall damage", "落下ダメージ", "摔落伤害", "造成摔落傷害"},
    {"gamerule.fireDamage", "Deal fire damage", "火傷ダメージ", "火焰伤害", "造成火焰傷害"},
    {"gamerule.freezeDamage", "Deal freeze damage", "凍結ダメージ", "冰冻伤害", "造成冰凍傷害"},
    {"gamerule.keepInventory", "Keep inventory after death", "死亡時のインベントリの保持", "死亡后保留物品栏", "死亡後保留物品欄"},
    {"gamerule.doLimitedCrafting", "Require recipe for crafting", "クラフトにレシピを要求", "合成需要配方", "需要配方才能合成"},
    {"gamerule.locatorBar", "Enable player Locator Bar", "プレイヤーの方向バーの有効化", "启用玩家定位栏", "啟用玩家定位條"},
    {"gamerule.naturalRegeneration", "Regenerate health", "体力の自動回復", "生命值自然恢复", "自然回血"},
    {"gamerule.playersSleepingPercentage", "Sleep percentage", "就寝率", "入睡占比", "睡眠比例"},
    {"gamerule.pvp", "Enable pvp", "PvPの有効化", "启用PvP", "啟用 PvP"},
    {"gamerule.spawnRadius", "Respawn location radius", "リスポーン地点の半径", "重生点半径", "重生點半徑"},
    {"gamerule.mobGriefing", "Allow destructive mob actions", "Mobの破壊行動の許可", "允许破坏性生物行为", "允許生物的破壞行為"},
    {"gamerule.doMobSpawning", "Spawn mobs", "Mobのスポーン", "生成生物", "生成生物"},
    {"gamerule.doInsomnia", "Spawn phantoms", "ファントムのスポーン", "生成幻翼", "生成夜魅"},
    {"gamerule.doTileDrops", "Drop blocks", "ブロックのドロップ", "方块掉落", "掉落方塊"},
    {"gamerule.doEntityDrops", "Drop entity equipment", "設備エンティティのドロップ", "非生物实体掉落", "掉落實體裝備"},
    {"gamerule.doMobLoot", "Drop mob loot", "Mobのアイテムのドロップ", "生物战利品掉落", "掉落生物戰利品"},
    {"gamerule.projectilesCanBreakBlocks", "Projectiles can break blocks", "飛び道具によるブロック破壊の可否", "弹射物能否破坏方块", "投射物是否能破壞方塊"},
    {"gamerule.tntExplosionDropDecay", "In TNT explosions, some blocks won't drop their loot", "TNT爆発時にブロックがドロップアイテムを落とさない可能性", "在TNT爆炸中，一些方块不会掉落战利品", "在 TNT 的爆炸中，部分方塊不會掉落成戰利品"},
    {"gamerule.doDaylightCycle", "Advance time of day", "ゲーム内時刻の進行", "游戏内时间流逝", "日夜交替"},
    {"gamerule.doWeatherCycle", "Update weather", "天気の更新", "天气更替", "更新天氣"},
    {"gamerule.doFireTick", "Update fire", "炎の更新", "火焰蔓延", "更新火焰"},
    {"gamerule.randomTickSpeed", "Random tick speed rate", "ランダムティックの発生数", "随机刻速率", "隨機刻速率"},
    {"gamerule.commandBlockOutput", "Broadcast command block output", "コマンドブロックの実行結果の通知", "广播命令方块输出", "記錄指令方塊輸出"},
    {"gamerule.sendCommandFeedback", "Send command feedback", "コマンドの実行結果の表示", "发送命令反馈", "回傳指令回饋"},
    {"gamerule.showDeathMessages", "Show death messages", "死亡メッセージの表示", "显示死亡消息", "顯示死亡訊息"},
    {"gamerule.commandBlocksEnabled", "Enable Command Blocks", "コマンドブロックの有効化", "启用命令方块", "啟用指令方塊"},
    {"gamerule.maxCommandChainLength", "Command chain size limit", "コマンドの最大チェーン数", "命令连锁执行数量限制", "指令連鎖大小限制"},
    {"gamerule.tntExplodes", "Allow TNT to be activated and to explode", "TNTの点火及び爆発の許可", "允许TNT被点燃并爆炸", "允許 TNT 被點燃並爆炸"},
    // Bedrock-only rules (no Java counterpart): wording follows Bedrock's own world settings where it has one.
    {"javaui.gamerule.showRecipeMessages", "Show recipe messages", "レシピの通知を表示", "显示配方消息", "顯示配方訊息"},
    {"javaui.gamerule.functionCommandLimit", "Function command limit", "関数のコマンド数の上限", "函数命令数量上限", "函數指令數量上限"},
    {"javaui.gamerule.recipesUnlock", "Recipes Unlock", "レシピ アンロック", "配方解锁", "配方解鎖"},
    {"javaui.gamerule.respawnBlocksExplode", "Respawn Blocks Explode", "リスポーン ブロックが爆発する", "重生方块爆炸", "起始方塊爆炸"},
    {"javaui.gamerule.showBorderEffect", "Show Border Effect", "ボーダー エフェクトを表示する", "显示边框效果", "顯示邊界效果"},
    {"javaui.gamerule.showCoordinates", "Show Coordinates", "座標を表示", "显示坐标", "顯示座標"},
    {"javaui.gamerule.showDaysPlayed", "Show Days Played", "プレイ日を表示する", "显示游玩的天数", "顯示遊玩天數"},
    {"javaui.gamerule.showTags", "Show item tags", "アイテムのタグを表示", "显示物品标签", "顯示物品標籤"},
    {"javaui.gamerules.unavailable", "Game rules could not be read from Bedrock", "統合版からゲームルールを読み取れませんでした", "无法从基岩版读取游戏规则", "無法從基岩版讀取遊戲規則"},
    {"manageServer.add.title", "Add Server", "サーバーを追加", "添加服务器", "新增伺服器"},
    {"manageServer.edit.title", "Edit Server Info", "サーバー情報の編集", "编辑服务器信息", "編輯伺服器資訊"},
    {"selectServer.defaultName", "Minecraft Server", "Minecraftサーバー", "Minecraft服务器", "Minecraft 伺服器"},
    {"selectWorld.commands", "Commands", "コマンド", "命令", "指令"},
    {"selectWorld.experimental", "Experimental", "実験的", "实验性", "實驗性"},
    {"selectWorld.version", "Version:", "バージョン：", "版本：", "版本："},
    {"javaui.createWorld.bedrockSettings", "Bedrock World Settings...", "統合版のワールド設定…", "基岩版世界设置…", "基岩版世界設定..."},
    {"selectWorld.edit", "Edit", "編集", "编辑", "編輯"},
    {"selectWorld.delete", "Delete", "削除", "删除", "刪除"},
    {"selectWorld.recreate", "Re-Create", "再生成", "重建", "重新建立"},
    {"gameMode.survival", "Survival Mode", "サバイバルモード", "生存模式", "生存模式"},
    {"gameMode.creative", "Creative Mode", "クリエイティブモード", "创造模式", "創造模式"},
    {"gameMode.adventure", "Adventure Mode", "アドベンチャーモード", "冒险模式", "冒險模式"},
    {"gameMode.spectator", "Spectator Mode", "スペクテイターモード", "旁观模式", "旁觀者模式"},
    {"gameMode.hardcore", "Hardcore Mode", "ハードコアモード", "极限模式", "極限模式"},
    {"javaui.gameMode.unknown", "Unknown Mode", "不明なモード", "未知模式", "未知模式"},

    // Common buttons
    {"gui.back", "Back", "戻る", "返回", "返回"},
    {"gui.done", "Done", "完了", "完成", "完成"},
    {"gui.cancel", "Cancel", "キャンセル", "取消", "取消"},

    // Options
    {"options.title", "Options", "設定", "选项", "選項"},
    {"options.generic_value", "%s: %s", "%s：%s", "%s：%s", "%s：%s"},
    {"options.on", "ON", "オン", "开", "開啟"},
    {"options.off", "OFF", "オフ", "关", "關閉"},
    {"options.video", "Video Settings...", "ビデオ設定…", "视频设置…", "顯示設定..."},
    {"options.videoTitle", "Video Settings", "ビデオ設定", "视频设置", "顯示設定"},
    {"options.sounds", "Music & Sounds...", "サウンド設定…", "音乐和声音…", "音樂和音效..."},
    {"options.sounds.title", "Music & Sounds", "サウンド設定", "音乐和声音选项", "音樂和音效選項"},
    {"options.controls", "Controls...", "操作設定…", "按键控制…", "按鍵設定..."},
    {"controls.title", "Controls", "操作設定", "按键控制", "按鍵設定"},
    {"javaui.options.settings", "JavaUI Settings...", "JavaUI 設定…", "JavaUI 设置…", "JavaUI 設定..."},
    {"javaui.options.settings.title", "JavaUI Settings", "JavaUI 設定", "JavaUI 设置", "JavaUI 設定"},
    {"options.language", "Language...", "言語…", "语言…", "語言..."},
    {"options.accessibility", "Accessibility Settings...", "アクセシビリティ設定…", "辅助功能设置…", "協助工具設定..."},
    {"javaui.menu.players", "Players", "プレイヤー", "玩家", "玩家"},
    {"javaui.menu.cancelling", "Cancelling...", "キャンセル中…", "正在取消…", "正在取消..."},
    {"javaui.menu.java_ui", "Java UI", "Java版UI", "Java版界面", "Java版介面"},
    {"javaui.options.vanilla", "Vanilla Settings...", "統合版の設定…", "基岩版设置…", "基岩版設定..."},
    {"options.fov", "FOV", "視野", "视场角", "視角廣度"},
    {"options.renderDistance", "Render Distance", "描画距離", "渲染距离", "顯示距離"},
    {"options.chunks", "%s chunks", "%sチャンク", "%s个区块", "%s 個區塊"},
    {"options.framerateLimit", "Max Framerate", "最大フレームレート", "最大帧率", "最大 FPS"},
    {"options.framerateLimit.max", "Unlimited", "無制限", "无限制", "無限"},
    {"options.framerate", "%s fps", "%sfps", "%s fps", "%s fps"},
    {"options.gamma", "Brightness", "明るさ", "亮度", "亮度"},
    {"options.fullscreen", "Fullscreen", "フルスクリーン", "全屏", "全螢幕"},
    {"options.vsync", "VSync", "垂直同期", "垂直同步", "垂直同步"},
    {"options.viewBobbing", "View Bobbing", "画面の揺れ", "视角摇晃", "走路晃動"},
    {"options.ao", "Smooth Lighting", "スムースライティング", "平滑光照", "柔和光源"},
    {"graphics.mode", "Graphics", "描画", "画质", "畫質"},
    {"graphics.simple", "Fast", "処理優先", "流畅", "流暢"},
    {"graphics.fancy", "Fancy", "描画優先", "精美", "精美"},
    {"graphics.advanced", "Vibrant Visuals", "バイブラントビジュアルズ", "活力视觉", "鮮豔視覺"},
    {"graphics.rtx", "Ray Tracing", "レイ トレース", "光线追踪", "光線追蹤"},
    {"javaui.options.fancyLeaves", "Fancy Leaves", "きれいな葉", "高品质树叶", "精緻樹葉"},
    {"options.renderClouds", "Clouds", "雲の表示", "云", "雲"},
    {"soundCategory.master", "Master Volume", "主音量", "主音量", "主音量"},
    {"soundCategory.music", "Music", "BGM", "音乐", "音樂"},
    {"javaui.options.soundEffects", "Sound Effects", "効果音", "音效", "音效"},
    {"options.sensitivity", "Sensitivity", "マウス感度", "鼠标灵敏度", "靈敏度"},
    {"options.invertMouse", "Invert Mouse", "マウス操作の反転", "鼠标反转", "滑鼠反轉"},
    {"options.autoJump", "Auto-Jump", "自動ジャンプ", "自动跳跃", "自動跳躍"},

    // JavaUI Settings
    {"javaui.setting.style", "UI Style", "UIスタイル", "界面风格", "介面風格"},
    {"javaui.setting.style.modern", "1.20.5+ (Modern)", "1.20.5+（モダン）", "1.20.5+（现代）", "1.20.5+（現代）"},
    {"javaui.setting.style.classic", "1.20.4 (Classic)", "1.20.4（クラシック）", "1.20.4（经典）", "1.20.4（經典）"},
    {"javaui.setting.scale", "GUI Scale", "GUIサイズ", "界面缩放", "介面縮放"},
    {"javaui.setting.menu", "Java Menus", "Java版メニュー", "Java版菜单", "Java版選單"},
    {"javaui.setting.hud", "Java HUD", "Java版HUD", "Java版HUD", "Java版HUD"},
    {"javaui.setting.tab", "Java Tab List", "Java版プレイヤーリスト", "Java版玩家列表", "Java版玩家列表"},
    {"javaui.setting.container", "Java Containers & Shortcuts", "Java版のコンテナと操作", "Java版容器与快捷操作", "Java版容器與快捷操作"},
    {"javaui.setting.tooltip", "Java Purple Tooltips", "Java版の紫ツールチップ", "Java版紫色提示框", "Java版紫色提示框"},
    {"javaui.setting.adv_tooltip", "Advanced Tooltips (IDs)", "詳細なツールチップ（ID）", "高级提示框（ID）", "進階提示框（ID）"},
    {"javaui.setting.hotbar", "HUD: Hotbar", "HUD：ホットバー", "HUD：快捷栏", "HUD：快捷欄"},
    {"javaui.setting.status", "HUD: Vitals & XP", "HUD：体力・満腹度・経験値", "HUD：生命值与经验", "HUD：生命值與經驗"},
    {"javaui.setting.effects", "HUD: Status Effects", "HUD：ステータス効果", "HUD：状态效果", "HUD：狀態效果"},
    {"javaui.setting.scoreboard", "HUD: Scoreboard", "HUD：スコアボード", "HUD：计分板", "HUD：計分板"},
};

std::atomic<UiLang> gLang{UiLang::En};

bool iequalsPrefix(std::string_view s, std::string_view prefix) noexcept {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

UiLang uiLangFromCode(std::string_view code) noexcept {
    if (iequalsPrefix(code, "ja")) return UiLang::Ja;
    if (iequalsPrefix(code, "zh_tw") || iequalsPrefix(code, "zh-tw") || iequalsPrefix(code, "zh_hk")
        || iequalsPrefix(code, "zh-hk") || iequalsPrefix(code, "zh_hant") || iequalsPrefix(code, "zh-hant")) {
        return UiLang::ZhHant;
    }
    if (iequalsPrefix(code, "zh")) return UiLang::ZhHans;
    return UiLang::En;
}

void setUiLang(UiLang lang) noexcept { gLang.store(lang, std::memory_order_relaxed); }

UiLang uiLang() noexcept { return gLang.load(std::memory_order_relaxed); }

std::string_view tr(std::string_view key, UiLang lang) noexcept {
    for (auto const& e : kEntries) {
        if (e.key != key) continue;
        std::string_view v;
        switch (lang) {
        case UiLang::Ja: v = e.ja; break;
        case UiLang::ZhHans: v = e.zhHans; break;
        case UiLang::ZhHant: v = e.zhHant; break;
        case UiLang::En:
        default: break;
        }
        return v.empty() ? e.en : v;
    }
    return key;
}

std::string_view tr(std::string_view key) noexcept { return tr(key, uiLang()); }

std::string trf(std::string_view key, std::initializer_list<std::string_view> args) {
    std::string_view const fmt = tr(key);
    std::string            out;
    out.reserve(fmt.size() + 16);
    auto it = args.begin();
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == '%' && i + 1 < fmt.size()) {
            if (fmt[i + 1] == 's') {
                if (it != args.end()) out.append(*it++);
                ++i;
                continue;
            }
            if (fmt[i + 1] == '%') {
                out.push_back('%');
                ++i;
                continue;
            }
        }
        out.push_back(fmt[i]);
    }
    return out;
}

} // namespace javaui
