#ifndef SPACETRAVELLER_NPC_TURN_PROCESSOR_H
#define SPACETRAVELLER_NPC_TURN_PROCESSOR_H

#include <cstdint>

namespace godot {

class EntityLedger;
class EntityPool;
class TileDb;
class SimulationDirector;

class NpcTurnProcessor {
public:
    static void run_turn(
        uint32_t entity_id,
        EntityPool& pool,
        TileDb& tile_db,
        SimulationDirector& director
    );

    // Whether the entity would attack the target on sight.
    static bool is_threat_to(uint32_t entity_id, uint32_t target_id, const EntityLedger& ledger);
};

}

#endif
