#include "FireRogueLike.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

constexpr std::array<RogueLikeGame::Point, 8> RogueLikeGame::DIRS;

namespace {
uint32_t s_levelSeed = 0;

uint32_t tileHash(int16_t x, int16_t y, uint32_t seed) {
    uint32_t h = seed ^ (static_cast<uint32_t>(static_cast<uint16_t>(x)) * 0x27D4EB2Du)
                      ^ (static_cast<uint32_t>(static_cast<uint16_t>(y)) * 0x85EBCA6Bu);
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

inline uint8_t tileVariantBit(int16_t x, int16_t y) {
    return static_cast<uint8_t>(tileHash(x, y, s_levelSeed) & 1u);
}
RogueLikeGame::Sprite makeSwordSprite() {
    return RogueLikeGame::Sprite{{
        {{16, false}, {2, true}, {1, false}},
        {{15, false}, {4, true}},
        {{14, false}, {5, true}},
        {{13, false}, {5, true}, {1, false}},
        {{12, false}, {5, true}, {2, false}},
        {{11, false}, {5, true}, {3, false}},
        {{10, false}, {5, true}, {4, false}},
        {{9, false}, {5, true}, {5, false}},
        {{8, false}, {5, true}, {6, false}},
        {{3, false}, {1, true}, {3, false}, {5, true}, {7, false}},
        {{2, false}, {3, true}, {1, false}, {5, true}, {8, false}},
        {{3, false}, {7, true}, {9, false}},
        {{4, false}, {5, true}, {10, false}},
        {{4, false}, {4, true}, {11, false}},
        {{3, false}, {6, true}, {10, false}},
        {{2, false}, {3, true}, {2, false}, {3, true}, {9, false}},
        {{4, true}, {4, false}, {1, true}, {10, false}},
        {{3, true}, {16, false}},
        {{3, true}, {16, false}},
    }};
}

}

RogueLikeGame::Component::Component(const char* d, ComponentType t) : type(t) {
    strncpy(display, d, sizeof(display) - 1);
    display[sizeof(display) - 1] = '\0';
}

void RogueLikeGame::Component::formatText(char* out, size_t outSize, size_t idx) const {
    if (out == nullptr || outSize == 0) return;
    if (display[0] != '\0') {
        snprintf(out, outSize, "%s#%u", display, static_cast<unsigned int>(idx));
    } else {
        snprintf(out, outSize, "C#%u", static_cast<unsigned int>(idx));
    }
}

RogueLikeGame::Weapon::Weapon(uint16_t u, uint8_t d)
    : Component("D", StaticType), uses(u), damage(d) {}

void RogueLikeGame::Weapon::formatText(char* out, size_t outSize, size_t) const {
    if (out == nullptr || outSize == 0) return;
    snprintf(out, outSize, "%s:%u U:%u", display, static_cast<unsigned int>(damage),
             static_cast<unsigned int>(uses));
}

RogueLikeGame::Inventory::Inventory(uint16_t f, uint16_t m, uint16_t i)
    : filledSize(f), maxSize(m), indChoosed(i) {}

RogueLikeGame::Mob::Mob(int8_t h) : hp(h) {}

RogueLikeGame::Player::Player() : Mob(4), inv(0, 4, 0) {}

RogueLikeGame::EnemyMob::EnemyMob(int8_t h, char sym, int8_t money)
    : Mob(h), symbol(sym), moneyOnKill(money) {}

RogueLikeGame::OgrMob::OgrMob() : EnemyMob(10, 'O', 1), w(100, 2) {
    cooldownMove = 600;
}
RogueLikeGame::Item RogueLikeGame::makeDefaultSword() {
    Item item{};
    strncpy(item.name, "Rusty sword", sizeof(item.name) - 1);
    strncpy(item.id, "sword", sizeof(item.id) - 1);
    item.ind = 0;
    item.sprite = makeSwordSprite();
    item.cost = 1;
    item.comp.push_back(std::make_shared<Weapon>(20, 1));
    item.lastTimeUsed = 0;
    item.cooldownUse = 250;
    item.methodOnUse = &RogueLikeGame::attackAbility;
    return item;
}

void RogueLikeGame::onEnter(HardwareContext& ctx) {
    p = Player{};
    chestSession = ChestSession{};
    worldTickInfo = WorldClock{};
    activeAttack = AttackEffect{};

    lastMoveTime = 0;
    lastItemInd = SIZE_MAX;
    compScrollIndex = 0;
    lastCompScrollTime = millis();

    buildLevel();

    ctx.fonts.begin(ctx.playDisplay);
    ctx.fonts.setFont(u8g2_font_tom_thumb_4x6_tf);
    ctx.fonts.setForegroundColor(SSD1306_WHITE);
}

void RogueLikeGame::update(HardwareContext& ctx, uint32_t nowMs) {
    readControl(ctx.input, nowMs);
    updateAttackAbility(nowMs);
    controlMobs(nowMs);
    worldTickInfo.lastTickMs = nowMs;
}

void RogueLikeGame::render(HardwareContext& ctx, uint32_t nowMs) {
    buildViewport(ctx, nowMs);
    buildInfoView(ctx, nowMs);
    worldTickInfo.lastRenderMs = nowMs;

    ctx.fonts.begin(ctx.playDisplay);
    ctx.fonts.setFont(u8g2_font_tom_thumb_4x6_tf);
    ctx.fonts.setForegroundColor(SSD1306_WHITE);
}

void RogueLikeGame::onExit(HardwareContext&) {
    chestSession.isOpen = false;
    chestSession.chest.reset();
    activeAttack = AttackEffect{};

    currentLevel.rooms.clear();
    currentLevel.corridors.clear();
    currentLevel.items.clear();
    currentLevel.enemys.clear();
    currentLevel.structures.clear();

    p.inv.items.clear();
    p.inv.filledSize = 0;
    p.inv.indChoosed = 0;

    lastItemInd = SIZE_MAX;
    compScrollIndex = 0;
}

void RogueLikeGame::syncInventorySize(Inventory& inv) {
    inv.filledSize = static_cast<uint16_t>(inv.items.size());
    if (inv.items.empty()) {
        inv.indChoosed = 0;
    } else if (inv.indChoosed >= inv.items.size()) {
        inv.indChoosed = static_cast<uint16_t>(inv.items.size() - 1);
    }
    for (size_t i = 0; i < inv.items.size(); i++) {
        inv.items[i].ind = static_cast<uint16_t>(i);
    }
}

std::shared_ptr<RogueLikeGame::Storage> RogueLikeGame::findNearbyChest(int16_t px, int16_t py) {
    for (const auto& s : currentLevel.structures) {
        if (!s || s->type != StructureType::Storage) continue;
        auto storage = std::static_pointer_cast<Storage>(s);
        int16_t dx = std::abs(static_cast<int16_t>(storage->p.x) - px);
        int16_t dy = std::abs(static_cast<int16_t>(storage->p.y) - py);
        if (dx <= 1 && dy <= 1) {
            return storage;
        }
    }
    return nullptr;
}

void RogueLikeGame::toggleChestInteraction(uint32_t nowMs) {
    if (nowMs - chestSession.lastInteractMs < 220) return;
    chestSession.lastInteractMs = nowMs;

    if (chestSession.isOpen) {
        chestSession.isOpen = false;
        chestSession.chest.reset();
        lastItemInd = SIZE_MAX;
        compScrollIndex = 0;
        return;
    }

    auto nearby = findNearbyChest(static_cast<int16_t>(p.x), static_cast<int16_t>(p.y));
    if (nearby) {
        chestSession.chest = nearby;
        chestSession.isOpen = true;
        syncInventorySize(chestSession.chest->inv);
        lastItemInd = SIZE_MAX;
        compScrollIndex = 0;
    }
}

void RogueLikeGame::takeSelectedItemFromChest(uint32_t nowMs) {
    if (!chestSession.isOpen || !chestSession.chest) return;
    if (nowMs - chestSession.lastTakeMs < 220) return;

    Inventory& chestInv = chestSession.chest->inv;
    syncInventorySize(chestInv);
    syncInventorySize(p.inv);

    if (chestInv.items.empty() || p.inv.filledSize >= p.inv.maxSize) return;

    size_t idx = chestInv.indChoosed;
    Item taken = chestInv.items[idx];
    chestInv.items.erase(chestInv.items.begin() + static_cast<long>(idx));
    syncInventorySize(chestInv);

    p.inv.items.push_back(taken);
    syncInventorySize(p.inv);
    chestSession.lastTakeMs = nowMs;
    lastItemInd = SIZE_MAX;
    compScrollIndex = 0;
}

const char* RogueLikeGame::glyphForDir(uint8_t dirIndex) {
    const Point& d = DIRS[dirIndex % DIRS.size()];
    if (d.x == 0 && d.y != 0) return "|";
    if (d.y == 0 && d.x != 0) return "-";
    return (d.x == d.y) ? "\\" : "/";
}

uint8_t RogueLikeGame::getActiveWeaponDamage(uint8_t fallback) const {
    if (p.inv.items.empty() || p.inv.indChoosed >= p.inv.items.size()) {
        return fallback;
    }
    const Item& item = p.inv.items[p.inv.indChoosed];
    for (const auto& c : item.comp) {
        if (!c) continue;
        if (const auto* w = c->as<Weapon>()) {
            if (w->uses > 0) return w->damage;
        }
    }
    return fallback;
}

void RogueLikeGame::consumeActiveWeaponUse() {
    if (p.inv.items.empty() || p.inv.indChoosed >= p.inv.items.size()) {
        return;
    }
    Item& item = p.inv.items[p.inv.indChoosed];
    for (const auto& c : item.comp) {
        if (!c) continue;
        if (auto* w = c->as<Weapon>()) {
            if (w->uses > 0) {
                w->uses--;
                break;
            }
        }
    }
}

void RogueLikeGame::rebuildAttackCells() {
    activeAttack.cells.clear();
    activeAttack.cells.reserve(DIRS.size() * activeAttack.range);

    for (uint8_t d = 0; d < DIRS.size(); d++) {
        const Point& step = DIRS[d];
        for (uint8_t r = 1; r <= activeAttack.range; r++) {
            int16_t tx = static_cast<int16_t>(p.x) + static_cast<int16_t>(step.x) * r;
            int16_t ty = static_cast<int16_t>(p.y) + static_cast<int16_t>(step.y) * r;

            if (tx < 0 || tx >= LEVELBORDERS_W || ty < 0 || ty >= LEVELBORDERS_H) break;

            const char* tile = checkOnCords(tx, ty);
            if (strcmp(tile, "wall") == 0 || strcmp(tile, "empty") == 0) break;

            activeAttack.cells.push_back({d, tx, ty});
        }
    }
}

void RogueLikeGame::startAttackAbility(uint8_t damage, uint16_t durationMs, uint8_t range,
                                       int8_t knockback, bool followPlayer) {
    uint32_t now = millis();
    activeAttack.active = true;
    activeAttack.startedAtMs = now;
    activeAttack.expiresAtMs = now + durationMs;
    activeAttack.damage = damage;
    activeAttack.range = range;
    activeAttack.knockback = knockback;
    activeAttack.followPlayer = followPlayer;
    activeAttack.hitEnemies.clear();

    rebuildAttackCells();
}

void RogueLikeGame::attackAbility() {
    uint8_t dmg = getActiveWeaponDamage(1);
    startAttackAbility(dmg, 180, 1, 1, true);
    consumeActiveWeaponUse();
}

void RogueLikeGame::applyKnockback(EnemyMob& mob, uint8_t dirIndex, int8_t tiles) {
    if (tiles <= 0) return;
    const Point& step = DIRS[dirIndex % DIRS.size()];
    int16_t nx = static_cast<int16_t>(mob.x) + static_cast<int16_t>(step.x) * tiles;
    int16_t ny = static_cast<int16_t>(mob.y) + static_cast<int16_t>(step.y) * tiles;

    if (nx < 0 || nx >= LEVELBORDERS_W || ny < 0 || ny >= LEVELBORDERS_H) return;
    const char* tile = checkOnCords(nx, ny);
    bool walkable = (strcmp(tile, "room") == 0 || strcmp(tile, "door") == 0 ||
                     strcmp(tile, "corridor") == 0 || strcmp(tile, "item") == 0);
    if (!walkable) return;

    bool occupied = std::any_of(currentLevel.enemys.begin(), currentLevel.enemys.end(),
        [&mob, nx, ny](const std::shared_ptr<EnemyMob>& other) {
            return other && other.get() != &mob && other->hp > 0 &&
                   other->x == nx && other->y == ny;
        });
    if (!occupied && !(static_cast<int16_t>(p.x) == nx && static_cast<int16_t>(p.y) == ny)) {
        mob.x = static_cast<uint16_t>(nx);
        mob.y = static_cast<uint16_t>(ny);
    }
}

void RogueLikeGame::updateAttackAbility(uint32_t nowMs) {
    if (!activeAttack.active) return;

    if (nowMs >= activeAttack.expiresAtMs) {
        activeAttack.active = false;
        activeAttack.cells.clear();
        activeAttack.hitEnemies.clear();
        return;
    }

    if (activeAttack.followPlayer) {
        rebuildAttackCells();
    }

    struct PendingHit {
        EnemyMob* mob;
        uint8_t dirIndex;
    };
    std::vector<PendingHit> hits;

    for (const auto& mobPtr : currentLevel.enemys) {
        EnemyMob* mob = mobPtr.get();
        if (!mob || mob->hp <= 0) continue;

        bool alreadyHit = std::find(
            activeAttack.hitEnemies.begin(),
            activeAttack.hitEnemies.end(),
            mob
        ) != activeAttack.hitEnemies.end();
        if (alreadyHit) continue;

        for (const auto& cell : activeAttack.cells) {
            if (cell.x == static_cast<int16_t>(mob->x) &&
                cell.y == static_cast<int16_t>(mob->y)) {
                activeAttack.hitEnemies.push_back(mob);
                hits.push_back({mob, cell.dirIndex});
                break;
            }
        }
    }

    std::vector<EnemyMob*> deadMobs;
    for (const auto& h : hits) {
        h.mob->hp = static_cast<int8_t>(h.mob->hp - static_cast<int8_t>(activeAttack.damage));
        if (h.mob->hp <= 0) {
            deadMobs.push_back(h.mob);
        } else {
            applyKnockback(*h.mob, h.dirIndex, activeAttack.knockback);
        }
    }

    for (EnemyMob* dead : deadMobs) {
        kill(*dead);
    }
}

void RogueLikeGame::readControl(const InputState& input, uint32_t nowMs) {
    if (input.interactPressed) {
        toggleChestInteraction(nowMs);
    }

    if (input.prevPressed && (nowMs - chestSession.lastNavMs >= 180)) {
        chestSession.lastNavMs = nowMs;
        Inventory& activeInv = (chestSession.isOpen && chestSession.chest) ? chestSession.chest->inv : p.inv;
        syncInventorySize(activeInv);
        if (!activeInv.items.empty()) {
            activeInv.indChoosed = (activeInv.indChoosed == 0)
                ? static_cast<uint16_t>(activeInv.items.size() - 1)
                : static_cast<uint16_t>(activeInv.indChoosed - 1);
        }
    }

    if (input.nextPressed && (nowMs - chestSession.lastNavMs >= 180)) {
        chestSession.lastNavMs = nowMs;
        Inventory& activeInv = (chestSession.isOpen && chestSession.chest) ? chestSession.chest->inv : p.inv;
        syncInventorySize(activeInv);
        if (!activeInv.items.empty()) {
            activeInv.indChoosed = static_cast<uint16_t>((activeInv.indChoosed + 1) % activeInv.items.size());
        }
    }

    if (nowMs - lastMoveTime >= moveDelay) {
        int8_t dirX = 0;
        int8_t dirY = 0;

        if (input.joyX < 1200) dirX = -1;
        else if (input.joyX > 2800) dirX = 1;

        if (input.joyY < 1200) dirY = -1;
        else if (input.joyY > 2800) dirY = 1;

        if (dirX != 0 || dirY != 0) {
            if (dirX != 0) controlPlayer(dirX, 0);
            if (dirY != 0) controlPlayer(0, dirY);
            lastMoveTime = nowMs;
        }
    }

    if (input.usePressed) {
        if (chestSession.isOpen && chestSession.chest) {
            takeSelectedItemFromChest(nowMs);
            return;
        }
        if (!p.inv.items.empty() && p.inv.indChoosed < p.inv.items.size()) {
            Item& item = p.inv.items[p.inv.indChoosed];
            if (nowMs - item.lastTimeUsed >= item.cooldownUse) {
                item.lastTimeUsed = nowMs;
                if (item.methodOnUse) {
                    (this->*item.methodOnUse)();
                } else {
                    attackAbility();
                }
            }
        } else if (!activeAttack.active && (nowMs - p.lastAttack >= p.cooldownAttack)) {
            p.lastAttack = nowMs;
            startAttackAbility(1, 180, 1, 1, true);
        }
    }
}

bool RogueLikeGame::canMoveTo(int16_t x, int16_t y) {
    const char* tile = checkOnCords(x, y);

    if (strcmp(tile, "endpoint") == 0) {
        buildLevel();
        return false;
    }

    bool canWalk = (strcmp(tile, "room") == 0 ||
                    strcmp(tile, "door") == 0 ||
                    strcmp(tile, "corridor") == 0 ||
                    strcmp(tile, "item") == 0);
    if (!canWalk) {
        return false;
    }

    if (!currentLevel.items.empty() && p.inv.filledSize < p.inv.maxSize) {
        for (size_t i = 0; i < currentLevel.items.size(); i++) {
            if (currentLevel.items[i].x == x && currentLevel.items[i].y == y) {
                p.inv.items.push_back(currentLevel.items[i].item);
                currentLevel.items.erase(currentLevel.items.begin() + static_cast<long>(i));
                syncInventorySize(p.inv);
                break;
            }
        }
    }

    return true;
}

const char* RogueLikeGame::checkOnCords(int16_t x, int16_t y) {
    if (x == currentLevel.endPoint.p.x && y == currentLevel.endPoint.p.y) {
        return "endpoint";
    }
    bool isCorridor = std::any_of(currentLevel.corridors.begin(), currentLevel.corridors.end(),
        [x, y](const RoadConnector& c) {
            return c.p.x == x && c.p.y == y;
        });
    if (isCorridor) return "corridor";

    bool isItem = std::any_of(currentLevel.items.begin(), currentLevel.items.end(),
        [x, y](const ItemOnGround& item) {
            return item.x == x && item.y == y;
        });
    if (isItem) return "item";

    bool isStructure = std::any_of(currentLevel.structures.begin(), currentLevel.structures.end(),
        [x, y](const std::shared_ptr<Structure>& s) {
            return s && s->p.x == x && s->p.y == y;
        });
    if (isStructure) return "structure";

    for (const auto& room : currentLevel.rooms) {
        bool isDoor = std::any_of(room.doors.begin(), room.doors.end(),
            [x, y](const Door& d) {
                return d.p.x == x && d.p.y == y;
            });
        if (isDoor) return "door";

        int idx = findTileIndex(room, x, y);
        if (idx >= 0) {
            return room.tiles[idx].isWall ? "wall" : "room";
        }
    }

    return "empty";
}

void RogueLikeGame::controlPlayer(int8_t dx, int8_t dy) {
    const int16_t nextX = static_cast<int16_t>(p.x) + dx;
    const int16_t nextY = static_cast<int16_t>(p.y) + dy;

    if (nextX < 0 || nextX >= LEVELBORDERS_W || nextY < 0 || nextY >= LEVELBORDERS_H) {
        return;
    }

    if (canMoveTo(nextX, nextY)) {
        p.x = static_cast<uint16_t>(nextX);
        p.y = static_cast<uint16_t>(nextY);
    }
}

void RogueLikeGame::createCorridor(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2) {
    uint16_t currX = x1;
    uint16_t currY = y1;

    while (currX != x2) {
        currentLevel.corridors.push_back({Point{static_cast<int16_t>(currX), static_cast<int16_t>(currY)}});
        if (currX < x2) currX++;
        else currX--;
    }
    while (currY != y2) {
        currentLevel.corridors.push_back({Point{static_cast<int16_t>(currX), static_cast<int16_t>(currY)}});
        if (currY < y2) currY++;
        else currY--;
    }
    currentLevel.corridors.push_back({Point{static_cast<int16_t>(currX), static_cast<int16_t>(currY)}});
}

void RogueLikeGame::connectRooms() {
    currentLevel.corridors.clear();
    for (size_t i = 0; i < currentLevel.rooms.size(); i++) {
        for (size_t j = i + 1; j < currentLevel.rooms.size(); j++) {
            Room& r1 = currentLevel.rooms[i];
            Room& r2 = currentLevel.rooms[j];

            bool isHorizontalNeighbor = (r1.mapX + 1 == r2.mapX && r1.mapY == r2.mapY);
            bool isVerticalNeighbor = (r1.mapX == r2.mapX && r1.mapY + 1 == r2.mapY);

            if (isHorizontalNeighbor) {
                int16_t yOverlapMin = std::max<int16_t>(r1.minY + 1, r2.minY + 1);
                int16_t yOverlapMax = std::min<int16_t>(r1.maxY - 1, r2.maxY - 1);
                if (yOverlapMin <= yOverlapMax) {
                    int16_t doorY = (yOverlapMin + yOverlapMax) / 2;
                    Door d1 = {Point{static_cast<int16_t>(r1.maxX), doorY}};
                    Door d2 = {Point{static_cast<int16_t>(r2.minX), doorY}};
                    r1.doors.push_back(d1);
                    r2.doors.push_back(d2);
                    createCorridor(d1.p.x, d1.p.y, d2.p.x, d2.p.y);
                }
            } else if (isVerticalNeighbor) {
                int16_t xOverlapMin = std::max<int16_t>(r1.minX + 1, r2.minX + 1);
                int16_t xOverlapMax = std::min<int16_t>(r1.maxX - 1, r2.maxX - 1);
                if (xOverlapMin <= xOverlapMax) {
                    int16_t doorX = (xOverlapMin + xOverlapMax) / 2;
                    Door d1 = {Point{doorX, static_cast<int16_t>(r1.maxY)}};
                    Door d2 = {Point{doorX, static_cast<int16_t>(r2.minY)}};
                    r1.doors.push_back(d1);
                    r2.doors.push_back(d2);
                    createCorridor(d1.p.x, d1.p.y, d2.p.x, d2.p.y);
                }
            }
        }
    }
}

uint32_t RogueLikeGame::fastRandomRange(uint32_t min, uint32_t max) {
    if (min >= max) return min;
    uint32_t range = max - min + 1;
    uint32_t limit = UINT32_MAX - (UINT32_MAX % range);
    uint32_t randVal;
    do {
        randVal = esp_random();
    } while (randVal >= limit);
    return min + (randVal % range);
}

std::shared_ptr<RogueLikeGame::EnemyMob> RogueLikeGame::spawnEnemyByType(EnemyChoseTypes type) {
    switch (type) {
        case EnemyChoseTypes::OgrMob:
            return std::make_shared<OgrMob>();
        default:
            return nullptr;
    }
}

int RogueLikeGame::findTileIndex(const Room& room, int16_t x, int16_t y) {
    for (size_t i = 0; i < room.tiles.size(); i++) {
        if (room.tiles[i].p.x == x && room.tiles[i].p.y == y) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void RogueLikeGame::carveJitteredLine(Room& room, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    int16_t x = x0;
    int16_t y = y0;

    while (x != x1 || y != y1) {
        int idx = findTileIndex(room, x, y);
        if (idx >= 0) {
            room.tiles[idx].isWall = false;
            room.tiles[idx].lockedOpen = true;
        }

        int16_t dx = x1 - x;
        int16_t dy = y1 - y;
        if (fastRandomRange(0, 99) < 35 && std::abs(dx) + std::abs(dy) > 2) {
            if (std::abs(dx) >= std::abs(dy)) {
                int16_t ny = y + (fastRandomRange(0, 1) ? 1 : -1);
                if (ny > static_cast<int16_t>(room.minY) && ny < static_cast<int16_t>(room.maxY)) {
                    y = ny;
                }
            } else {
                int16_t nx = x + (fastRandomRange(0, 1) ? 1 : -1);
                if (nx > static_cast<int16_t>(room.minX) && nx < static_cast<int16_t>(room.maxX)) {
                    x = nx;
                }
            }
        }

        if (std::abs(dx) >= std::abs(dy)) {
            x += (dx > 0) ? 1 : -1;
        } else {
            y += (dy > 0) ? 1 : -1;
        }
    }

    int cIdx = findTileIndex(room, x1, y1);
    if (cIdx >= 0) {
        room.tiles[cIdx].isWall = false;
        room.tiles[cIdx].lockedOpen = true;
    }
}

void RogueLikeGame::buildRoomTiles(Room& room) {
    room.tiles.clear();

    const int16_t w = static_cast<int16_t>(room.maxX - room.minX + 1);
    const int16_t h = static_cast<int16_t>(room.maxY - room.minY + 1);
    if (w < 3 || h < 3) return;

    std::vector<int16_t> topInset(w, 0), botInset(w, 0);
    std::vector<int16_t> leftInset(h, 0), rightInset(h, 0);

    for (int16_t i = 0; i < w; i++) {
        topInset[i] = static_cast<int16_t>(fastRandomRange(0, 2));
        botInset[i] = static_cast<int16_t>(fastRandomRange(0, 2));
    }
    for (int16_t j = 0; j < h; j++) {
        leftInset[j] = static_cast<int16_t>(fastRandomRange(0, 2));
        rightInset[j] = static_cast<int16_t>(fastRandomRange(0, 2));
    }

    room.tiles.reserve(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int16_t y = static_cast<int16_t>(room.minY); y <= static_cast<int16_t>(room.maxY); y++) {
        int16_t j = y - static_cast<int16_t>(room.minY);
        for (int16_t x = static_cast<int16_t>(room.minX); x <= static_cast<int16_t>(room.maxX); x++) {
            int16_t i = x - static_cast<int16_t>(room.minX);

            int16_t effMinX = static_cast<int16_t>(room.minX) + leftInset[j];
            int16_t effMaxX = static_cast<int16_t>(room.maxX) - rightInset[j];
            int16_t effMinY = static_cast<int16_t>(room.minY) + topInset[i];
            int16_t effMaxY = static_cast<int16_t>(room.maxY) - botInset[i];

            if (effMinX >= effMaxX) { effMinX = room.minX; effMaxX = room.maxX; }
            if (effMinY >= effMaxY) { effMinY = room.minY; effMaxY = room.maxY; }

            bool outsideContour = (x < effMinX || x > effMaxX || y < effMinY || y > effMaxY);
            bool isBorder = (x == effMinX || x == effMaxX || y == effMinY || y == effMaxY);

            RoomTile tile;
            tile.p = {x, y};
            tile.isWall = outsideContour || isBorder;
            tile.lockedOpen = false;
            room.tiles.push_back(tile);
        }
    }

    for (const auto& d : room.doors) {
        carveJitteredLine(room, d.p.x, d.p.y,
                          static_cast<int16_t>(room.centerX), static_cast<int16_t>(room.centerY));
    }
    if (room.doors.empty()) {
        carveJitteredLine(room, static_cast<int16_t>(room.minX + 1), static_cast<int16_t>(room.centerY),
                          static_cast<int16_t>(room.centerX), static_cast<int16_t>(room.centerY));
        carveJitteredLine(room, static_cast<int16_t>(room.centerX), static_cast<int16_t>(room.minY + 1),
                          static_cast<int16_t>(room.centerX), static_cast<int16_t>(room.centerY));
    }

    for (auto& tile : room.tiles) {
        if (tile.lockedOpen) continue;
        float dx = static_cast<float>(tile.p.x) - static_cast<float>(room.centerX);
        float dy = static_cast<float>(tile.p.y) - static_cast<float>(room.centerY);
        float dist = std::sqrt(dx * dx + dy * dy);
        float maxR = 0.45f * static_cast<float>(std::min(w, h));

        if (!tile.isWall && dist > maxR * 0.75f && fastRandomRange(0, 99) < 22) {
            tile.isWall = true;
        } else if (tile.isWall && dist < maxR * 0.85f && fastRandomRange(0, 99) < 18) {
            tile.isWall = false;
        }
    }

    for (const auto& d : room.doors) {
        int idx = findTileIndex(room, d.p.x, d.p.y);
        if (idx >= 0) {
            room.tiles[idx].isWall = false;
            room.tiles[idx].lockedOpen = true;
        }
    }
}

RogueLikeGame::Point RogueLikeGame::pickWalkableTileInRoom(const Room& room) {
    std::vector<Point> candidates;
    candidates.reserve(room.tiles.size());
    for (const auto& t : room.tiles) {
        if (!t.isWall) {
            bool isDoor = std::any_of(room.doors.begin(), room.doors.end(),
                [&t](const Door& d) { return d.p.x == t.p.x && d.p.y == t.p.y; });
            if (!isDoor) candidates.push_back(t.p);
        }
    }
    if (!candidates.empty()) {
        return candidates[fastRandomRange(0, candidates.size() - 1)];
    }
    return {static_cast<int16_t>(room.centerX), static_cast<int16_t>(room.centerY)};
}

void RogueLikeGame::buildLevel() {
    s_levelSeed = esp_random();
    chestSession.isOpen = false;
    chestSession.chest.reset();
    currentLevel.rooms.clear();
    currentLevel.corridors.clear();
    currentLevel.items.clear();
    currentLevel.enemys.clear();
    currentLevel.structures.clear();

    const int16_t sectionW = LEVELBORDERS_W / LEVEL_W;
    const int16_t sectionH = LEVELBORDERS_H / LEVEL_H;

    for (uint8_t i = 0; i < LEVEL_W; i++) {
        for (uint8_t g = 0; g < LEVEL_H; g++) {
            Room room;
            room.mapX = i;
            room.mapY = g;

            const int16_t XminMCord = sectionW * i + 2;
            const int16_t YminMCord = sectionH * g + 2;
            const int16_t XmaxMCord = sectionW * (i + 1) - 2;
            const int16_t YmaxMCord = sectionH * (g + 1) - 2;

            room.minX = static_cast<uint16_t>(fastRandomRange(XminMCord, XminMCord + 4));
            room.minY = static_cast<uint16_t>(fastRandomRange(YminMCord, YminMCord + 4));
            room.maxX = static_cast<uint16_t>(fastRandomRange(room.minX + MIN_X, room.minX + MAX_X));
            room.maxY = static_cast<uint16_t>(fastRandomRange(room.minY + MIN_Y, room.minY + MAX_Y));

            if (room.maxX > static_cast<uint16_t>(XmaxMCord)) room.maxX = static_cast<uint16_t>(XmaxMCord);
            if (room.maxY > static_cast<uint16_t>(YmaxMCord)) room.maxY = static_cast<uint16_t>(YmaxMCord);

            room.centerX = static_cast<uint16_t>((room.minX + room.maxX) / 2);
            room.centerY = static_cast<uint16_t>((room.minY + room.maxY) / 2);

            currentLevel.rooms.push_back(room);
        }
    }

    connectRooms();
    for (auto& room : currentLevel.rooms) {
        buildRoomTiles(room);
    }

    if (!currentLevel.rooms.empty()) {
        size_t spawnIndex = fastRandomRange(0, currentLevel.rooms.size() - 1);
        size_t endIndex;
        do {
            endIndex = fastRandomRange(0, currentLevel.rooms.size() - 1);
        } while (endIndex == spawnIndex && currentLevel.rooms.size() > 1);

        currentLevel.rooms[spawnIndex].isSpawnRoom = true;
        currentLevel.rooms[endIndex].isEndRoom = true;

        std::vector<size_t> availableRooms;
        for (size_t i = 0; i < currentLevel.rooms.size(); i++) {
            if (i != spawnIndex && i != endIndex) {
                availableRooms.push_back(i);
            }
        }
        for (size_t i = availableRooms.size(); i > 1; i--) {
            size_t j = fastRandomRange(0, i - 1);
            std::swap(availableRooms[i - 1], availableRooms[j]);
        }

        if (!availableRooms.empty()) {
            uint32_t roomsWithMonsters = fastRandomRange(1, availableRooms.size());
            uint32_t roomsWithChests = fastRandomRange(1, availableRooms.size());

            for (uint32_t i = 0; i < roomsWithMonsters; i++) {
                Room& targetRoom = currentLevel.rooms[availableRooms[i]];
                auto newEnemy = spawnEnemyByType(EnemyChoseTypes::OgrMob);
                if (newEnemy) {
                    Point pos = pickWalkableTileInRoom(targetRoom);
                    newEnemy->x = static_cast<uint16_t>(pos.x);
                    newEnemy->y = static_cast<uint16_t>(pos.y);
                    currentLevel.enemys.push_back(newEnemy);
                }
            }

            for (uint32_t i = 0; i < roomsWithChests; i++) {
                Room& targetRoom = currentLevel.rooms[availableRooms[i]];
                Point pos = pickWalkableTileInRoom(targetRoom);
                auto chest = std::make_shared<Storage>(pos, 'M', "Chest");
                uint8_t count = static_cast<uint8_t>(fastRandomRange(1, chest->inv.maxSize));
                for (uint8_t k = 0; k < count; k++) {
                    chest->inv.items.push_back(makeDefaultSword());
                }
                syncInventorySize(chest->inv);
                currentLevel.structures.push_back(chest);
            }
        }

        Room& spawnRoom = currentLevel.rooms[spawnIndex];
        int cIdx = findTileIndex(spawnRoom, static_cast<int16_t>(spawnRoom.centerX),
                               static_cast<int16_t>(spawnRoom.centerY));
        if (cIdx >= 0) {
            spawnRoom.tiles[cIdx].isWall = false;
            spawnRoom.tiles[cIdx].lockedOpen = true;
        }
        p.x = spawnRoom.centerX;
        p.y = spawnRoom.centerY;
        currentLevel.playerStartX = p.x;
        currentLevel.playerStartY = p.y;

        Point swordPos = pickWalkableTileInRoom(spawnRoom);
        currentLevel.items.push_back(
            ItemOnGround{static_cast<uint16_t>(swordPos.x), static_cast<uint16_t>(swordPos.y), '/', makeDefaultSword()});

        Point endPt = pickWalkableTileInRoom(currentLevel.rooms[endIndex]);
        currentLevel.endPoint.p.x = endPt.x;
        currentLevel.endPoint.p.y = endPt.y;
    }
}

void RogueLikeGame::restartPlayer() {
    chestSession.isOpen = false;
    chestSession.chest.reset();
    p.hp = p.hpMax;
    p.money = 0;
    p.lastAttack = 0;
    p.lastMove = 0;
    p.inv.items.clear();
    p.inv.filledSize = 0;
    p.inv.maxSize = 4;
    p.inv.indChoosed = 0;

    buildLevel();
}

void RogueLikeGame::kill(Mob& mobToKill) {
    if (&mobToKill == &p) {
        restartPlayer();
        return;
    }

    p.money += static_cast<uint16_t>(std::max<int8_t>(0, mobToKill.getMoneyOnKill()));

    auto& mobs = currentLevel.enemys;
    auto it = std::remove_if(mobs.begin(), mobs.end(),
        [&mobToKill](const std::shared_ptr<EnemyMob>& m) {
            return !m || m.get() == &mobToKill;
        });
    mobs.erase(it, mobs.end());
}

void RogueLikeGame::attack(Mob& attacker, Mob& target, int8_t d, uint32_t nowMs) {
    if (nowMs < attacker.lastAttack + attacker.cooldownAttack) return;

    target.hp = static_cast<int8_t>(target.hp - d);
    attacker.lastAttack = nowMs;

    if (target.hp <= 0) {
        kill(target);
    }
}

void RogueLikeGame::controlMobs(uint32_t nowMs) {
    for (size_t i = 0; i < currentLevel.enemys.size(); i++) {
        auto& mob = currentLevel.enemys[i];
        if (!mob || mob->hp <= 0) continue;

        Point origin{static_cast<int16_t>(mob->x), static_cast<int16_t>(mob->y)};
        if (!findInRangeForMobs(origin, mob->aggroRange, true, 0)) continue;

        int32_t distToPlayer = calcTileDistance(
            mob->x, mob->y,
            static_cast<int32_t>(p.x), static_cast<int32_t>(p.y), 0);
        if (distToPlayer <= 1) {
            attack(*mob, p, static_cast<int8_t>(mob->getDamage()), nowMs);
            continue;
        }

        if (nowMs < mob->lastMove + mob->cooldownMove) {
            continue;
        }

        std::vector<Point> path = findPath(static_cast<int16_t>(mob->x), static_cast<int16_t>(mob->y),
                                         static_cast<int16_t>(p.x), static_cast<int16_t>(p.y));
        if (!path.empty()) {
            if (path.front().x == static_cast<int16_t>(p.x) &&
                path.front().y == static_cast<int16_t>(p.y)) {
                attack(*mob, p, static_cast<int8_t>(mob->getDamage()), nowMs);
                continue;
            }

            bool occupiedByMob = std::any_of(currentLevel.enemys.begin(), currentLevel.enemys.end(),
                [&path, &mob](const std::shared_ptr<EnemyMob>& other) {
                    return other && other != mob && other->hp > 0 &&
                           other->x == static_cast<uint16_t>(path.front().x) &&
                           other->y == static_cast<uint16_t>(path.front().y);
                });

            if (!occupiedByMob) {
                mob->x = static_cast<uint16_t>(path.front().x);
                mob->y = static_cast<uint16_t>(path.front().y);
                mob->lastMove = nowMs;
            }
        }
    }
}

std::vector<RogueLikeGame::Point> RogueLikeGame::checkNeighbour(Point current) {
    std::vector<Point> avalTiles;
    for (size_t i = 0; i < DIRS.size(); i++) {
        int16_t nx = static_cast<int16_t>(current.x + DIRS[i].x);
        int16_t ny = static_cast<int16_t>(current.y + DIRS[i].y);
        if (nx < 0 || nx >= LEVELBORDERS_W || ny < 0 || ny >= LEVELBORDERS_H) continue;

        const char* tile = checkOnCords(nx, ny);
        bool canWalk = (strcmp(tile, "room") == 0 ||
                        strcmp(tile, "door") == 0 ||
                        strcmp(tile, "corridor") == 0 ||
                        strcmp(tile, "item") == 0);
        if (!canWalk) continue;
        avalTiles.push_back({nx, ny});
    }
    return avalTiles;
}

std::vector<RogueLikeGame::Point> RogueLikeGame::findPath(int16_t startX, int16_t startY,
                                                        int16_t targetX, int16_t targetY) {
    std::vector<Point> path;
    if (startX == targetX && startY == targetY) return path;

    std::vector<std::pair<Point, int16_t>> checkedTiles;
    Point curTile{startX, startY};
    int16_t g = 0;
    uint16_t steps = 0;
    const uint16_t maxSteps = 200;

    while (steps < maxSteps) {
        steps++;
        std::vector<Point> avalTiles = checkNeighbour(curTile);
        for (size_t i = 0; i < avalTiles.size(); i++) {
            int16_t dist = static_cast<int16_t>(std::abs(targetX - avalTiles[i].x) +
                                                std::abs(targetY - avalTiles[i].y));
            int16_t f = static_cast<int16_t>(dist + (g + 1));
            checkedTiles.push_back({avalTiles[i], f});
            if (dist <= 1) {
                path.push_back(avalTiles[i]);
                return path;
            }
        }

        if (checkedTiles.empty()) break;

        size_t bestIndex = 0;
        for (size_t i = 1; i < checkedTiles.size(); i++) {
            if (checkedTiles[i].second < checkedTiles[bestIndex].second) {
                bestIndex = i;
            }
        }

        curTile = checkedTiles[bestIndex].first;
        path.push_back(curTile);
        checkedTiles.erase(checkedTiles.begin() + static_cast<long>(bestIndex));
        g++;
    }

    path.clear();
    return path;
}

int32_t RogueLikeGame::calcTileDistance(int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint8_t metric) {
    int32_t dx = std::abs(x1 - x2);
    int32_t dy = std::abs(y1 - y2);
    if (metric == 1) return (dx > dy) ? dx : dy;
    return dx + dy;
}

bool RogueLikeGame::hasLineOfSight(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    int16_t dx = static_cast<int16_t>(std::abs(x1 - x0));
    int16_t dy = static_cast<int16_t>(std::abs(y1 - y0));
    int16_t sx = (x0 < x1) ? 1 : -1;
    int16_t sy = (y0 < y1) ? 1 : -1;
    int16_t err = static_cast<int16_t>(dx - dy);

    int16_t currX = x0;
    int16_t currY = y0;

    while (currX != x1 || currY != y1) {
        if (currX != x0 || currY != y0) {
            if (currX < 0 || currX >= LEVELBORDERS_W || currY < 0 || currY >= LEVELBORDERS_H) {
                return false;
            }
            const char* tile = checkOnCords(currX, currY);
            if (strcmp(tile, "wall") == 0 || strcmp(tile, "empty") == 0) {
                return false;
            }
        }

        int16_t e2 = static_cast<int16_t>(2 * err);
        if (e2 > -dy) {
            err = static_cast<int16_t>(err - dy);
            currX = static_cast<int16_t>(currX + sx);
        }
        if (e2 < dx) {
            err = static_cast<int16_t>(err + dx);
            currY = static_cast<int16_t>(currY + sy);
        }
    }

    return true;
}

bool RogueLikeGame::findInRangeForMobs(Point origin, int8_t range, bool requireLineOfSight, uint8_t metric) {
    if (range <= 0 || p.hp <= 0) return false;

    const int32_t px = static_cast<int32_t>(p.x);
    const int32_t py = static_cast<int32_t>(p.y);
    const int32_t ox = static_cast<int32_t>(origin.x);
    const int32_t oy = static_cast<int32_t>(origin.y);

    if (std::abs(px - ox) > range || std::abs(py - oy) > range) return false;

    int32_t dist = calcTileDistance(ox, oy, px, py, metric);
    if (dist > static_cast<int32_t>(range)) return false;

    if (requireLineOfSight) {
        return hasLineOfSight(origin.x, origin.y, static_cast<int16_t>(p.x), static_cast<int16_t>(p.y));
    }
    return true;
}

void RogueLikeGame::drawSprite(Adafruit_SSD1306& display, const Sprite& sprite,
                               int16_t startX, int16_t startY) {
    for (size_t y = 0; y < sprite.verticalLines.size(); y++) {
        int16_t currentX = startX;
        for (const auto& stack : sprite.verticalLines[y]) {
            if (stack.isFilled && stack.countSame > 0) {
                display.drawFastHLine(currentX, static_cast<int16_t>(startY + y),
                                      stack.countSame, SSD1306_WHITE);
            }
            currentX = static_cast<int16_t>(currentX + stack.countSame);
        }
    }
}

void RogueLikeGame::drawAttackHitbox(U8G2_FOR_ADAFRUIT_GFX& fonts, int16_t cameraX, int16_t cameraY,
                                     uint8_t charWidth, uint8_t charHeight) {
    if (!activeAttack.active) return;

    for (const auto& cell : activeAttack.cells) {
        if (cell.x >= cameraX && cell.x < cameraX + SIZE_SIMBOLS_X &&
            cell.y >= cameraY && cell.y < cameraY + SIZE_SIMBOLS_Y) {
            int16_t screenCol = static_cast<int16_t>(cell.x - cameraX);
            int16_t screenRow = static_cast<int16_t>(cell.y - cameraY);
            fonts.setCursor(screenCol * charWidth, screenRow * charHeight + 5);
            fonts.print(glyphForDir(cell.dirIndex));
        }
    }
}

void RogueLikeGame::buildInfoView(HardwareContext& ctx, uint32_t nowMs) {
    Adafruit_SSD1306& infoDisplay = ctx.infoDisplay;
    U8G2_FOR_ADAFRUIT_GFX& fonts = ctx.fonts;

    fonts.begin(infoDisplay);
    fonts.setForegroundColor(SSD1306_WHITE);
    const uint8_t* prevFont = fonts.u8g2.font;

    infoDisplay.clearDisplay();
    infoDisplay.drawRect(0, 0, infoDisplay.width(), infoDisplay.height(), SSD1306_WHITE);
    infoDisplay.drawRect(1, 1, infoDisplay.width() - 2, infoDisplay.height() - 2, SSD1306_WHITE);
    infoDisplay.drawLine(47, 1, 47, infoDisplay.height() - 2, SSD1306_WHITE);

    fonts.setFont(u8g2_font_6x10_tf);
    fonts.setCursor(4, 57);
    fonts.print("HP:");
    fonts.setCursor(22, 57);
    fonts.print(p.hp);
    fonts.print("/");
    fonts.print(p.hpMax);

    const bool showingChest = (chestSession.isOpen && chestSession.chest != nullptr);
    Inventory& viewInv = showingChest ? chestSession.chest->inv : p.inv;
    syncInventorySize(viewInv);

    if (showingChest) {
        fonts.setCursor(4, 14);
        fonts.print("CHEST");
    }

    infoDisplay.drawRect(71, 15, 34, 34, SSD1306_WHITE);
    infoDisplay.drawRect(72, 16, 32, 32, SSD1306_WHITE);
    infoDisplay.drawTriangle(68, 35, 64, 32, 68, 28, SSD1306_WHITE);
    infoDisplay.drawTriangle(107, 35, 111, 32, 107, 28, SSD1306_WHITE);

    if (!viewInv.items.empty() && viewInv.indChoosed < viewInv.items.size()) {
        const Item& currentItem = viewInv.items[viewInv.indChoosed];
        fonts.setCursor(60, 11);
        fonts.print(currentItem.name);
        drawSprite(infoDisplay, currentItem.sprite, 78, 22);

        if (currentItem.ind != lastItemInd) {
            lastItemInd = currentItem.ind;
            compScrollIndex = 0;
            lastCompScrollTime = nowMs;
        }

        if (!currentItem.comp.empty()) {
            if (currentItem.comp.size() > 1 && nowMs - lastCompScrollTime >= compScrollInterval) {
                compScrollIndex = (compScrollIndex + 1) % currentItem.comp.size();
                lastCompScrollTime = nowMs;
            }
            if (compScrollIndex >= currentItem.comp.size()) {
                compScrollIndex = 0;
            }

            if (const auto& activeComp = currentItem.comp[compScrollIndex]) {
                char line[24];
                activeComp->formatText(line, sizeof(line), compScrollIndex);
                fonts.setCursor(79, 58);
                fonts.print(line);
            }
        }
    } else {
        lastItemInd = SIZE_MAX;
        compScrollIndex = 0;
    }

    if (prevFont != nullptr) {
        fonts.setFont(prevFont);
    }
    infoDisplay.display();
}

void RogueLikeGame::buildViewport(HardwareContext& ctx, uint32_t) {
    Adafruit_SSD1306& playDisplay = ctx.playDisplay;
    U8G2_FOR_ADAFRUIT_GFX& fonts = ctx.fonts;

    fonts.begin(playDisplay);
    fonts.setFont(u8g2_font_tom_thumb_4x6_tf);
    fonts.setForegroundColor(SSD1306_WHITE);

    int16_t cameraX = static_cast<int16_t>(p.x) - (SIZE_SIMBOLS_X / 2);
    int16_t cameraY = static_cast<int16_t>(p.y) - (SIZE_SIMBOLS_Y / 2);

    if (cameraX < 0) cameraX = 0;
    if (cameraY < 0) cameraY = 0;
    if (cameraX > LEVELBORDERS_W - SIZE_SIMBOLS_X) cameraX = LEVELBORDERS_W - SIZE_SIMBOLS_X;
    if (cameraY > LEVELBORDERS_H - SIZE_SIMBOLS_Y) cameraY = LEVELBORDERS_H - SIZE_SIMBOLS_Y;

    playDisplay.clearDisplay();

    const uint8_t charWidth = 5;
    const uint8_t charHeight = 6;

    for (const auto& conn : currentLevel.corridors) {
        if (conn.p.x >= cameraX && conn.p.x < cameraX + SIZE_SIMBOLS_X &&
            conn.p.y >= cameraY && conn.p.y < cameraY + SIZE_SIMBOLS_Y) {
            int16_t screenCol = static_cast<int16_t>(conn.p.x - cameraX);
            int16_t screenRow = static_cast<int16_t>(conn.p.y - cameraY);
            fonts.setCursor(screenCol * charWidth, screenRow * charHeight + 5);
            fonts.print(tileVariantBit(conn.p.x, conn.p.y) ? "." : ",");
        }
    }

    for (const auto& e : currentLevel.enemys) {
        if (e && e->hp > 0 &&
            static_cast<int16_t>(e->x) >= cameraX && static_cast<int16_t>(e->x) < cameraX + SIZE_SIMBOLS_X &&
            static_cast<int16_t>(e->y) >= cameraY && static_cast<int16_t>(e->y) < cameraY + SIZE_SIMBOLS_Y) {
            int16_t screenCol = static_cast<int16_t>(e->x) - cameraX;
            int16_t screenRow = static_cast<int16_t>(e->y) - cameraY;
            fonts.setCursor(screenCol * charWidth, screenRow * charHeight + 5);
            char sym[2] = {e->symbol, '\0'};
            fonts.print(sym);
        }
    }

    for (const auto& room : currentLevel.rooms) {
        if (static_cast<int16_t>(room.maxX) < cameraX || static_cast<int16_t>(room.minX) > cameraX + SIZE_SIMBOLS_X ||
            static_cast<int16_t>(room.maxY) < cameraY || static_cast<int16_t>(room.minY) > cameraY + SIZE_SIMBOLS_Y) {
            continue;
        }

        for (const auto& tile : room.tiles) {
            int16_t x = tile.p.x;
            int16_t y = tile.p.y;
            if (x < cameraX || x >= cameraX + SIZE_SIMBOLS_X ||
                y < cameraY || y >= cameraY + SIZE_SIMBOLS_Y) {
                continue;
            }

            int16_t screenCol = static_cast<int16_t>(x - cameraX);
            int16_t screenRow = static_cast<int16_t>(y - cameraY);
            fonts.setCursor(screenCol * charWidth, screenRow * charHeight + 5);

            if (room.isEndRoom && x == currentLevel.endPoint.p.x && y == currentLevel.endPoint.p.y) {
                fonts.print("V");
            } else if (tile.isWall) {
                fonts.print(tileVariantBit(x, y) ? "#" : "-");
            } else {
                bool drewItem = false;
                for (const auto& it : currentLevel.items) {
                    if (it.x == x && it.y == y) {
                        char sym[2] = {it.symbol, '\0'};
                        fonts.print(sym);
                        drewItem = true;
                        break;
                    }
                }
                if (!drewItem) {
                    fonts.print(tile.lockedOpen ? "." : (tileVariantBit(x, y) ? "." : ","));
                }
            }
        }

        for (const auto& door : room.doors) {
            if (door.p.x >= cameraX && door.p.x < cameraX + SIZE_SIMBOLS_X &&
                door.p.y >= cameraY && door.p.y < cameraY + SIZE_SIMBOLS_Y) {
                int16_t screenCol = static_cast<int16_t>(door.p.x - cameraX);
                int16_t screenRow = static_cast<int16_t>(door.p.y - cameraY);
                fonts.setCursor(screenCol * charWidth, screenRow * charHeight + 5);
                bool thereIsNoMob = true;
                for (const auto& e : currentLevel.enemys) {
                    if (!e || door.p.x != static_cast<int16_t>(e->x) ||
                        door.p.y != static_cast<int16_t>(e->y)) continue;
                    char sym[2] = {e->symbol, '\0'};
                    fonts.print(sym);
                    thereIsNoMob = false;
                }
                if (thereIsNoMob) fonts.print("+");
            }
        }
    }

    for (const auto& s : currentLevel.structures) {
        if (!s) continue;
        if (s->p.x >= cameraX && s->p.x < cameraX + SIZE_SIMBOLS_X &&
            s->p.y >= cameraY && s->p.y < cameraY + SIZE_SIMBOLS_Y) {
            int16_t screenCol = static_cast<int16_t>(s->p.x - cameraX);
            int16_t screenRow = static_cast<int16_t>(s->p.y - cameraY);
            fonts.setCursor(screenCol * charWidth, screenRow * charHeight + 5);
            char sym[2] = {s->symbol, '\0'};
            fonts.print(sym);
        }
    }

    drawAttackHitbox(fonts, cameraX, cameraY, charWidth, charHeight);

    if (static_cast<int16_t>(p.x) >= cameraX && static_cast<int16_t>(p.x) < cameraX + SIZE_SIMBOLS_X &&
        static_cast<int16_t>(p.y) >= cameraY && static_cast<int16_t>(p.y) < cameraY + SIZE_SIMBOLS_Y) {
        int16_t playerScreenCol = static_cast<int16_t>(p.x) - cameraX;
        int16_t playerScreenRow = static_cast<int16_t>(p.y) - cameraY;
        fonts.setCursor(playerScreenCol * charWidth, playerScreenRow * charHeight + 5);
        fonts.print("@");
    }

    playDisplay.display();
}

std::unique_ptr<IGame> makeRogueLike() {
    return std::make_unique<RogueLikeGame>();
}