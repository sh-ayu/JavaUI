#include "mod/HudCollector.h"

#include "mod/LLCompat.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/player/LocalPlayer.h>
#include <mc/platform/UUID.h>
#include <mc/world/actor/player/Player.h>
#include <mc/world/actor/player/PlayerListEntry.h>
#include <mc/world/attribute/AttributeInstance.h>
#include <mc/world/attribute/AttributeInstanceConstRef.h>
#include <mc/world/attribute/SharedAttributes.h>
#include <mc/world/effect/MobEffectIds.h>
#include <mc/world/effect/MobEffectInstance.h>
#include <mc/world/item/ItemStack.h>
#include <mc/world/level/GameType.h>
#include <mc/world/level/Level.h>
#include <mc/world/scores/DisplayObjective.h>
#include <mc/world/scores/IdentityDefinition.h>
#include <mc/world/scores/Objective.h>
#include <mc/world/scores/Scoreboard.h>

using llcompat::raw;

namespace javaui::mod {
namespace {

float readAttrCurrent(LocalPlayer const& p, Attribute const& attr, float fallback) noexcept {
    try {
        auto ref = p.getAttribute(attr);
        if (auto const* ptr = ref.mPtr) {
            if (std::isfinite(ptr->mCurrentValue)) return ptr->mCurrentValue;
        }
    } catch (...) {
    }
    return fallback;
}

float readAttrMax(LocalPlayer const& p, Attribute const& attr, float fallback) noexcept {
    try {
        auto ref = p.getAttribute(attr);
        if (auto const* ptr = ref.mPtr) {
            if (std::isfinite(ptr->mCurrentMaxValue) && ptr->mCurrentMaxValue > 0.0f) return ptr->mCurrentMaxValue;
        }
    } catch (...) {
    }
    return fallback;
}

} // namespace

HudSnapshot HudCollector::collectHud(ClientInstance& client, double nowSec) noexcept {
    HudSnapshot snap{};
    try {
        auto* player = client.getLocalPlayer();
        if (!player) return snap;

        snap.inWorld   = true;
        snap.hudHidden = !client.isInWorldAndNotShowingAnyMenuScreens();

        auto const gt    = player->getPlayerGameType();
        snap.isCreative  = (gt == GameType::Creative);
        snap.isSpectator = (gt == GameType::Spectator);

        snap.selectedSlot = std::clamp(player->getSelectedItemSlot(), 0, 8);
        try {
            auto const& offhand = player->getOffhandSlot();
            snap.hasOffhandItem = !offhand.isNull() && offhand.mCount > 0;
        } catch (...) {
        }

        // Held item name fade (canonical Java 2s full + 0.5s fade on slot/item change)
        try {
            auto const& held = player->getSelectedItem();
            std::string name = (!held.isNull() && held.mCount > 0) ? held.getHoverName() : std::string{};
            if (snap.selectedSlot != mLastSelectedSlot || name != mLastHeldItemName) {
                mLastSelectedSlot   = snap.selectedSlot;
                mLastHeldItemName   = name;
                mHeldItemChangedSec = nowSec;
            }
            snap.heldItemName = mLastHeldItemName;
            double const age  = nowSec - mHeldItemChangedSec;
            if (!snap.heldItemName.empty() && age >= 0.0 && age < 2.6) {
                snap.heldItemAlpha = (age < 1.8) ? 1.0f : static_cast<float>(std::clamp((2.6 - age) / 0.8, 0.0, 1.0));
            }
        } catch (...) {
        }

        // Vitals
        snap.health     = readAttrCurrent(*player, SharedAttributes::HEALTH(), 20.0f);
        snap.maxHealth  = readAttrMax(*player, SharedAttributes::HEALTH(), 20.0f);
        snap.absorption = readAttrCurrent(*player, SharedAttributes::ABSORPTION(), 0.0f);
        snap.hunger     = static_cast<int>(std::lround(readAttrCurrent(*player, Player::HUNGER(), 20.0f)));
        snap.saturation = readAttrCurrent(*player, Player::SATURATION(), 5.0f);
        snap.xpLevel    = static_cast<int>(std::floor(readAttrCurrent(*player, Player::LEVEL(), 0.0f)));
        snap.xpProgress = std::clamp(readAttrCurrent(*player, Player::EXPERIENCE(), 0.0f), 0.0f, 1.0f);

        try {
            snap.armor = std::clamp(player->getArmorValue(), 0, 20);
        } catch (...) {
            snap.armor = 0;
        }

        try {
            snap.isUnderwater = player->isImmersedInWater();
            snap.air          = snap.isUnderwater ? 240 : 300;
            snap.maxAir       = 300;
        } catch (...) {
        }

        // Active status effects
        try {
            unsigned const maxEffectId = static_cast<unsigned>(MobEffectIds::Count);
            for (unsigned id = 1; id < maxEffectId; ++id) {
                auto const* fx = player->getEffect(id);
                if (!fx || fx->mId != id) continue;
                if (id == 19 || id == 25) snap.hasPoison = true; // Poison, Fatal Poison (26 is Conduit Power)
                if (id == 20) snap.hasWither = true;
                if (id == 38) snap.isFrozen = true; // Freezing (powder snow): Java draws the frozen hearts
                if (id == 17) snap.hasHungerFx = true;

                HudEffectEntry e;
                e.effectId     = id;
                e.amplifier    = fx->mAmplifier;
                e.durationTick = raw(fx->mDuration).mValue;
                e.ambient      = fx->mAmbient;
                e.isBeneficial = isBeneficialMobEffect(id);
                e.iconColor    = mobEffectAccentColor(id);
                snap.effects.push_back(std::move(e));
            }
        } catch (...) {
        }

        // Sidebar scoreboard
        try {
            auto& level = player->getLevel();
            if (auto* sb = level.tryGetScoreboard()) {
                if (auto const* disp = sb->getDisplayObjective("sidebar")) {
                    if (auto const* obj = disp->mObjective) {
                        snap.scoreboard.visible = true;
                        snap.scoreboard.title   = raw(obj->mDisplayName);
                        for (auto const& [sid, scoreVal] : raw(obj->mScores)) {
                            std::string label;
                            if (IdentityDefinition const* def = sid.mIdentityDef) {
                                if (def->mIsHiddenFakePlayer) continue;
                                label = raw(def->mPlayerName);
                            }
                            if (label.empty()) label = "#" + std::to_string(sid.mRawID);
                            snap.scoreboard.entries.push_back(HudScoreEntry{std::move(label), scoreVal});
                        }
                        std::sort(
                            snap.scoreboard.entries.begin(),
                            snap.scoreboard.entries.end(),
                            [](HudScoreEntry const& a, HudScoreEntry const& b) {
                                if (a.score != b.score) return a.score > b.score;
                                return a.name < b.name;
                            }
                        );
                    }
                }
            }
        } catch (...) {
        }
    } catch (...) {
    }
    return snap;
}

TabListSnapshot HudCollector::collectTabList(ClientInstance& client, std::string const& serverOrWorldName) noexcept {
    TabListSnapshot snap{};
    snap.serverOrWorldName = serverOrWorldName;
    try {
        auto* player = client.getLocalPlayer();
        if (!player) return snap;

        std::string localName;
        try {
            localName = player->getNameTag();
        } catch (...) {
        }

        auto&       level = player->getLevel();
        auto const& plist = level.getPlayerList();

        // Java shows scores only for the objective in the LIST display slot (no fallback objective).
        // Bedrock keys player scores by actor unique id (IdentityDefinition::Type::Player); fake players by name.
        std::unordered_map<int64, int>       scoresById;
        std::unordered_map<std::string, int> scoresByName;
        try {
            if (auto* sb = level.tryGetScoreboard()) {
                Objective const* listObj = nullptr;
                if (auto const* disp = sb->getDisplayObjective("list")) listObj = disp->mObjective;
                if (listObj) {
                    snap.hasListObjective = true;
                    for (auto const& [sid, value] : raw(listObj->mScores)) {
                        IdentityDefinition const* def = sid.mIdentityDef;
                        if (!def) continue;
                        switch (def->mIdentityType) {
                        case IdentityDefinition::Type::Player:
                            scoresById[raw(def->mPlayerId).mActorUniqueId] = value;
                            if (!raw(def->mPlayerName).empty()) scoresByName[raw(def->mPlayerName)] = value;
                            break;
                        case IdentityDefinition::Type::Entity:
                            scoresById[raw(def->mEntityId).rawID] = value;
                            break;
                        case IdentityDefinition::Type::FakePlayer:
                            if (!def->mIsHiddenFakePlayer) scoresByName[raw(def->mPlayerName)] = value;
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
        } catch (...) {
        }

        bool localIsHost = false;
        for (auto const& [uuid, entry] : plist) {
            TabPlayerEntry te;
            te.uuidKey = uuid.asString();
            te.name    = raw(entry.mName);
            if (te.name.empty()) continue;
            te.isHost  = entry.mIsHost;
            te.isLocal = (!localName.empty() && te.name == localName);
            te.pingMs  = -1; // Bedrock PlayerListEntry does not expose per-peer RTT.
            if (te.isLocal && te.isHost) localIsHost = true;

            // Java legacy DefaultPlayerSkin rule: UUID#hashCode() odd -> Alex (slim), even -> Steve.
            uint64 const hilo = uuid.a ^ uuid.b;
            int32_t const hash = static_cast<int32_t>(hilo >> 32) ^ static_cast<int32_t>(hilo & 0xFFFFFFFFull);
            te.defaultSlim     = (hash & 1) != 0;

            try {
                Player const* pl = te.isLocal ? player : level.getPlayer(uuid);
                te.isSpectator   = pl && pl->getPlayerGameType() == GameType::Spectator;
            } catch (...) {
            }

            if (snap.hasListObjective) {
                // Java formats a missing score as 0 (ReadOnlyScoreInfo.safeFormattedValue).
                te.hasScore = true;
                int64 const id = raw(entry.mId).rawID;
                if (auto const it = scoresById.find(id); it != scoresById.end()) te.scoreVal = it->second;
                else if (auto const nt = scoresByName.find(te.name); nt != scoresByName.end()) te.scoreVal = nt->second;
            }
            snap.players.push_back(std::move(te));
        }

        if (snap.players.empty() && !localName.empty()) {
            TabPlayerEntry self;
            self.uuidKey = "local";
            self.name    = localName;
            self.isLocal = true;
            snap.players.push_back(std::move(self));
        }

        // Java isLocalServer(): the local player hosts the world.
        snap.isRemoteServer = !localIsHost;
        if (!snap.isRemoteServer) {
            for (auto& p : snap.players) {
                if (p.isLocal) p.pingMs = 0; // integrated server: own latency is ~0 -> 5 bars
            }
        }

        sortTabPlayers(snap.players);
        // Bedrock has no tab list header/footer packet; Java leaves them null unless a server sends one.
    } catch (...) {
    }
    return snap;
}

} // namespace javaui::mod
