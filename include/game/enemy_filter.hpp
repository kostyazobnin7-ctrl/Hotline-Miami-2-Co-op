#pragma once

// Pure classification of Hotline Miami 2 world instances that participate in
// host-authoritative enemy synchronization. Kept header-only (no Windows or
// game-process dependencies) so standalone CTest targets can verify it.

#include <cstdint>

namespace hm2coop::game {

// Runtime instance fields: object index at +0x18, parent/family root at +0x1C.
// Verified live roots:
//   50   objEnemy              - regular enemies (e.g. obj=40, obj=126, obj=233)
//   1337 objVictim             - victims / passive actors (e.g. obj=41, obj=125)
//   2308 objVictim2Hostile     - hostile tutorial victims
//   2309 objVictimEnemy        - tutorial enemies (room 2 starting encounter)
// Additional enemy family roots from the shipped object tree (gang, soldier,
// mafia, police, dog, colombian, guard, prisoner, bosses, dodgers) cover
// campaign rooms where children keep their own family root as parent.
inline constexpr bool is_syncable_enemy(int32_t object_index, int32_t parent_index) {
    // Effects, corpses, bullets and gore that may inherit an enemy family but
    // must never be tracked, replicated or "suppressed" as a live enemy.
    switch (object_index) {
        case 51:   // objDeadBody
        case 80:   // objKnockedOut (status marker, not the enemy instance)
        case 142:  // objVictimCrawl (death transition)
        case 181:  // objEBullet
        case 774:  // objDyingBody
        case 1053: // objBodyPiece
        case 1054: // objSeveredHead
        case 2221: // objEnemyCrawl
            return false;
        default:
            break;
    }

    switch (parent_index) {
        case 50:   // objEnemy
        case 1337: // objVictim
        case 2308: // objVictim2Hostile
        case 2309: // objVictimEnemy
        case 171:  // objEGang
        case 673:  // objSoldier
        case 883:  // objEMafia
        case 935:  // objPolice
        case 1066: // objDog
        case 1353: // objColombian
        case 1535: // objGuard
        case 2108: // objPrisoner
        case 1880: // objGangLeader
        case 1822: // objBearBoss
        case 1828: // objZebraBoss
        case 2200: // objSwatBoss
        case 2100: // objPrisonBoss
        case 1809: // objSwanBossBody
        case 2288: // objDodger
            return true;
        default:
            break;
    }

    // Directly spawned family root objects (parent may be -100 in dumps).
    switch (object_index) {
        case 50:
        case 1337:
        case 2308:
        case 2309:
        case 171:
        case 673:
        case 883:
        case 935:
        case 1066:
        case 1353:
        case 1535:
        case 2108:
            return true;
        default:
            return false;
    }
}

} // namespace hm2coop::game
