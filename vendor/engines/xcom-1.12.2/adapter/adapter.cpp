#include "adapter.h"
#include "simulator.h"
#include "block_registry.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <map>
#include <vector>

namespace mcp1122 {
namespace {
void word(std::string& out, std::int64_t value) {
    auto v = static_cast<std::uint64_t>(value);
    for (unsigned i = 0; i < 8; ++i) out.push_back(static_cast<char>(v >> (i * 8)));
}
void position(std::string& out, BlockPos p, BlockPos anchor) {
    word(out,p.x-anchor.x); word(out,p.y-anchor.y); word(out,p.z-anchor.z);
}
struct Snapshot { std::string key, shape; BlockPos anchor; };
}

// The friend hook exposes deterministic stepping without changing physics.
struct FmdbAdapter {
    static bool selftest() {
        Candidate c;c.blocks={{0,100,0,makeState(BLOCK_OBSERVER,2)},{1,100,0,makeState(BLOCK_STICKY_PISTON,5)}};
        Simulator a(nullptr),b(nullptr);a.loadCandidate(c);b.loadCandidate(c);
        a.world_.scheduledTicks={{2,1,{0,100,0},BLOCK_OBSERVER},{2,2,{1,100,0},BLOCK_OBSERVER}};
        b.world_.scheduledTicks={{102,41,{0,100,0},BLOCK_OBSERVER},{102,42,{1,100,0},BLOCK_OBSERVER}};
        b.world_.time=100;
        if(snapshot(a).key!=snapshot(b).key)return false;
        std::swap(b.world_.scheduledTicks[0].order,b.world_.scheduledTicks[1].order);
        if(snapshot(a).key==snapshot(b).key)return false;
        a.world_.scheduledTicks.clear();b.world_.scheduledTicks.clear();
        a.world_.blockEvents[0]={{ {0,100,0},BLOCK_STICKY_PISTON,0,5 },{ {1,100,0},BLOCK_STICKY_PISTON,1,5 }};
        b.world_.blockEvents[0]=a.world_.blockEvents[0];
        std::reverse(b.world_.blockEvents[0].begin(),b.world_.blockEvents[0].end());
        if(snapshot(a).key==snapshot(b).key)return false;
        a.world_.blockEvents[0].clear();b.world_.blockEvents[0].clear();
        const auto original=bodySignature(a);
        b.world_.setBlock({0,100,0},makeState(BLOCK_OBSERVER,10));
        if(bodySignature(b)!=original || snapshot(a).key==snapshot(b).key)return false;
        b.world_.setBlock({0,100,0},0);
        if(bodySignature(b)==original)return false;
        b.world_.setBlock({0,100,0},makeState(BLOCK_OBSERVER,2));
        b.triggerCharged_=true;b.triggerEndTick_=b.world_.time+2;b.triggerPos_={1,100,0};
        return snapshot(a).key!=snapshot(b).key;
    }
    static std::string bodySignature(const Simulator& sim) {
        std::map<std::uint32_t,std::size_t> counts;
        const auto include=[&](std::uint32_t state) {
            int id=blockId(state);
            if (id==BLOCK_AIR || id==BLOCK_PISTON_HEAD || id==BLOCK_PISTON_EXTENSION) return;
            // Operating state may change during bootstrap. Orientation, material,
            // rail shape, and every non-operating state remain part of identity.
            if (isPistonBlock(id) || id==BLOCK_OBSERVER || (isRailBlock(id) && id!=BLOCK_RAIL)) state=setMetaBit(state,3,false);
            if (id==BLOCK_LIT_REDSTONE_LAMP) state=makeState(BLOCK_REDSTONE_LAMP,blockMeta(state));
            if (id==BLOCK_IRON_TRAPDOOR) state=setMetaBit(state,2,false);
            if (id==BLOCK_FENCE_GATE) {state=setMetaBit(state,2,false);state=setMetaBit(state,3,false);}
            ++counts[state];
        };
        for (const auto& e:sim.world_.blocks.entries()) include(e.state);
        // Moving placeholders are not additional blocks: recover the carried
        // original material until its movement settles. Ignore stale arms.
        std::unordered_set<std::uint64_t> accounted;
        for (int age=0;age<3;++age) {
            int bucket=(sim.world_.movingPtr-age-1+6)%3;
            for (const auto& m:sim.world_.movingBuckets[bucket]) {
                const auto key=packPos(m.pos);
                if (blockId(sim.world_.getBlock(m.pos))==BLOCK_PISTON_EXTENSION && accounted.insert(key).second) include(m.pistonState);
            }
        }
        std::string result;
        for (const auto& entry:counts){word(result,entry.first);word(result,entry.second);}
        return result;
    }
    static Snapshot snapshot(const Simulator& sim) {
        const World& w = sim.world_;
        std::vector<BlockEntry> blocks;
        blocks.reserve(w.blocks.size());
        for (const auto& e : w.blocks.entries()) {
            auto p = unpackPos(e.key); blocks.push_back({p.x,p.y,p.z,e.state});
        }
        std::sort(blocks.begin(),blocks.end(),[](const auto& a,const auto& b) {
            return std::tie(a.y,a.z,a.x) < std::tie(b.y,b.z,b.x);
        });
        Snapshot result;
        result.anchor = blocks.empty() ? BlockPos{0,0,0} : BlockPos{blocks[0].x,blocks[0].y,blocks[0].z};
        word(result.shape,blocks.size());
        for (const auto& b : blocks) {
            position(result.shape,{b.x,b.y,b.z},result.anchor); word(result.shape,b.state);
        }
        result.key = result.shape;
        // The startup pulse is transient simulation state. Never infer a
        // self-sustaining cycle before its external power has been removed.
        word(result.key,sim.triggerCharged_);
        if(sim.triggerCharged_){
            position(result.key,sim.triggerPos_,result.anchor);
            word(result.key,sim.triggerEndTick_-w.time);
        }
        // Preserve event order and normalize active queue selection. Comparing
        // unordered event sets would miss update-order-dependent behavior.
        for (int offset=0; offset<2; ++offset) {
            const auto& events = w.blockEvents[(w.blockEventCacheIndex+offset)%2];
            word(result.key,events.size());
            for (const auto& e : events) {
                position(result.key,e.pos,result.anchor);
                word(result.key,e.blockId); word(result.key,e.eventId); word(result.key,e.eventParam);
            }
        }
        auto ticks = w.scheduledTicks;
        std::sort(ticks.begin(),ticks.end(),[](const auto& a,const auto& b) {
            return std::tie(a.time,a.order) < std::tie(b.time,b.order);
        });
        word(result.key,ticks.size());
        for (const auto& t : ticks) {
            position(result.key,t.pos,result.anchor); word(result.key,t.time-w.time); word(result.key,t.blockId);
        }
        for (int phase=0; phase<3; ++phase) {
            const auto& moving = w.movingBuckets[(w.movingPtr+phase)%3];
            word(result.key,moving.size());
            for (const auto& m : moving) {
                position(result.key,m.pos,result.anchor); word(result.key,m.pistonState);
                word(result.key,m.pistonBlockId); word(result.key,m.facing);
                word(result.key,m.extending); word(result.key,m.shouldHeadBeRendered);
            }
        }
        return result;
    }

    static void run(const Candidate& candidate,unsigned maxTicks,bool pulse,bool measure,FmdbTrial& result,
                    const FmdbStartEvent* events,std::size_t eventCount) {
        Simulator sim(nullptr);
        sim.loadCandidate(candidate);
        sim.structuralVerifyEnabled_ = false;
        const auto originalBody = bodySignature(sim);
        if (measure) sim.maxPistonLoad_ = &result.minimal_push_limit;
        const auto trigger = candidate.trigger;
        sim.triggerPos_ = trigger;
        const auto triggerState = sim.world_.getBlock(trigger);
        const auto triggerId = blockId(triggerState);
        if (eventCount) {
            // The explicit program supplies every activation.
        } else if (triggerId == BLOCK_OBSERVER) {
            if (!metaBit(triggerState,3) && !sim.isUpdateScheduled(trigger,BLOCK_OBSERVER))
                sim.scheduleUpdate(trigger,BLOCK_OBSERVER,2);
        } else if (isPistonBlock(triggerId)) {
            // Unpowered extended pistons must also receive an update: their
            // natural retraction is a valid activation, without injected power.
            if(pulse) sim.trigger(trigger);
            else sim.neighborChanged(trigger,20,trigger);
        } else throw std::runtime_error("activation must target a piston or observer");

        struct Seen { unsigned tick; BlockPos anchor; std::size_t phase; };
        std::unordered_map<std::string,Seen> seen;
        std::vector<bool> completeAtPhase;
        std::size_t snapshotBytes=0;
        std::size_t nextEvent=0;
        for (unsigned tick=0; tick<=maxTicks; ++tick) {
            while(nextEvent<eventCount && events[nextEvent].tick==tick) {
                const auto& e=events[nextEvent++];
                BlockPos p{e.x,e.y,e.z};
                if(e.kind==0) {
                    const auto state=sim.world_.getBlock(p);
                    if(blockId(state)==BLOCK_OBSERVER) {
                        if(!metaBit(state,3) && !sim.isUpdateScheduled(p,BLOCK_OBSERVER)) sim.scheduleUpdate(p,BLOCK_OBSERVER,2);
                    } else sim.neighborChanged(p,BLOCK_AIR,p);
                } else {
                    auto& count=sim.fmdbStartingPower_[packPos(p)];
                    if(e.kind==1 || e.kind==3) ++count; else if(count) --count;
                    sim.neighborChanged(p,BLOCK_REDSTONE_BLOCK,p);
                    sim.notifyNeighbors(p,BLOCK_REDSTONE_BLOCK,false);
                    if(e.kind==3) {
                        // Execute extension events before the falling edge, within the same game tick.
                        sim.sendQueuedBlockEvents();
                        --sim.fmdbStartingPower_[packPos(p)];
                        sim.neighborChanged(p,BLOCK_REDSTONE_BLOCK,p);
                        sim.notifyNeighbors(p,BLOCK_REDSTONE_BLOCK,false);
                        sim.sendQueuedBlockEvents();
                    }
                }
            }
            if(eventCount && tick<events[eventCount-1].tick) {
                if(tick!=maxTicks) sim.tickWorld();
                continue;
            }
            auto state=snapshot(sim);
            auto it=seen.find(state.key);
            if (it != seen.end()) {
                const auto& previous=it->second;
                result.ticks=tick; result.start=previous.tick; result.period=tick-previous.tick;
                result.x=state.anchor.x-previous.anchor.x;
                result.y=state.anchor.y-previous.anchor.y;
                result.z=state.anchor.z-previous.anchor.z;
                if (result.x==0 && result.y==0 && result.z==0) result.status=0;
                else if (std::any_of(completeAtPhase.begin()+previous.phase,completeAtPhase.end(),[](bool v){return v;})) result.status=1;
                else result.status=3;
                return;
            }
            completeAtPhase.push_back(bodySignature(sim)==originalBody);
            snapshotBytes+=state.key.size()+128;
            if (snapshotBytes>256u*1024u*1024u) throw std::runtime_error("exact-state memory budget exceeded (256 MiB)");
            seen.emplace(std::move(state.key),Seen{tick,state.anchor,completeAtPhase.size()-1});
            if (tick!=maxTicks) sim.tickWorld();
        }
        result.status=2; result.ticks=maxTicks;
    }
};
}

extern "C" void fmdb_trial(const FmdbBlock* blocks,std::size_t count,std::int32_t tx,
                           std::int32_t ty,std::int32_t tz,std::uint32_t maxTicks,bool pulse,
                           bool measure,const FmdbStartEvent* events,std::size_t eventCount,FmdbTrial* result) noexcept {
    *result=FmdbTrial{};
    try {
        if (count==0 || count>FMDB_MAX_BLOCKS || maxTicks==0 || maxTicks>1000000)
            throw std::runtime_error("invalid block count or tick budget");
        mcp1122::Candidate candidate;
        candidate.trigger={tx,ty,tz}; candidate.blocks.reserve(count);
        for (std::size_t i=0;i<count;++i) candidate.blocks.push_back({blocks[i].x,blocks[i].y,blocks[i].z,blocks[i].state});
        std::sort(candidate.blocks.begin(),candidate.blocks.end(),[](const auto& a,const auto& b){return std::tie(a.y,a.z,a.x)<std::tie(b.y,b.z,b.x);});
        mcp1122::FmdbAdapter::run(candidate,maxTicks,pulse,measure,*result,events,eventCount);
    } catch (const std::exception& error) {
        result->status=4;
        std::strncpy(result->error,error.what(),sizeof(result->error)-1);
    } catch (...) {
        result->status=4;
        std::strncpy(result->error,"unknown native simulator error",sizeof(result->error)-1);
    }
}

extern "C" int fmdb_snapshot_selftest() noexcept {
    try{return mcp1122::FmdbAdapter::selftest()?0:1;}catch(...){return 2;}
}
