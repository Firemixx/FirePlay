#pragma once

#include <Arduino.h>
#include <array>
#include <vector>
#include <memory>
#include <cstdint>
#include "Game.h"

#define LEVELBORDERS_H 150
#define LEVELBORDERS_W 150
#define LEVEL_H 3
#define LEVEL_W 3
#define MIN_X 6
#define MIN_Y 6
#define MAX_X 14
#define MAX_Y 14
#define SIZE_SIMBOLS_X 25
#define SIZE_SIMBOLS_Y 12

class RogueLikeGame : public IGame {
public:
    struct WorldClock {
        uint32_t lastTickMs = 0;
        uint32_t lastRenderMs = 0;
        uint16_t tickStepMs = 50;
        uint16_t renderStepMs = 60;
    };

    struct Point { int16_t x; int16_t y; };
    struct Door { Point p; };
    struct RoadConnector { Point p; };
    struct RoomTile { Point p; bool isWall = false; bool lockedOpen = false; };

    struct Room {
        uint8_t mapX, mapY;
        bool isSpawnRoom = false, isEndRoom = false;
        uint16_t minX, minY, maxX, maxY, centerX, centerY;
        std::vector<Door> doors;
        std::vector<RoomTile> tiles;
    };

    struct EndPoint { Point p; };

    enum class ComponentType : uint8_t { Base, Weapon, Armor, Healing };

    struct Component {
        ComponentType type = ComponentType::Base;
        char display[4] = {};
        explicit Component(const char* d, ComponentType t = ComponentType::Base);
        virtual ~Component() = default;
        template <typename T> T* as() { return (type == T::StaticType) ? static_cast<T*>(this) : nullptr; }
        template <typename T> const T* as() const { return (type == T::StaticType) ? static_cast<const T*>(this) : nullptr; }
        virtual void formatText(char* out, size_t outSize, size_t idx) const;
    };

    struct Weapon : public Component {
        static constexpr ComponentType StaticType = ComponentType::Weapon;
        uint16_t uses;
        uint8_t damage;
        Weapon(uint16_t u, uint8_t d);
        void formatText(char* out, size_t outSize, size_t) const override;
    };

    struct stackPixels { uint8_t countSame; bool isFilled; };
    using horizontalLines = std::vector<stackPixels>;
    struct Sprite { std::vector<horizontalLines> verticalLines; };

    using AbilityFn = void (RogueLikeGame::*)();

    struct Item {
        char name[32];
        char id[32];
        uint16_t ind;
        Sprite sprite;
        uint16_t cost;
        std::vector<std::shared_ptr<Component>> comp;
        uint32_t lastTimeUsed = 0;
        uint32_t cooldownUse = 0;
        AbilityFn methodOnUse = nullptr;
    };

    struct ItemOnGround { uint16_t x; uint16_t y; char symbol; Item item; };

    struct Inventory {
        uint16_t filledSize, maxSize, indChoosed;
        std::vector<Item> items;
        explicit Inventory(uint16_t f = 0, uint16_t m = 4, uint16_t i = 0);
        virtual ~Inventory() = default;
    };

    struct Mob {
        uint16_t x = 0, y = 0;
        uint32_t cooldownAttack = 1000, lastAttack = 0;
        uint32_t cooldownMove = 400, lastMove = 0;
        int8_t hp;
        explicit Mob(int8_t h);
        virtual ~Mob() = default;
        virtual uint8_t getDamage() const { return 1; }
        virtual int8_t getMoneyOnKill() const { return 0; }
    };

    struct Player : public Mob {
        uint8_t hpMax = 4;
        uint16_t money = 0;
        Inventory inv;
        Player();
    };

    struct EnemyMob : public Mob {
        char symbol = 'E';
        int8_t aggroRange = 18, moneyOnKill = 2;
        explicit EnemyMob(int8_t h, char sym = 'E', int8_t money = 2);
        uint8_t getDamage() const override { return 1; }
        int8_t getMoneyOnKill() const override { return moneyOnKill; }
    };

    struct OgrMob : public EnemyMob {
        Weapon w;
        OgrMob();
        uint8_t getDamage() const override { return w.damage; }
    };

    enum class EnemyChoseTypes { OgrMob = 1 };

    enum class StructureType : uint8_t {
        Generic,
        Storage
    };

    struct Structure {
        StructureType type = StructureType::Generic;
        Point p;
        char symbol;
        char nameInCheck[10];

        Structure(Point point, char s, const char* n, StructureType t = StructureType::Generic)
            : type(t), p(point), symbol(s) {
            strncpy(nameInCheck, n, sizeof(nameInCheck) - 1);
            nameInCheck[sizeof(nameInCheck) - 1] = '\0';
        }
        virtual ~Structure() = default;
    };

    struct Storage : public Structure {
        Inventory inv;

        Storage(Point point, char s = 'M', const char* n = "Chest")
            : Structure(point, s, n, StructureType::Storage), inv(0, 3, 0) {}
    };

    struct ChestSession {
        bool isOpen = false;
        std::shared_ptr<Storage> chest = nullptr;
        uint32_t lastInteractMs = 0, lastNavMs = 0, lastTakeMs = 0;
    };

    struct LevelData {
        uint16_t playerStartX, playerStartY;
        EndPoint endPoint;
        std::vector<Room> rooms;
        std::vector<RoadConnector> corridors;
        std::vector<ItemOnGround> items;
        std::vector<std::shared_ptr<EnemyMob>> enemys;
        std::vector<std::shared_ptr<Structure>> structures;
    };

    struct HitboxCell { uint8_t dirIndex; int16_t x; int16_t y; };
    struct AttackEffect {
        bool active = false;
        uint32_t startedAtMs = 0, expiresAtMs = 0;
        uint8_t damage = 1, range = 1;
        int8_t knockback = 1;
        bool followPlayer = true;
        std::vector<HitboxCell> cells;
        std::vector<const EnemyMob*> hitEnemies;
    };

    const char* title() const override { return "FireRogueLike"; }
    void onEnter(HardwareContext& ctx) override;
    void update(HardwareContext& ctx, uint32_t nowMs) override;
    void render(HardwareContext& ctx, uint32_t nowMs) override;
    void onExit(HardwareContext& ctx) override;

private:
    static const char* glyphForDir(uint8_t dirIndex);
        uint8_t getActiveWeaponDamage(uint8_t fallback = 1) const;
        void consumeActiveWeaponUse();
    static constexpr std::array<Point, 8> DIRS = {{
        {0, -1}, {-1, -1}, {-1, 0}, {-1, 1},
        {0, 1},  {1, 1},   {1, 0},  {1, -1}
    }};

    Player p;
    ChestSession chestSession;
    WorldClock worldTickInfo;
    LevelData currentLevel;
    AttackEffect activeAttack;

    uint32_t lastMoveTime = 0;
    size_t lastItemInd = SIZE_MAX;
    size_t compScrollIndex = 0;
    uint32_t lastCompScrollTime = 0;
    static constexpr uint16_t compScrollInterval = 1500;
    static constexpr uint16_t moveDelay = 40;

    Item makeDefaultSword();
    void attackAbility();
    void startAttackAbility(uint8_t damage, uint16_t durationMs = 180, uint8_t range = 1,
                            int8_t knockback = 1, bool followPlayer = true);
    void rebuildAttackCells();
    void updateAttackAbility(uint32_t nowMs);
    void applyKnockback(EnemyMob& mob, uint8_t dirIndex, int8_t tiles);

    void syncInventorySize(Inventory& inv);
    std::shared_ptr<Storage> findNearbyChest(int16_t px, int16_t py);
    void toggleChestInteraction(uint32_t nowMs);
    void takeSelectedItemFromChest(uint32_t nowMs);

    void readControl(const InputState& input, uint32_t nowMs);
    void controlPlayer(int8_t dx, int8_t dy);
    bool canMoveTo(int16_t x, int16_t y);
    const char* checkOnCords(int16_t x, int16_t y);

    uint32_t fastRandomRange(uint32_t min, uint32_t max);
    int findTileIndex(const Room& room, int16_t x, int16_t y);
    Point pickWalkableTileInRoom(const Room& room);
    void carveJitteredLine(Room& room, int16_t x0, int16_t y0, int16_t x1, int16_t y1);
    void buildRoomTiles(Room& room);
    void createCorridor(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
    void connectRooms();
    std::shared_ptr<EnemyMob> spawnEnemyByType(EnemyChoseTypes type);
    void buildLevel();
    void restartPlayer();

    void kill(Mob& mobToKill);
    void attack(Mob& attacker, Mob& target, int8_t d, uint32_t nowMs);
    void controlMobs(uint32_t nowMs);
    std::vector<Point> checkNeighbour(Point current);
    std::vector<Point> findPath(int16_t startX, int16_t startY, int16_t targetX, int16_t targetY);
    int32_t calcTileDistance(int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint8_t metric);
    bool hasLineOfSight(int16_t x0, int16_t y0, int16_t x1, int16_t y1);
    bool findInRangeForMobs(Point origin, int8_t range, bool requireLineOfSight, uint8_t metric);

    void drawSprite(Adafruit_SSD1306& display, const Sprite& sprite, int16_t startX, int16_t startY);
    void drawAttackHitbox(U8G2_FOR_ADAFRUIT_GFX& fonts, int16_t cameraX, int16_t cameraY,
                          uint8_t charWidth, uint8_t charHeight);
    void buildInfoView(HardwareContext& ctx, uint32_t nowMs);
    void buildViewport(HardwareContext& ctx, uint32_t nowMs);
};

std::unique_ptr<IGame> makeRogueLike();