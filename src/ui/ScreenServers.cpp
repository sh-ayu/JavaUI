#include "ui/MenuRouter.h"

#include "core/JavaTheme.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

// Java 1.21.11 JoinMultiplayerScreen: HeaderAndFooterLayout(33, 60) with the title centred in the header and
// ServerSelectionList (row width 305, item height 36) filling the contents.
constexpr float kServerRowWidth  = 305.0f;
constexpr float kServerRowHeight = 36.0f;
constexpr float kListTop         = 33.0f;
constexpr float kListBottomInset = 60.0f;

Color const kGrayText    = Color::fromHex(0x808080); // 8421504
Color const kLabelGray   = Color::fromHex(0xA0A0A0); // 10526880
Color const kTitleWhite  = Color::fromHex(0xFFFFFF);

std::string formatServerAddress(SavedServer const& sv) {
    return sv.port == 19132 ? sv.host : (sv.host + ":" + std::to_string(sv.port));
}

} // namespace

bool MenuRouter::submitServerForm(bool isDirectConnect) {
    std::string host;
    uint16_t    port = 19132;
    if (!parseHostPort(mFormAddress, host, port)) return false;
    if (isDirectConnect) {
        SavedServer sv{host, host, port};
        mLastConnectedServer = sv;
        if (mCallbacks.onConnectServer) mCallbacks.onConnectServer(sv);
        return true;
    }
    // Java ManageServerScreen#onAdd: a blank name becomes "Minecraft Server" (selectServer.defaultName).
    std::string const name = mFormName.empty() ? std::string(tr("selectServer.defaultName")) : mFormName;
    if (mEditServerIdx >= 0 && mEditServerIdx < static_cast<int>(mConfig.servers.size())) {
        auto& sv = mConfig.servers[static_cast<size_t>(mEditServerIdx)];
        if (sv.host != host || sv.port != port) mConfig.rememberRemovedServer(sv);
        sv.name  = name;
        sv.host  = host;
        sv.port  = port;
    } else {
        SavedServer sv;
        sv.name = name;
        sv.host = host;
        sv.port = port;
        mConfig.servers.push_back(std::move(sv));
    }
    mEditServerIdx = -1;
    if (mCallbacks.onConfigChanged) mCallbacks.onConfigChanged();
    if (mCallbacks.onRefreshServers) mCallbacks.onRefreshServers();
    openScreen(MenuScreenId::Servers);
    return true;
}

void MenuRouter::renderServers(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 nowSec
) {
    if (mServerDeleteConfirm) {
        renderServerDeleteConfirm(r, w, h, ptr);
        return;
    }
    float const listTop = kListTop;
    float const listBot = std::max(listTop + 40.0f, h - kListBottomInset);
    float const cx      = std::floor(w * 0.5f);

    drawMenuBackdrop(r, mConfig.uiStyle, w, h, ctx.inWorld, listTop, listBot);
    r.drawText(Rect::xywh(0.0f, 12.0f, w, 9.0f), tr("multiplayer.title"), kTitleWhite, 1.0f, TextAlign::Center, true);

    // AbstractSelectionList: selection box spans [rowLeft - 2, rowLeft - 2 + rowWidth], content starts at rowLeft.
    float const rowW      = std::min(kServerRowWidth, w - 16.0f);
    float const boxX      = std::floor(cx - rowW * 0.5f);
    float const rowLeft   = boxX + 2.0f;
    float const entryW    = rowW - 4.0f;
    float const viewportH = listBot - listTop;
    float const contentH  = static_cast<float>(mConfig.servers.size()) * kServerRowHeight + 4.0f;
    float const maxScroll = std::max(0.0f, contentH - viewportH);
    mServerScroll         = std::clamp(mServerScroll, 0.0f, maxScroll);

    size_t const rowsBefore = mListRows.size();
    r.pushClip(Rect(0.0f, listTop, w, listBot));
    for (int i = 0; i < static_cast<int>(mConfig.servers.size()); ++i) {
        auto const& sv = mConfig.servers[static_cast<size_t>(i)];
        float const y  = std::floor(listTop + 4.0f + static_cast<float>(i) * kServerRowHeight - mServerScroll);
        if (y + kServerRowHeight < listTop || y > listBot) continue;

        Rect const rowRect  = Rect(boxX, y - 2.0f, boxX + rowW, y + 34.0f);
        bool const selected = (i == mSelectedServerIdx);
        bool const hovered  = rowRect.contains(ptr.x, ptr.y) && ptr.y >= listTop && ptr.y < listBot;

        if (selected) {
            // renderSelection: white outer (list focused) + black inner, 1px apart.
            r.fillRect(rowRect, Color::fromHex(0xFFFFFF));
            r.fillRect(rowRect.inset(1.0f), Color::fromHex(0x000000));
        }

        // 32x32 icon: Bedrock has no Java unknown_server sprite, so use a neutral tile.
        Rect const iconRect = Rect::xywh(rowLeft, y, 32.0f, 32.0f);
        r.fillRect(iconRect, Color::fromHex(0x3A3A3A));
        if (hovered) {
            bool const onJoinHalf = iconRect.contains(ptr.x, ptr.y) && (ptr.x - rowLeft) > 16.0f;
            drawJoinArrowOverlay(r, iconRect, onJoinHalf);
        }

        auto const ping      = mPinger.getStatus(sv.host, sv.port);
        bool const isOnline  = (ping.state == ServerPingResult::State::Online);
        bool const isPinging = (ping.state == ServerPingResult::State::Pinging || ping.state == ServerPingResult::State::Idle);
        int const  bars      = isOnline ? (ping.latencyMs >= 0 ? latencyToJavaBars(ping.latencyMs, true) : -1) : 0;

        float const pingX = rowLeft + entryW - 15.0f;
        drawPingSignalBars(r, pingX, y, bars, isPinging, nowSec);

        if (isOnline) {
            std::string pop;
            if (ping.maxPlayers > 0) {
                pop = std::to_string(ping.onlinePlayers) + "/" + std::to_string(ping.maxPlayers);
            } else if (ping.onlinePlayers > 0) {
                pop = std::to_string(ping.onlinePlayers);
            }
            if (!pop.empty()) {
                float const pw = std::ceil(r.measureText(pop, 1.0f));
                r.drawText(Rect::xywh(pingX - 2.0f - pw - 2.0f, y + 1.0f, pw + 4.0f, 9.0f), pop, kGrayText, 1.0f, TextAlign::Right, true);
            }
        }

        float const tx = rowLeft + 35.0f;
        float const tw = std::max(8.0f, pingX - 4.0f - tx);
        r.drawText(Rect::xywh(tx, y + 1.0f, tw, 9.0f), sv.name, kTitleWhite, 1.0f, TextAlign::Left, true);

        // MOTD lines (Java: 0x808080 default, formatting codes applied). Status messages replace the MOTD.
        std::string motd1;
        std::string motd2;
        if (isOnline) {
            motd1 = ping.motdLine1;
            motd2 = ping.motdLine2;
        } else if (isPinging) {
            motd1 = std::string("\xC2\xA7" "8") + std::string(tr("multiplayer.status.pinging"));
        } else {
            motd1 = std::string("\xC2\xA7" "4") + std::string(tr("multiplayer.status.cannot_connect"));
        }
        float const motdW = entryW - 35.0f;
        if (!motd1.empty()) drawFormattedText(r, Rect::xywh(tx, y + 12.0f, motdW, 9.0f), motd1, kGrayText, 1.0f, TextAlign::Left, true);
        if (!motd2.empty()) drawFormattedText(r, Rect::xywh(tx, y + 21.0f, motdW, 9.0f), motd2, kGrayText, 1.0f, TextAlign::Left, true);

        mListRows.emplace_back(rowRect, i);
    }
    r.popClip();
    // Hit areas of rows cut by the list's clip stop at its edges (a row scrolled under the header is not clickable).
    for (size_t k = rowsBefore; k < mListRows.size(); ++k) {
        Rect& hit = mListRows[k].first;
        hit       = Rect(hit.x0, std::max(hit.y0, listTop), hit.x1, std::min(hit.y1, listBot));
    }

    Rect const sbTrack = Rect::xywh(cx + 124.0f + 30.0f, listTop, 6.0f, viewportH);
    drawJavaScrollbar(r, sbTrack, mServerScroll, contentH, viewportH);

    // Java 1.21.11 footer: two rows (spacing 4) centred in the 60px footer: [Join Server | Direct Connection |
    // Add Server] at 100px and [Edit | Delete | Refresh | Back] at 74px, 4px apart.
    bool const  hasSel = (mSelectedServerIdx >= 0 && mSelectedServerIdx < static_cast<int>(mConfig.servers.size()));
    float const row1Y  = h - 52.0f;
    float const row2Y  = h - 28.0f;

    addButton(
        r,
        Rect::xywh(cx - 154.0f, row1Y, 100.0f, 20.0f),
        tr("selectServer.select"),
        ptr,
        [this]() {
            if (mSelectedServerIdx >= 0 && mSelectedServerIdx < static_cast<int>(mConfig.servers.size()) && mCallbacks.onConnectServer) {
                mLastConnectedServer = mConfig.servers[static_cast<size_t>(mSelectedServerIdx)];
                mCallbacks.onConnectServer(mConfig.servers[static_cast<size_t>(mSelectedServerIdx)]);
            }
        },
        hasSel
    );
    addButton(r, Rect::xywh(cx - 50.0f, row1Y, 100.0f, 20.0f), tr("selectServer.direct"), ptr, [this]() {
        openScreen(MenuScreenId::DirectConnect);
    });
    addButton(r, Rect::xywh(cx + 54.0f, row1Y, 100.0f, 20.0f), tr("selectServer.add"), ptr, [this]() {
        openScreen(MenuScreenId::AddServer);
    });

    addButton(
        r,
        Rect::xywh(cx - 154.0f, row2Y, 74.0f, 20.0f),
        tr("selectServer.edit"),
        ptr,
        [this]() {
            if (mSelectedServerIdx < 0 || mSelectedServerIdx >= static_cast<int>(mConfig.servers.size())) return;
            SavedServer const sv = mConfig.servers[static_cast<size_t>(mSelectedServerIdx)];
            openScreen(MenuScreenId::AddServer);
            mEditServerIdx = mSelectedServerIdx;
            mFormName      = sv.name;
            mFormAddress   = formatServerAddress(sv);
        },
        hasSel
    );
    addButton(
        r,
        Rect::xywh(cx - 76.0f, row2Y, 74.0f, 20.0f),
        tr("selectServer.delete"),
        ptr,
        [this]() {
            if (mSelectedServerIdx >= 0 && mSelectedServerIdx < static_cast<int>(mConfig.servers.size())) {
                mServerDeleteConfirm = mConfig.servers[static_cast<size_t>(mSelectedServerIdx)];
            }
        },
        hasSel
    );
    addButton(r, Rect::xywh(cx + 2.0f, row2Y, 74.0f, 20.0f), tr("selectServer.refresh"), ptr, [this]() {
        if (mCallbacks.onRefreshServers) mCallbacks.onRefreshServers();
    });
    addButton(r, Rect::xywh(cx + 80.0f, row2Y, 74.0f, 20.0f), tr("gui.back"), ptr, [this]() {
        openScreen(mReturnScreen);
    });
}

void MenuRouter::renderServerDeleteConfirm(IRenderer& r, float w, float h, PointerInput ptr) {
    renderDeleteConfirm(
        r, w, h, ptr, "selectServer", mServerDeleteConfirm->name,
        [this]() {
            if (!mServerDeleteConfirm) return; // a second click before the next frame
            SavedServer const target = *mServerDeleteConfirm;
            int const         idx    = mSelectedServerIdx;
            mServerDeleteConfirm.reset();
            mSelectedServerIdx = -1;
            if (idx < 0 || idx >= static_cast<int>(mConfig.servers.size())) return;
            // Only the entry that was asked about, should the list have changed meanwhile.
            auto const& sv = mConfig.servers[static_cast<size_t>(idx)];
            if (sv.name != target.name || sv.host != target.host || sv.port != target.port) return;
            mConfig.rememberRemovedServer(sv);
            mConfig.servers.erase(mConfig.servers.begin() + idx);
            if (mCallbacks.onConfigChanged) mCallbacks.onConfigChanged();
        },
        [this]() { mServerDeleteConfirm.reset(); }
    );
}

void MenuRouter::renderServerSubForm(
    IRenderer&   r,
    float        w,
    float        h,
    PointerInput ptr,
    bool         isDirectConnect,
    double       nowSec
) {
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false);

    float const cx = std::floor(w * 0.5f);
    float const q  = std::floor(h / 4.0f);

    std::string host;
    uint16_t    port      = 19132;
    bool const  addrValid = parseHostPort(mFormAddress, host, port);

    if (isDirectConnect) {
        // Java DirectJoinServerScreen
        r.drawText(Rect::xywh(0.0f, 20.0f, w, 9.0f), tr("selectServer.direct"), kTitleWhite, 1.0f, TextAlign::Center, true);
        r.drawText(Rect::xywh(cx - 99.0f, 100.0f, 200.0f, 9.0f), tr("addServer.enterIp"), kLabelGray, 1.0f, TextAlign::Left, true);
        Rect const addrRect = Rect::xywh(cx - 100.0f, 116.0f, 200.0f, 20.0f);
        drawJavaEditBox(r, mConfig.uiStyle, addrRect, mFormAddress, "", mFocusedField == 3, nowSec, editFor(3));
        mEdits.push_back(EditHit{addrRect, 3});

        addButton(r, Rect::xywh(cx - 100.0f, q + 96.0f + 12.0f, 200.0f, 20.0f), tr("selectServer.select"), ptr, [this]() {
            submitServerForm(true);
        }, addrValid);
        addButton(r, Rect::xywh(cx - 100.0f, q + 120.0f + 12.0f, 200.0f, 20.0f), tr("gui.cancel"), ptr, [this]() {
            openScreen(MenuScreenId::Servers);
        });
        return;
    }

    // Java ManageServerScreen: "Add Server" from Add, "Edit Server Info" from Edit; labels at x = cx - 100 + 1.
    bool const editing = mEditServerIdx >= 0 && mEditServerIdx < static_cast<int>(mConfig.servers.size());
    r.drawText(
        Rect::xywh(0.0f, 17.0f, w, 9.0f),
        tr(editing ? "manageServer.edit.title" : "manageServer.add.title"),
        kTitleWhite,
        1.0f,
        TextAlign::Center,
        true
    );
    r.drawText(Rect::xywh(cx - 99.0f, 53.0f, 200.0f, 9.0f), tr("addServer.enterName"), kLabelGray, 1.0f, TextAlign::Left, true);
    Rect const nameRect = Rect::xywh(cx - 100.0f, 66.0f, 200.0f, 20.0f);
    drawJavaEditBox(r, mConfig.uiStyle, nameRect, mFormName, tr("selectServer.defaultName"), mFocusedField == 2, nowSec, editFor(2));
    mEdits.push_back(EditHit{nameRect, 2});

    r.drawText(Rect::xywh(cx - 99.0f, 94.0f, 200.0f, 9.0f), tr("addServer.enterIp"), kLabelGray, 1.0f, TextAlign::Left, true);
    Rect const addrRect = Rect::xywh(cx - 100.0f, 106.0f, 200.0f, 20.0f);
    drawJavaEditBox(r, mConfig.uiStyle, addrRect, mFormAddress, "", mFocusedField == 3, nowSec, editFor(3));
    mEdits.push_back(EditHit{addrRect, 3});

    addButton(r, Rect::xywh(cx - 100.0f, q + 96.0f + 18.0f, 200.0f, 20.0f), tr("gui.done"), ptr, [this]() {
        submitServerForm(false);
    }, addrValid);
    addButton(r, Rect::xywh(cx - 100.0f, q + 120.0f + 18.0f, 200.0f, 20.0f), tr("gui.cancel"), ptr, [this]() {
        mEditServerIdx = -1;
        openScreen(MenuScreenId::Servers);
    });
}

} // namespace javaui::ui
